"""Reference for the edits of a task's title, icon and priority: SPEC.md 3.3.

A mixin for `Install` (install.py), which has the length of 3.3 already.
"""

from harness.reference import items


class TaskEdits:
    def set_title(self, task, text):
        """3.3: the title as typed.  An empty one does nothing."""
        title = items.clean_title(items.entered_text(text))
        if title == "":
            return
        self._act(self.now(), [(task, "title", title)])

    def set_icon(self, task, icon):
        """3.3."""
        # SPEC? 3.3 says "write that field" and names no refusal for an
        # icon that is not one of 10.6, or a priority outside 0-3.
        # Reading 1: the controls of the task view offer only the allowed
        # values, so there is no such action.  Reading 2: the value is
        # written as given and 1.6 then shows the default.  Reading 1 is
        # taken: asking the reference for it is an error of the caller.
        if not isinstance(icon, str) or icon not in items.ICONS:
            raise ValueError("not an icon name of 10.6: %r" % (icon,))
        self._act(self.now(), [(task, "icon", icon)])

    def set_priority(self, task, prio):
        """3.3.  0 none, 1 low, 2 medium, 3 high."""
        if not items.is_int(prio, 0, 4):       # SPEC? as for the icon
            raise ValueError("not a priority of 2.1: %r" % (prio,))
        self._act(self.now(), [(task, "prio", prio)])
