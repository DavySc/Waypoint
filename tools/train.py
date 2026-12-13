#!/usr/bin/env python3
"""The merge train of .github/workflows/train.yml (docs/CI.md).

    tools/train.py assemble   # merge the ready PRs labelled `train` onto main; push branch `train`
    tools/train.py land       # after the train lane: fast-forward main, or report the failure

GitHub's merge queue is offered only to repositories owned by an organization, so the train is
this script.  A PR is ready when it is open, not a draft, targets main, has the label `train` and
not `train-failed`, and every check run on its head commit has finished as success, skipped or
neutral, `all-green` among them.  A train takes up to MAX ready PRs, oldest number first; after a
failed train of several PRs each of them carries `train-solo`, and a train then takes one of those
alone, so one broken PR cannot hold the others back for long.

Run by the workflow with GH_TOKEN, GITHUB_REPOSITORY, GITHUB_OUTPUT and (land) SHA, BASE, PRS,
RESULT, RUN_URL in the environment.  Only the workflow token writes: it pushes `train` and main,
sets labels, comments and dispatches workflows.
"""
import json
import os
import subprocess
import sys

REPO = os.environ.get("GITHUB_REPOSITORY", "DavySc/Waypoint")
MAX = int(os.environ.get("TRAIN_MAX", "8"))
OK = {"success", "skipped", "neutral"}

# The paths whose change makes windows-shell.yml and android-shell.yml run on a push to main
# (their `on.push.paths`): after a train lands, those workflows are dispatched on main when the
# train changed one, since a push by the workflow token starts no workflow.
SHELL_PATHS = {
    "windows-shell.yml": ("shell/windows/", "core/", "third_party/", "cmake/",
                          ".github/workflows/windows-shell.yml", ".github/actions/mingw-wine/"),
    "android-shell.yml": ("shell/android/", "shell/windows/src/", "shell/windows/stub/",
                          "shell/windows/fonts/", "core/", "third_party/",
                          ".github/workflows/android-shell.yml"),
}
FOOTER = "\n\n<sub>train.yml, docs/CI.md</sub>"


def sh(*cmd, check=True):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if check and r.returncode != 0:
        sys.stderr.write(r.stdout + r.stderr)
        raise SystemExit(f"failed: {' '.join(cmd)}")
    return r


def api(path, *args, check=True):
    r = sh("gh", "api", path, *args, check=check)
    return json.loads(r.stdout) if r.stdout.strip() else None


def output(**kw):
    with open(os.environ.get("GITHUB_OUTPUT", "/dev/stdout"), "a") as f:
        for k, v in kw.items():
            f.write(f"{k}={v}\n")


def labels(pr):
    return {l["name"] for l in pr["labels"]}


def comment(n, body):
    api(f"repos/{REPO}/issues/{n}/comments", "-f", f"body={body}{FOOTER}", check=False)


def relabel(n, add=(), remove=()):
    for name in remove:
        api(f"repos/{REPO}/issues/{n}/labels/{name}", "-X", "DELETE", check=False)
    if add:
        args = []
        for name in add:
            args += ["-f", f"labels[]={name}"]
        api(f"repos/{REPO}/issues/{n}/labels", "-X", "POST", *args, check=False)


def queued():
    prs = api(f"repos/{REPO}/pulls?state=open&base=main&per_page=100")
    return [p for p in prs if "train" in labels(p) and "train-failed" not in labels(p) and not p["draft"]]


def checks_state(sha):
    """'ready', 'waiting' or 'red': the check runs on a PR's head commit."""
    runs = api(f"repos/{REPO}/commits/{sha}/check-runs?per_page=100")["check_runs"]
    if not any(r["name"] == "all-green" for r in runs):
        return "waiting"
    if any(r["status"] != "completed" for r in runs):
        return "waiting"
    if any(r["conclusion"] not in OK for r in runs):
        return "red"
    return "ready"


def assemble():
    ready = []
    for p in sorted(queued(), key=lambda p: p["number"]):
        state = checks_state(p["head"]["sha"])
        print(f"#{p['number']} {p['head']['sha'][:7]} {state}: {p['title']}")
        if state == "ready":
            ready.append(p)
    solo = [p for p in ready if "train-solo" in labels(p)]
    take = solo[:1] if solo else ready[:MAX]
    if not take:
        print("nothing ready")
        output(prs="")
        return
    sh("git", "config", "user.name", "github-actions[bot]")
    sh("git", "config", "user.email", "41898282+github-actions[bot]@users.noreply.github.com")
    sh("git", "fetch", "-q", "origin", "main")
    base = sh("git", "rev-parse", "FETCH_HEAD").stdout.strip()
    sh("git", "checkout", "-q", "-B", "train", base)
    merged = []
    for p in take:
        n = p["number"]
        sh("git", "fetch", "-q", "origin", f"pull/{n}/head")
        head = sh("git", "rev-parse", "FETCH_HEAD").stdout.strip()
        if head != p["head"]["sha"]:
            print(f"#{n}: pushed to since its checks ran; next train")
            continue
        msg = f"Merge pull request #{n} from {p['head']['label'].replace(':', '/')}\n\n{p['title']}"
        r = sh("git", "merge", "--no-ff", "-m", msg, head, check=False)
        if r.returncode != 0:
            sh("git", "merge", "--abort", check=False)
            print(f"#{n}: conflicts with main or an earlier PR of this train")
            comment(n, "Taken off the train: it does not merge cleanly with main"
                       + (" and the PRs ahead of it (" + ", ".join(f"#{m}" for m in merged) + ")" if merged else "")
                       + ". Merge main into the branch, run `tools/ci-local`, push, then label it "
                       "`train` again (and remove `train-failed`).")
            relabel(n, add=["train-failed"], remove=["train", "train-solo"])
            continue
        merged.append(n)
    if not merged:
        output(prs="")
        return
    sh("git", "push", "-q", "-f", "origin", "HEAD:refs/heads/train")
    sha = sh("git", "rev-parse", "HEAD").stdout.strip()
    print(f"train {sha[:7]} on main {base[:7]}: " + " ".join(f"#{n}" for n in merged))
    output(prs=" ".join(map(str, merged)), sha=sha, base=base)


def dispatch(workflow, inputs=None):
    args = ["-X", "POST", "-f", "ref=main"]
    for k, v in (inputs or {}).items():
        args += ["-f", f"inputs[{k}]={v}"]
    r = api(f"repos/{REPO}/actions/workflows/{workflow}/dispatches", *args, check=False)
    print(f"dispatched {workflow} on main")
    return r


def failed_jobs(run_url):
    run_id = run_url.rstrip("/").rsplit("/", 1)[-1]
    jobs = api(f"repos/{REPO}/actions/runs/{run_id}/jobs?per_page=100", check=False) or {"jobs": []}
    return [j["name"] for j in jobs["jobs"] if j.get("conclusion") in ("failure", "timed_out")]


def land():
    sha, base, result, url = (os.environ[k] for k in ("SHA", "BASE", "RESULT", "RUN_URL"))
    prs = [int(n) for n in os.environ["PRS"].split()]
    tags = ", ".join(f"#{n}" for n in prs)
    if result == "success":
        sh("git", "fetch", "-q", "origin", "main")
        main = sh("git", "rev-parse", "FETCH_HEAD").stdout.strip()
        if main != base:
            # Main moved under the train (a merge outside it): no fast-forward.  The PRs keep their
            # label and ride the next train, on the new main.
            print(f"main is {main[:7]}, not the train's base {base[:7]}: not landed; next train")
            dispatch("train.yml")
            return
        sh("git", "push", "-q", "origin", f"{sha}:refs/heads/main")
        api(f"repos/{REPO}/statuses/{sha}", "-f", "state=success", "-f", "context=train",
            "-f", f"target_url={url}", "-f", f"description=train lane passed on {tags}", check=False)
        for n in prs:
            relabel(n, remove=["train", "train-solo"])
            comment(n, f"Landed on main in {sha[:7]} with {tags}: the train lane passed on that "
                       f"exact commit ({url}).")
        changed = sh("git", "diff", "--name-only", base, sha).stdout.split()
        # The gate report of this commit (evidence.yml), from the train's run.  Not the PR lane of
        # harness.yml again: the train just ran both lanes on exactly this commit, and under this
        # account's runner limits a second run of 11 jobs held the next PRs' CI back (2026-12-13).
        dispatch("evidence.yml", {"full": "false", "sha": sha})
        for wf, paths in SHELL_PATHS.items():
            if any(f.startswith(paths) for f in changed):
                dispatch(wf)
    elif result in ("failure",):
        jobs = failed_jobs(url)
        what = (" Failed: " + ", ".join(f"`{j}`" for j in jobs[:12]) + ".") if jobs else ""
        if len(prs) == 1:
            comment(prs[0], f"The train lane failed on this PR alone ({url}).{what} Reproduce with "
                            "`tools/ci-local --full` (or `--only` the failed step), fix, push, then "
                            "label it `train` again (and remove `train-failed`).")
            relabel(prs[0], add=["train-failed"], remove=["train", "train-solo"])
        else:
            for n in prs:
                comment(n, f"The train of {tags} failed ({url}).{what} Each of them now rides a "
                           "train alone (`train-solo`) to find which one; nothing to do yet.")
                relabel(n, add=["train-solo"])
    else:
        print(f"train lane {result}: the PRs stay queued")
    if queued():
        dispatch("train.yml")


if __name__ == "__main__":
    {"assemble": assemble, "land": land}[sys.argv[1]]()
