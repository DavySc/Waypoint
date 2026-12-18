"""Reference for "usually": SPEC.md section 8, except opening and closing
the note (8.5), which is in views.py.

A mixin for `Install` (install.py).  Everything is recomputed from the
cache on each question; keys are never stored (8.1).

Unicode data.  The rule book wants NFC, the simple lowercase mapping and
White_Space from the Unicode library bundled with the app (utf8proc,
STACK.md).  This reference takes them from Python's `unicodedata`, whose
Unicode version is `UNICODE_VERSION` (15.1.0 with Python 3.13).  The core
must be compared with it on a utf8proc of the same Unicode version, or
only on titles made of code points both versions treat alike.
"""

import unicodedata

from harness.reference import items

UNICODE_VERSION = unicodedata.unidata_version

PLAIN, AMBER, GREY = "plain", "amber", "grey"


def simple_lower(ch):
    """The Unicode simple lowercase mapping of one code point (8.1)."""
    # `str.lower` is the full mapping.  On one code point alone it differs
    # from the simple one only where it gives more than one code point,
    # which in Unicode 15.1 is U+0130 alone (simple mapping: U+0069).
    low = ch.lower()
    if len(low) == 1:
        return low
    if ch == "İ":
        return "i"
    raise ValueError("no simple lowercase mapping known for U+%04X" % ord(ch))


def title_key(title):
    """8.1: NFC, then each run of white space becomes one space, then every
    code point becomes its simple lowercase mapping."""
    out = []
    in_space = False
    for ch in unicodedata.normalize("NFC", title):
        if ord(ch) in items.WHITE_SPACE:
            if not in_space:
                out.append(" ")
            in_space = True
        else:
            out.append(ch)
            in_space = False
    return "".join(simple_lower(ch) for ch in out)


def round_usual(m):
    """8.3: U from `m`, the middle of three samples or the greater of two."""
    return min(1440, max(5, (m + 2) // 5 * 5))


class Usually:
    def key(self, task):
        """8.1."""
        return title_key(self.value(task, "title"))

    def samples(self, task):
        """8.2: the tasks whose measured minutes count for `task`, at most
        three (with fewer than two, no "usually")."""
        return self.key_samples(self.key(task), task)

    def key_samples(self, key, task=None):
        """8.2: the samples of a task with key `key` that is not one of
        them (`task`, or a task that does not exist yet: 3.2, 3.11)."""
        index = getattr(self, "_sample_index", None)
        if index is not None:
            # Inside one screen() (screen.py): the same tasks, ordered once.
            return [t for t in index.get(key, ()) if t != task][:3]
        found = [t for t in self.task_ids()
                 if t != task and self.visible(t) and self.key(t) == key
                 and self.value(t, "done") is not None
                 and self.measured_minutes(t) >= 1]
        found.sort(key=lambda t: (-self.value(t, "done"), t.encode()))
        return found[:3]

    def sample_index(self):
        """Every possible sample of 8.2 by key, in the order of 8.2: the
        list key_samples filters, computed once (a speed-up for the
        self-test only; it changes no result)."""
        index = {}
        for t in self.task_ids():
            if (self.visible(t) and self.value(t, "done") is not None
                    and self.measured_minutes(t) >= 1):
                index.setdefault(self.key(t), []).append(t)
        for found in index.values():
            found.sort(key=lambda t: (-self.value(t, "done"), t.encode()))
        return index

    def usually(self, task):
        """8.2, 8.3: U, or None when the task has no "usually"."""
        return self.key_usually(self.key(task), task)

    def key_usually(self, key, task=None):
        """8.2, 8.3: the U of key `key` (for a task that is not one of
        its samples), or None."""
        samples = self.key_samples(key, task)
        if len(samples) < 2:
            return None
        # 8.3: with three the middle one, with two the greater: either way
        # the second smallest.
        return round_usual(sorted(self.measured_minutes(t) for t in samples)[1])

    def note(self, task):
        """8.4: the note of a task, without its leading "· ":
        {"text", "colour", "tappable"}, or None.  (On the running card it
        is not shown, 10.4: see Screen.card_note.)"""
        if not self.visible(task) or self.value(task, "done") is not None:
            return None
        length = self.value(task, "len")
        usual = self.usually(task)
        if usual is None:
            # 8.4: "· guess" only for a task with a length.
            return {"text": "guess", "colour": GREY, "tappable": False} if length > 0 else None
        if abs(usual - length) < 10:
            return None
        colour = GREY if self.value(task, "kept") == usual else AMBER
        return {"text": "usually " + items.minutes_text(usual),
                "colour": colour, "tappable": True}

    def note_lines(self, task, n):
        """8.6: the lines of the opened note of `task` with N `n`, as
        [(text, colour), ...]: "Last three times" (or "Last two times"),
        then for a task on a day what the day would have after "Use N"."""
        samples = self.samples(task)
        lines = [(("Last three times: " if len(samples) == 3 else "Last two times: ")
                  + " \u00b7 ".join(
            items.minutes_text(self.measured_minutes(t)) for t in samples), GREY)]
        place = self.value(task, "place")
        if place is not None:
            name = items.weekday(place["day"])
            r = self.free(place["day"]) - (n - self.value(task, "len"))
            if r > 0:
                lines.append(("%s would have %s free" % (name, items.minutes_text(r)), GREY))
            elif r == 0:
                lines.append(("%s would fit exactly" % name, GREY))
            else:
                lines.append(("%s would be %s over" % (name, items.minutes_text(-r)), AMBER))
        return lines

    def use_usual(self, task, n):
        """8.5, "Use N"."""
        self._act(self.now(), [(self.series_of(task), "len", n)])

    def keep_length(self, task, n):
        """8.5, "Keep"."""
        self._act(self.now(), [(self.series_of(task), "kept", n)])
