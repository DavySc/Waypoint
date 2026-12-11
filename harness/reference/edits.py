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
        self._act(self.now(), [(self.series_of(task), "title", title)])

    def set_icon(self, task, icon):
        """3.3."""
        # 3.3: the icon control offers only the icons of 10.6 and the
        # priority control only 0-3, so there is no action with another
        # value: asking the reference for one is an error of the caller.
        if not isinstance(icon, str) or icon not in items.ICONS:
            raise ValueError("not an icon name of 10.6: %r" % (icon,))
        self._act(self.now(), [(self.series_of(task), "icon", icon)])

    def set_priority(self, task, prio):
        """3.3.  0 none, 1 low, 2 medium, 3 high."""
        if not items.is_int(prio, 0, 4):       # 3.3, as for the icon
            raise ValueError("not a priority of 2.1: %r" % (prio,))
        self._act(self.now(), [(self.series_of(task), "prio", prio)])
