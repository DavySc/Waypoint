"""Reference for steps: SPEC.md 2.6 (visible steps), 3.8 and 4.3.

A mixin for `Install` (install.py).  Everything is recomputed from the
cache on each question.
"""

from harness.reference import items
from harness.reference.line import LIMIT


class Steps:
    def step_ids(self):
        return sorted({i for i, _ in self.cache() if items.kind_of(i) == "s"})

    def step_visible(self, step):
        """2.6."""
        task = self.value(step, "task")
        return (self.value(step, "title") != "" and not self.value(step, "deleted")
                and items.kind_of(task) == "t"
                and (self.visible(task) or self.live_series(task)))

    def steps(self, task):
        """4.3: the visible steps of a task, in the order shown; of an
        occurrence, its series' (2.7)."""
        task = self.series_of(task)
        found = [s for s in self.step_ids()
                 if self.value(s, "task") == task and self.step_visible(s)]
        return sorted(found, key=lambda s: (self.value(s, "pos"), s.encode()))

    def create_step(self, task, text):
        """3.8.  Returns the new id, or None when the text is empty."""
        # Unreachable from a user event: the create-step input belongs to
        # an open task view (0.7), a task view exists only for a visible
        # task (10.7), and its commit follows refresh(), which closes the
        # view of a task that is no longer visible.  Called directly (the
        # tests do), the step is written as 3.8 says: the task has no
        # visible steps, so `pos` is 1; the step is not visible (2.6).
        title = items.clean_title(items.entered_text(text))
        if title == "":
            return None
        there = [self.value(s, "pos") for s in self.steps(task)]
        pos = min(1 + max(there), LIMIT - 1) if there else 1
        task = self.series_of(task)                                     # 2.7
        step = "s" + self.rng.bytes(8).hex()
        self._act(self.now(), [(step, "task", task), (step, "title", title),
                               (step, "pos", pos)])
        return step

    def rename_step(self, step, text):
        """3.8: edit the title.  An empty one does nothing."""
        title = items.clean_title(items.entered_text(text))
        if title == "":
            return
        self._act(self.now(), [(step, "title", title)])

    def set_step_icon(self, step, icon):
        """3.8: edit the icon.  The control offers only the icons of 10.6,
        as 3.3 says for a task's (edits.py set_icon)."""
        if not isinstance(icon, str) or icon not in items.ICONS:
            raise ValueError("not an icon name of 10.6: %r" % (icon,))
        self._act(self.now(), [(step, "icon", icon)])

    def tick_step(self, step):
        self._act(self.now(), [(step, "done", True)])

    def tick_step(self, step, task=None):
        """3.8, on `task` (by default the step's own): on an occurrence its
        tick of the step (2.7)."""
        self._tick_step(step, True, task)

    def untick_step(self, step, task=None):
        self._tick_step(step, False, task)

    def _tick_step(self, step, done, task):
        if task is not None and self.occurrence(task) is not None:
            self._act(self.now(), [(task, step, done)])
        else:
            self._act(self.now(), [(step, "done", done)])

    def delete_step(self, step):
        self._act(self.now(), [(step, "deleted", True)])

    def move_step(self, step, before):
        """3.8: move a step to a new place in the list of 4.3, given as
        "before step `before`" or, when `before` is None, "at the end"."""
        order = self.steps(self.value(step, "task"))
        # A step that is not in a list of 4.3 cannot be dragged, and it
        # can be dropped only before "another visible step of the task".
        if step not in order or before == step \
                or (before is not None and before not in order):
            return
        new = [s for s in order if s != step]
        new.insert(len(new) if before is None else new.index(before), step)
        # 3.8: "Moving a step to the place it already has does nothing":
        # steps whose `pos` had gaps or ties are not renumbered.
        if new == order:
            return
        self._act(self.now(), [(s, "pos", n + 1) for n, s in enumerate(new)])
