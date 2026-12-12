"""The comparison (HARNESS.md layer 3): a sequence of steps runs on two
implementations, and after every operation what each install shows and
the bytes of every file in every folder must be equal.

    record(steps)                   run on the reference; gives the
                                    operations and what was seen after each
    check(recording, new_process)   run the same operations on another
                                    implementation; a `Difference` or None
    compare(steps, new_process)     both; raises the `Difference`, whose
                                    text ends with the sequence in a form
                                    to paste as a regression test

Each takes a `scope` (scope.py, D-M3-13): the operations of later
milestones are not made, the reference has their features off, and what
is compared is projected on both sides.  Without one, everything is.

The reference is run once per sequence, however many implementations are
checked against it.  An implementation under test that raises has failed
(a `Difference`); an error while the reference runs is an error of the
harness and is not caught (STYLE.md TEST-7).
"""

import collections
import pprint

from harness.compare.adapter import reference
from harness.compare.steps import Resolver
from harness.compare.world import DEVICES, World
from harness.reference.storage import App


class Difference(AssertionError):
    """Two implementations differ after an operation."""

    def __init__(self, step, op, where, expected, got, steps=None):
        self.step = step                # the number of the step, -1: the start
        self.op = op
        self.where = where
        self.expected = expected
        self.got = got
        self.steps = steps
        super().__init__(self.describe())

    @property
    def raised(self):
        """The implementation under test raised; nothing else differed."""
        return self.where in ("start", "the call") and str(self.got).startswith("raised")

    def describe(self):
        text = ("the implementations differ after step %d, operation %r\n"
                "  at %s\n  reference: %s\n  under test: %s"
                % (self.step, self.op, self.where,
                   _short(self.expected), _short(self.got)))
        if self.steps is not None:
            text += "\n\nAs a regression test (harness/tests/regressions/<name>.py):\n\n" \
                + regression_source(self.steps, "Found by the random comparison.")
        return text


def _short(value):
    text = repr(value)
    return text if len(text) <= 400 else text[:400] + " ..."


def regression_source(steps, about, found=None):
    """The text of a regression file for a sequence."""
    lines = ['"""%s"""' % about, ""]
    if found is not None:
        lines += ["FOUND = %r" % (found,), ""]
    lines.append("SEQUENCE = [")
    lines += ["    %r," % (tuple(step),) for step in steps]
    lines.append("]")
    return "\n".join(lines) + "\n"


def first_difference(a, b, path=""):
    """Where two observations differ: (path, value in a, value in b), or
    None when they are equal."""
    if type(a) is not type(b):
        return path, a, b
    if isinstance(a, dict):
        for key in sorted(set(a) | set(b), key=repr):
            if key not in a or key not in b:
                return "%s[%r]" % (path, key), a.get(key, "(absent)"), b.get(key, "(absent)")
            found = first_difference(a[key], b[key], "%s[%r]" % (path, key))
            if found:
                return found
        return None
    if isinstance(a, (list, tuple)):
        for i, (x, y) in enumerate(zip(a, b)):
            found = first_difference(x, y, "%s[%d]" % (path, i))
            if found:
                return found
        return (path + ".length", len(a), len(b)) if len(a) != len(b) else None
    return None if a == b else (path, a, b)


# ---- what the sequences reach ---------------------------------------------

class Reach:
    """Counts of what the reference went through while sequences were
    recorded: which events ran, how each edit ended, what was open, and
    which parts of `screen()` ever held something."""

    def __init__(self):
        self.steps = collections.Counter()      # step kind
        self.events = collections.Counter()     # operation kind, press name
        self.outcomes = collections.Counter()   # of App.edit
        self.states = collections.Counter()     # view and what is on top
        self.keys = collections.Counter()       # path in screen()

    def counting(self, new_app=App):
        """The reference, noting how every edit ends."""
        reach = self

        class Counting(new_app):
            def edit(self, now, writes):
                result = super().edit(now, writes)
                reach.outcomes[("last step: " if self._in_last_step else "")
                               + result[0]] += 1
                return result

            def _act(self, now, writes, creating=False, **more):
                outcome = super()._act(now, writes, creating, **more)
                reach.outcomes["user action: " + outcome] += 1
                return outcome
        return Counting

    def event(self, op):
        self.events[op[0]] += 1
        if op[0] == "press":
            self.events["press " + op[2]] += 1
        elif op[0] in ("field_changed", "field_enter"):
            self.events["%s %s" % (op[0], op[2][0])] += 1
        elif op[0] == "fault":
            self.events["fault " + op[2]] += 1

    def screen(self, screen):
        if "exit" in screen:
            self.states["exit: " + screen["exit"]] += 1
            return
        top = [name for name in ("task", "panel", "note", "question", "banner")
               if screen[name]]
        self.states[" + ".join([screen["view"]] + top)] += 1
        self._walk(screen, "")

    def _walk(self, value, path):
        if isinstance(value, dict):
            for key, inner in value.items():
                self._walk(inner, path + "." + key if path else key)
        elif isinstance(value, list):
            if value:
                self.keys[path] += 1
            for inner in value:
                self._walk(inner, path)
        elif isinstance(value, bool) or path.endswith(
                (".colour", ".timer", ".priority", ".icon", ".heading", "view")):
            self.keys["%s = %s" % (path, value)] += 1
        elif value not in (None, ""):
            self.keys[path] += 1

    def report(self):
        out = []
        for title, counter in (("steps", self.steps), ("events", self.events),
                               ("edit outcomes", self.outcomes),
                               ("view and what is open", self.states),
                               ("screen() keys that held a value", self.keys)):
            out.append(title + ":")
            out += ["  %7d  %s" % (n, name) for name, n in sorted(counter.items())]
        return "\n".join(out)


# ---- record and check ------------------------------------------------------

def record(steps, new_process=None, reach=None, scope=None):
    """Run the steps on the reference.  Gives [(step number, operation,
    {device: observation}), ...]; the first entry is the start, with no
    operation and every device.  Under a scope the reference has the
    features of later milestones off, the operations of later milestones
    are left out, and what was seen is projected."""
    if new_process is None:
        new_app = reach.counting() if reach is not None else App
        new_process = reference(new_app if scope is None else scope.app(new_app))
    world = World(new_process)
    screens = {}
    resolver = Resolver(world, screens)

    def observe(devices):
        seen = {}
        for d in devices:
            observed = world.observe(d)
            screens[d] = observed[0]            # the resolver sees all of it
            resolver.note(screens[d])
            if reach is not None:
                reach.screen(screens[d])
            seen[d] = observed if scope is None else scope.observe(observed)
        return seen

    recording = [(-1, None, observe(range(DEVICES)))]
    for number, step in enumerate(steps):
        if reach is not None:
            reach.steps[step[0]] += 1
        for op in resolver.operations(tuple(step)):
            if scope is not None and not scope.allows(op):
                continue
            world.apply(op)
            if reach is not None:
                reach.event(op)
            recording.append((number, op, observe(World.touched(op))))
    return recording


def check(recording, new_process, steps=None, scope=None):
    """Run the recorded operations on another implementation.  Returns
    the first `Difference`, or None when there is none.  `scope` is the
    one the recording was made under: what the implementation shows is
    projected as the recording was."""
    try:
        world = World(new_process)
    except Exception as error:              # the implementation under test failed
        return Difference(-1, None, "start", "a running app", "raised %r" % (error,), steps)
    for number, op, expected in recording:
        try:
            if op is not None:
                world.apply(op)
            got = {d: world.observe(d) for d in expected}
            if scope is not None:
                got = {d: scope.observe(seen) for d, seen in got.items()}
        except Exception as error:
            return Difference(number, op, "the call", "returns", "raised %r" % (error,), steps)
        # Not `got != expected`: that takes True for 1, and a dict
        # subclass for a dict.  The type is part of plain data.
        found = first_difference(_named(expected), _named(got))
        if found is not None:
            where, a, b = found
            return Difference(number, op, where, a, b, steps)
    return None


def _named(observations):
    return {"device %d" % d: {"screen": screen, "second process": second, "files": files}
            for d, (screen, second, files) in observations.items()}


def compare(steps, new_process, reach=None, scope=None):
    """Run the steps on the reference and on the implementation under
    test; raise the first `Difference`."""
    difference = check(record(steps, reach=reach, scope=scope), new_process,
                       list(steps), scope)
    if difference is not None:
        raise difference


def show(recording):
    """A recording as text, for a person."""
    return "\n".join("%3d %s\n%s" % (number, op, pprint.pformat(seen, width=110))
                     for number, op, seen in recording)
