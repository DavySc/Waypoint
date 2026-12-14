"""The freeze guard of core/include/waypoint.h (docs/PLAN.md, "Changes to
waypoint.h" and "Harness items" 1; WO-3.01).

The header is the contract with the shell threads.  Its comment-stripped,
whitespace-normalised token stream is kept in
harness/build_checks/waypoint_h.frozen (one token per line, `@EOL` ends a
preprocessor line).  A change of any declaration, type, member, enum value,
macro or their order fails here unless the frozen file changes in the same
PR, which only the architect approves.  Comments and layout may change.

    python3 -I harness/tests/test_header_freeze.py --write

rewrites the frozen file from the header (architect only).

The last tests are WO-3.01's own: the text of the comments (A) to (G) of the
work order is in the two headers word for word.  They fail until WO-3.01 is
done and need nothing else.
"""
import os
import re
import sys

import pytest

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HEADER = os.path.join(REPO, "core", "include", "waypoint.h")
TEST_HEADER = os.path.join(REPO, "core", "include", "waypoint_test.h")
FROZEN = os.path.join(REPO, "harness", "build_checks", "waypoint_h.frozen")
WORK_ORDER = os.path.join(REPO, "docs", "workorders", "WO-3.01.md")
GITATTRIBUTES = os.path.join(REPO, ".gitattributes")

# Comments are removed, string and character literals are kept whole.
_SKIP = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', re.S)
_TOKEN = re.compile(
    r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\''
    r'|[A-Za-z_][A-Za-z0-9_]*|[0-9][0-9A-Za-z_.]*'
    r'|->|\.\.\.|<<|>>|<=|>=|==|!=|&&|\|\||\+\+|--|##|\S')


def _blank(match):
    text = match.group(0)
    # A comment becomes one space (it separates tokens) and keeps its newlines so
    # that a preprocessor line ends where it did.
    return " " + "\n" * text.count("\n") if text[:2] in ("//", "/*") else text


def tokens(text):
    """The comment-stripped, whitespace-normalised tokens of C source."""
    text = text.replace("\r\n", "\n")
    text = re.sub(r"\\\n", " ", text)           # a continued line is one line
    text = _SKIP.sub(_blank, text)
    out = []
    for line in text.split("\n"):
        found = _TOKEN.findall(line)
        out.extend(found)
        if found and found[0] == "#":
            out.append("@EOL")
    return out


def header_tokens():
    with open(HEADER, encoding="utf-8", newline="") as f:
        return tokens(f.read())


def frozen_tokens():
    with open(FROZEN, "rb") as f:
        data = f.read()
    assert b"\r" not in data, "waypoint_h.frozen has a carriage return (it must be -text)"
    assert data.endswith(b"\n")
    return data.decode("utf-8").split("\n")[:-1]


def test_the_declarations_of_waypoint_h_are_frozen():
    now, frozen = header_tokens(), frozen_tokens()
    if now != frozen:
        i = next((k for k, (a, b) in enumerate(zip(now, frozen)) if a != b),
                 min(len(now), len(frozen)))
        pytest.fail(
            "a declaration of core/include/waypoint.h changed (token %d): header has %s, the "
            "frozen copy has %s.  Only comments may change; a declaration change needs the "
            "architect and a new harness/build_checks/waypoint_h.frozen (the shell threads are "
            "told)." % (i, " ".join(now[max(0, i - 4):i + 5]), " ".join(frozen[max(0, i - 4):i + 5])))


def test_the_frozen_file_is_byte_exact_data():
    # D-M3-12: committed test data is -text, or a Windows checkout turns its line ends into CRLF.
    frozen_tokens()
    with open(GITATTRIBUTES, encoding="utf-8") as f:
        lines = [l.split("#")[0].split() for l in f]
    assert any(len(l) >= 2 and l[0] == "harness/build_checks/waypoint_h.frozen"
               and "-text" in l[1:] for l in lines), \
        "harness/build_checks/waypoint_h.frozen is not marked -text in .gitattributes"


SAMPLE = """\
/* top */
#ifndef X_H
#define X_H \\
    1 /* two lines */
typedef enum e { A = 0, /* a */ B, C } e; // trailing
wp_status f(wp_core *core, const char *s); /* f */
#define NAME "a /* not a comment */ b"
#endif
"""


def test_comments_and_layout_do_not_change_the_tokens():
    base = tokens(SAMPLE)
    assert "@EOL" in base and base.count("@EOL") == 4
    assert "/* not a comment */" in " ".join(base)       # inside a string it is text
    reworded = SAMPLE.replace("/* top */", "/* a longer\n   comment */").replace(
        "/* f */", "").replace("// trailing", "")
    spaced = reworded.replace("wp_status f(wp_core *core, const char *s);",
                              "wp_status\n  f(wp_core   *core,\n    const char *s);")
    spaced = spaced.replace("typedef enum e { A = 0, /* a */ B, C } e;",
                            "typedef enum e {\n    A = 0,\n    B,\n    C\n} e;")
    assert tokens(spaced) == base


@pytest.mark.parametrize("old,new", [
    ("wp_status f(", "wp_status g("),                         # a name
    ("const char *s", "char *s"),                            # a qualifier
    ("A = 0, /* a */ B, C", "A = 0, C, B"),                  # the order of enum values
    ("A = 0, /* a */ B, C", "A = 0, /* a */ B, C, D"),       # an added enum value
    ("A = 0", "A = 1"),                                      # a value
    ("wp_core *core, const", "wp_core *core, int n, const"),  # an added parameter
    ("1 /* two lines */", "2 /* two lines */"),              # a macro
    ('"a /* not a comment */ b"', '"a /* not a comment */ c"'),
    ("#endif", "#endif\nint extra;"),
])
def test_a_change_of_a_declaration_changes_the_tokens(old, new):
    assert old in SAMPLE
    assert tokens(SAMPLE.replace(old, new)) != tokens(SAMPLE)


def test_a_preprocessor_line_does_not_run_into_the_next_line():
    assert tokens("#define A\nint x;") != tokens("#define A int x;")


# ---- WO-3.01: the comments of the work order are in the headers ------------------------------

def _plain_words(text):
    """The words of comment text, without comment marks and the `*` that starts a line."""
    text = text.replace("/*", " ").replace("*/", " ")
    text = re.sub(r"^[ \t]*\*(?!/)", " ", text, flags=re.M)
    return " " + " ".join(text.split()) + " "


def _work_order_comments():
    with open(WORK_ORDER, encoding="utf-8") as f:
        text = f.read()
    block = re.search(r"## Interface\n.*?```c\n(.*?)\n```", text, re.S).group(1)
    marks = list(re.finditer(r"^/\* \(([A-G])\) .*?\*/\n", block, re.S | re.M))
    assert [m.group(1) for m in marks] == list("ABCDEFG"), "WO-3.01 does not list (A) to (G)"
    out = {}
    for i, m in enumerate(marks):
        end = marks[i + 1].start() if i + 1 < len(marks) else len(block)
        out[m.group(1)] = block[m.end():end].strip()
    return out


# Later changes of the architect to a comment of WO-3.01, (old words, new words) of
# _plain_words: the design views (docs/PLAN.md, "Design views (after M4)", D-V-1, D-V-4) and
# the hand order (D-O-6), the add sheet.
AMENDED = {
    "D": [(" a part outside 0..3, a `wp_day` ",
           " a part outside 0..3, a number of days other than 1, 3 and 14 (wp_set_day_count),"
           " a `wp_day` "),
          # The To-do group inputs (SPEC 3.2, 4.1): WP_FIELD_CREATE_TODO's index.
          (" a part outside 0..3 (WP_FIELD_CREATE_TASK), ",
           " an `index` outside 0..55 (WP_FIELD_CREATE_TASK) or 0..3 (WP_FIELD_CREATE_TODO), "),
          # The hand order (docs/PLAN.md, "Hand order (after M4)", D-O-6).
          (" `before` of wp_move_step included); ",
           " `before` of wp_move_step, wp_drop_on_todo and wp_drop_on_day included); "),
          # The add sheet (docs/PLAN.md, "Month view and add sheet").
          (" a NULL text where text is asked for; ",
           " a NULL text where text is asked for, a draft step `key` below 1"
           " (wp_add_delete_step); "),
          # Time entered after the fact (docs/PLAN.md, "Learning beyond the timer (edge batch
          # 2)"): the typed field and the segment id of wp_undo.
          (" (WP_FIELD_TITLE, WP_FIELD_LENGTH, WP_FIELD_CREATE_STEP). ",
           " (WP_FIELD_TITLE, WP_FIELD_LENGTH, WP_FIELD_CREATE_STEP, WP_FIELD_TYPED_MINUTES);"
           " for wp_undo, a `task` that is not a segment id (`g` and 16 lowercase hex digits)"
           " with WP_UNDO_SEGMENT, or not a task id with another field. ")],
}


@pytest.mark.parametrize("which", list("ABCDEF"))
def test_the_comment_of_waypoint_h_is_the_one_the_work_order_gives(which):
    # Requirement 1 of WO-3.01: word for word, with the amendments above.
    wanted = _plain_words(_work_order_comments()[which])
    for old, new in AMENDED.get(which, []):
        assert old in wanted, "amendment of (%s) no longer applies: %r" % (which, old)
        wanted = wanted.replace(old, new)
    with open(HEADER, encoding="utf-8") as f:
        have = _plain_words(f.read())
    assert wanted in have, "comment (%s) of WO-3.01 is not in core/include/waypoint.h" % which


def test_the_comment_of_waypoint_test_h_is_the_one_the_work_order_gives():
    wanted = _plain_words(_work_order_comments()["G"])
    with open(TEST_HEADER, encoding="utf-8") as f:
        have = _plain_words(f.read())
    assert wanted in have, "comment (G) of WO-3.01 is not in core/include/waypoint_test.h"


def test_the_draft_wording_is_gone():
    for path in (HEADER, TEST_HEADER):
        with open(path, encoding="utf-8") as f:
            text = f.read()
        assert "DRAFT" not in text, path
        assert "proposals until confirmed" not in text, path
    with open(HEADER, encoding="utf-8") as f:
        assert "Nothing was changed, except" not in f.read()


if __name__ == "__main__":
    if sys.argv[1:] == ["--write"]:
        with open(FROZEN, "w", encoding="utf-8", newline="\n") as f:
            f.write("\n".join(header_tokens()) + "\n")
        print("wrote", FROZEN)
    else:
        raise SystemExit(__doc__)
