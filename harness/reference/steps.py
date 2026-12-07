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
                and items.kind_of(task) == "t" and self.visible(task))

    def steps(self, task):
        """4.3: the visible steps of a task, in the order shown."""
        found = [s for s in self.step_ids()
                 if self.value(s, "task") == task and self.step_visible(s)]
        return sorted(found, key=lambda s: (self.value(s, "pos"), s.encode()))

    def create_step(self, task, text):
        """3.8.  Returns the new id, or None when the text is empty."""
        # SPEC? 3.8 does not say what creating a step on a task that is
        # not visible does.  Reading 1: the create-step input belongs to
        # an open task view (0.7), and a task view exists only for a
        # visible task (10.7), so the action cannot happen.  Reading 2
        # (taken, the literal one): the step is written; the task has no
        # visible steps, so `pos` is 1; the step is not visible (2.6).
        title = items.clean_title(items.entered_text(text))
        if title == "":
            return None
        there = [self.value(s, "pos") for s in self.steps(task)]
        pos = min(1 + max(there), LIMIT - 1) if there else 1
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

    def tick_step(self, step):
        self._act(self.now(), [(step, "done", True)])

    def untick_step(self, step):
        self._act(self.now(), [(step, "done", False)])

    def delete_step(self, step):
        self._act(self.now(), [(step, "deleted", True)])

    def move_step(self, step, index):
        """3.8: move a step so that it is number `index` (from 0) of the
        list of 4.3."""
        order = self.steps(self.value(step, "task"))
        # A step that is not in a list of 4.3, or a place that list does
        # not have, cannot be dropped on by the user: nothing to do.
        if step not in order or not items.is_int(index, 0, len(order)):
            return
        # SPEC? "Move a step to a new place": dropped where it already
        # is.  Reading 1 (taken): that is not a new place, so it is not
        # this action and nothing is written.  Reading 2: it is still the
        # edit of 3.8, which writes 1, 2, 3, ... and so renumbers steps
        # whose `pos` had gaps or ties.
        if order.index(step) == index:
            return
        order.remove(step)
        order.insert(index, step)
        self._act(self.now(), [(s, "pos", n + 1) for n, s in enumerate(order)])
