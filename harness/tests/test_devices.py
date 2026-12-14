"""The devices in Settings and the device's name on the reference (SPEC.md
1.15, 2.5a, section 2, 10.2); docs/PLAN.md "Devices in Settings (sync
health)".

Every test takes the class of the reference, so that the planted bugs at
the end can be run through the same tests (STYLE.md TEST-5).
"""

import pytest

from harness.reference import items
from harness.reference.install import Install
from harness.reference.line import write_line
from harness.reference.storage import App
from harness.tests.lists_kit import MONDAY, count, install, last, later, task
from harness.tests.storage_kit import ID, OTHER, THIRD, Device

DAY = 86_400_000
ME = "d" + ID


def deliver(a, by, l, writes, c=0):
    """A line of the install `by`, with the stamp (l, c, by), read at once."""
    line = write_line(l, c, by, writes)
    if isinstance(a, App):
        files = a.disk.folders[a.folder_path].files
        files.setdefault(by + ".log", bytearray()).extend(line)
        a.read_pass()
    else:
        assert a.apply_line(line)


def settings(a):
    a.press("show_view", "settings")
    return a.screen()["settings"]


def lines(a):
    shown = settings(a)
    return shown["this_device"], shown["devices"]


# ---- 1.15: the device's name ----------------------------------------------------------------

def test_the_name_is_written_when_it_differs(new=App):
    # covers: 1.15, 2.5a, 0.3, 3.1, 1.12
    a = install(new)
    before = count(a)
    later(a, a.press, "set_device_name", " Office\tPC　")
    assert count(a) == before + 1 and last(a) == [(ME, "name", "Office PC")]
    assert a.value(ME, "name") == "Office PC"
    # The same name after cleaning, an empty one, white space: nothing.
    for same in ("Office PC", "  Office PC ", "", "   ", "　"):
        later(a, a.press, "set_device_name", same)
        assert count(a) == before + 1, same
    later(a, a.press, "set_device_name", "e" * 230)
    assert last(a) == [(ME, "name", "e" * 200)]
    # 0.3: a lone surrogate is dropped.
    later(a, a.press, "set_device_name", "lone\ud800 one")
    assert last(a) == [(ME, "name", "lone one")]
    assert lines(a)[0] == "This device: lone one"


def test_the_name_is_no_user_action(new=App):
    # covers: 1.15, 0.7, 7.1, 10.7
    a = install(new)
    t = task(a, 1, "Report", MONDAY, 1)
    later(a, a.set_length, t, 30)               # a slot of 7.1, on offer
    a.clock.advance(20_000)                     # and gone again (7.4)
    later(a, a.press, "open_task", t)
    a.field_changed(("title", None), "Report two")
    shown = a.screen()
    assert shown["next_change"] is None
    later(a, a.press, "set_device_name", "Office PC")
    assert last(a) == [(ME, "name", "Office PC")]
    after = a.screen()
    # No undo slot (next_change has no expiry), no commit, nothing closed.
    assert after["next_change"] is None
    assert after["task"] is not None and after["task"]["title"]["content"] == "Report two"
    assert a.value(t, "title") == "Report"


def test_the_name_keeps_the_folder_error(new=App):
    # covers: 1.15, 3.10
    a = install(new)
    a.press("show_view", "settings")
    a.press("change_folder", "/missing")
    assert a.screen()["settings"]["folder_error"] == "Cannot use this folder"
    a.press("set_device_name", "Office PC")
    assert a.screen()["settings"]["folder_error"] == "Cannot use this folder"


def test_no_name_in_folder_unavailable_mode(new=App):
    # covers: 1.15, 1.10, 1.12
    device = Device(new)
    a = device.start()
    t = task(a, 1, "Report")
    device.folder.fail_append = 1
    later(a, a.tick, t)                         # 1.12 step 5 fails: the mode (1.10)
    assert a.screen()["banner"] == "Folder unavailable"
    before = device.own()
    a.press("set_device_name", "Office PC")
    assert device.own() == before
    a.thirty_seconds_passed()                   # the attempt ends the mode
    assert a.screen()["banner"] is None
    assert device.own() == before and a.value(ME, "name") == ""
    # Given again at the next start.
    b = device.start()
    b.press("set_device_name", "Office PC")
    assert b.value(ME, "name") == "Office PC" and device.own() != before


# ---- 1.15: the lines of Settings ------------------------------------------------------------

def test_this_device_and_no_other(new=Install):
    # covers: 1.15, 10.2
    a = install(new)
    assert lines(a) == ("This device: " + ID[:8], [])
    task(a, 1, "Report")
    later(a, a.press, "set_device_name", "Office PC")
    # The own edits make no line of their own.
    assert lines(a) == ("This device: Office PC", [])


def test_other_devices_by_last_change(new=Install):
    # covers: 1.15, 1.5, 0.3
    a = install(new)
    now = a.now()
    deliver(a, OTHER, now - 3 * DAY, [("t" + "1" * 16, "title", "A")])
    deliver(a, THIRD, now - 5 * DAY, [("t" + "2" * 16, "title", "B")])
    deliver(a, THIRD, now - 2 * DAY, [("d" + THIRD, "name", "Phone")])
    # THIRD's last change is its greatest l (2 days back); ahead of OTHER's.
    assert lines(a)[1] == ["Phone · last change 2 days ago",
                           OTHER[:8] + " · last change 3 days ago"]
    deliver(a, OTHER, now - 2 * DAY, [("t" + "1" * 16, "prio", 1)])
    # A tie: by id.
    assert lines(a)[1] == [OTHER[:8] + " · last change 2 days ago",
                           "Phone · last change 2 days ago"]
    # An entry that lost to a greater write is no entry: OTHER's title goes.
    deliver(a, THIRD, now, [("t" + "1" * 16, "prio", 2)])
    assert lines(a)[1] == ["Phone · last change today",
                           OTHER[:8] + " · last change 3 days ago"]


def test_days_count_from_the_start_of_today(new=Install):
    # covers: 1.15, 0.1
    a = install(new)                            # nine in the morning
    start = a.today_start()
    cases = [(start + 3 * DAY, "today"), (start, "today"), (start - 1, "yesterday"),
             (start - DAY, "yesterday"), (start - DAY - 1, "2 days ago"),
             (start - 2 * DAY, "2 days ago"), (start - 40 * DAY + 1, "40 days ago")]
    for k, (l, want) in enumerate(cases):
        other = "%016x" % (0x100 + k)
        b = install(new)
        deliver(b, other, l, [("t" + "3" * 16, "title", "A")])
        assert lines(b)[1] == [other[:8] + " · last change " + want], (l - start, want)


def test_days_in_another_time_zone(new=Install):
    # covers: 1.15, 0.1
    a = install(new)
    a.clock.utc_offset_min = -600               # still Sunday there: 23:00
    start = a.today_start()
    assert a.now() - start == 23 * 3_600_000
    deliver(a, OTHER, start - 1, [("t" + "3" * 16, "title", "A")])
    assert lines(a)[1] == [OTHER[:8] + " · last change yesterday"]
    # One in the morning there, the day before in UTC.
    deliver(a, THIRD, start + 3_600_000, [("t" + "4" * 16, "title", "B")])
    assert lines(a)[1] == [THIRD[:8] + " · last change today",
                           OTHER[:8] + " · last change yesterday"]


def test_names_of_other_devices(new=Install):
    # covers: 1.15, 2.5a, 1.6
    a = install(new)
    now = a.now()
    for k, value in enumerate([" padded ", 5, "", "f" * 201, None, "Laptop"]):
        deliver(a, OTHER, now - DAY, [("d" + OTHER, "name", value)], c=k)
        want = "Laptop" if value == "Laptop" else OTHER[:8]
        assert lines(a)[1] == [want + " · last change yesterday"], value
    assert items.kind_of("d" + OTHER) == "d" and items.kind_of("d" + OTHER[:15]) is None


# ---- 1.15: conflict copies ------------------------------------------------------------------

def test_conflict_copies(new=App):
    # covers: 1.15, 1.1, 3.10
    device = Device(new)
    a = device.start()
    assert settings(a)["conflict_copies"] is None
    files = device.folder.files
    files[OTHER + ".log"] = bytearray()
    files["notes.txt"] = bytearray()
    files["x.log"] = bytearray()
    files[OTHER.upper() + ".sync-conflict-1.log"] = bytearray()     # no log (1.1)
    a.read_pass()
    assert settings(a)["conflict_copies"] is None
    files[ID + ".sync-conflict-20261207-1.log"] = bytearray()
    a.read_pass()
    assert settings(a)["conflict_copies"] == "1 conflict copy in the folder"
    files[OTHER + ".from-5-0.log"] = bytearray()
    a.read_pass()
    assert settings(a)["conflict_copies"] == "2 conflict copies in the folder"
    # A pass that cannot list the folder changes nothing.
    device.folder.available = False
    a.read_pass()
    assert a.screen()["banner"] == "Folder unavailable"
    assert settings(a)["conflict_copies"] == "2 conflict copies in the folder"


# ---- planted bugs: each must make a test above fail (STYLE.md TEST-5) -----------------------

class WrittenEvenWhenEqual(App):
    """No test of the name before the edit, and 1.12 step 1 skipped for
    it: a line at every start."""
    def set_device_name(self, text):
        name = items.clean_title(items.entered_text(text))
        if name:
            self._kept = lambda cache, writes: list(writes)
            try:
                self.edit(self.now(), [("d" + self.id, "name", name)])
            finally:
                del self._kept


class NameNotCleaned(Install):
    def set_device_name(self, text):
        name = items.entered_text(text)
        if name.strip() and name != self.value("d" + self.id, "name"):
            self.edit(self.now(), [("d" + self.id, "name", name)])


class NameNotEntered(Install):
    """0.3 left out: the lone surrogate stays (and the line cannot carry it)."""
    def set_device_name(self, text):
        name = items.clean_title(text)
        if name and name != self.value("d" + self.id, "name"):
            self.edit(self.now(), [("d" + self.id, "name", name.replace("\ud800", "?"))])


class NameFillsAnUndoSlot(Install):
    def set_device_name(self, text):
        name = items.clean_title(items.entered_text(text))
        item = "d" + self.id
        if name and name != self.value(item, "name"):
            _, stamp, _ = self.edit(self.now(), [(item, "name", name)])
            if stamp is not None:
                self._slots()[item, "name"] = ("", name, stamp)


class NameIsAUserAction(Install):
    """The name goes through press: the commit of 0.7 first."""
    def set_device_name(self, text):
        self._commit_before()
        super().set_device_name(text)


class NameEndsTheFolderError(App):
    def set_device_name(self, text):
        self.ui.folder_error = None
        super().set_device_name(text)


class NameInFolderUnavailableMode(App):
    def set_device_name(self, text):
        was, self.unavailable = self.unavailable, False
        try:
            super().set_device_name(text)
        finally:
            self.unavailable = was


class NameKeptForLater(App):
    """A name given in the mode is written when the mode ends."""
    def set_device_name(self, text):
        if self.unavailable:
            self.__dict__["_waiting"] = text
            return
        super().set_device_name(text)

    def after_read_pass(self, now):
        super().after_read_pass(now)
        waiting = self.__dict__.pop("_waiting", None)
        if waiting is not None:
            self.set_device_name(waiting)


class OwnDeviceListed(Install):
    def other_devices(self):
        last = {}
        for edit, _ in self.cache().values():
            last[edit.d] = max(edit.l, last.get(edit.d, -1))
        return sorted(last.items(), key=lambda dl: (-dl[1], dl[0]))


class OrderedByFirstChange(Install):
    def other_devices(self):
        first = {}
        for edit, _ in self.cache().values():
            if edit.d != self.id:
                first[edit.d] = min(edit.l, first.get(edit.d, 2 ** 53))
        return sorted(first.items(), key=lambda dl: (-dl[1], dl[0]))


class TieByIdDescending(Install):
    def other_devices(self):
        return sorted(super().other_devices(), key=lambda dl: (-dl[1], [-ord(c) for c in dl[0]]))


class ByEveryLine(Install):
    """The last change from every line read, not from the cache's entries."""
    def other_devices(self):
        last = {}
        for edit in self.edits:
            if edit.d != self.id:
                last[edit.d] = max(edit.l, last.get(edit.d, -1))
        return sorted(last.items(), key=lambda dl: (-dl[1], dl[0]))


class YesterdayOffByOne(Install):
    def last_change_text(self, l):
        start = self.today_start()
        if l >= start:
            return "today"
        n = (start - l) // DAY + 1
        return "yesterday" if n == 1 else "%d days ago" % n


class TodayAfterTheStrictStart(Install):
    def last_change_text(self, l):
        if l == self.today_start():
            return "yesterday"
        return super().last_change_text(l)


class DaysFromNow(Install):
    """24 hours back from now, not from the start of today."""
    def last_change_text(self, l):
        if l >= self.now() - DAY:
            return "today"
        n = -((l - self.now() + DAY) // DAY)
        return "yesterday" if n == 1 else "%d days ago" % n


class FutureNotToday(Install):
    def last_change_text(self, l):
        if l >= self.today_start() + DAY:
            return "%d days ago" % ((self.today_start() - l) // DAY)
        return super().last_change_text(l)


class DaysByUtc(Install):
    """The start of today in UTC, not the local one."""
    def last_change_text(self, l):
        start = self.now() // DAY * DAY
        if l >= start:
            return "today"
        n = -((l - start) // DAY)
        return "yesterday" if n == 1 else "%d days ago" % n


class EmptyNameShown(Install):
    def device_name(self, install_id):
        return self.value("d" + install_id, "name")


class FallbackToTheItemId(Install):
    def device_name(self, install_id):
        return self.value("d" + install_id, "name") or ("d" + install_id)[:8]


class AnyStringIsAName(Install):
    def device_name(self, install_id):
        entry = self.cache().get(("d" + install_id, "name"))
        if entry is not None and isinstance(entry[1].value, str) and entry[1].value:
            return entry[1].value
        return super().device_name(install_id)


class AnyValueIsAName(Install):
    def device_name(self, install_id):
        entry = self.cache().get(("d" + install_id, "name"))
        if entry is not None and entry[1].value not in ("", None):
            return str(entry[1].value)
        return super().device_name(install_id)


class CountsTheOwnLog(App):
    def conflict_text(self):
        self.conflicts += 1
        try:
            return super().conflict_text()
        finally:
            self.conflicts -= 1


class CountsEveryFile(App):
    def _read_logs(self):
        complete = super()._read_logs()
        try:
            names = self._folder().list()
        except Exception:
            return complete
        self.conflicts = sum(1 for n in names if len(n) != 20 or not n.endswith(".log"))
        return complete


class CountsByThePrefix(App):
    """Copies of the own log only (the own-id logs of 1.7)."""
    def _read_logs(self):
        complete = super()._read_logs()
        try:
            names = self._folder().list()
        except Exception:
            return complete
        self.conflicts = sum(1 for n in names if n.startswith(self.id) and n != self.own)
        return complete


class ZeroWhenNotListed(App):
    def _read_logs(self):
        complete = super()._read_logs()
        if not complete and not self.disk.folder(self.folder_path).available:
            self.conflicts = 0
        return complete


class OneCopiesInTheFolder(App):
    def conflict_text(self):
        n = self.conflicts
        return None if n == 0 else "%d conflict copies in the folder" % n


PLANTED = [
    (WrittenEvenWhenEqual, test_the_name_is_written_when_it_differs),
    (NameNotCleaned, test_the_name_is_written_when_it_differs),
    (NameNotEntered, test_the_name_is_written_when_it_differs),
    (NameFillsAnUndoSlot, test_the_name_is_no_user_action),
    (NameIsAUserAction, test_the_name_is_no_user_action),
    (NameEndsTheFolderError, test_the_name_keeps_the_folder_error),
    (NameInFolderUnavailableMode, test_no_name_in_folder_unavailable_mode),
    (NameKeptForLater, test_no_name_in_folder_unavailable_mode),
    (OwnDeviceListed, test_this_device_and_no_other),
    (OrderedByFirstChange, test_other_devices_by_last_change),
    (TieByIdDescending, test_other_devices_by_last_change),
    (ByEveryLine, test_other_devices_by_last_change),
    (YesterdayOffByOne, test_days_count_from_the_start_of_today),
    (TodayAfterTheStrictStart, test_days_count_from_the_start_of_today),
    (DaysFromNow, test_days_count_from_the_start_of_today),
    (FutureNotToday, test_days_count_from_the_start_of_today),
    (DaysByUtc, test_days_in_another_time_zone),
    (EmptyNameShown, test_this_device_and_no_other),
    (FallbackToTheItemId, test_names_of_other_devices),
    (AnyStringIsAName, test_names_of_other_devices),
    (AnyValueIsAName, test_names_of_other_devices),
    (CountsTheOwnLog, test_conflict_copies),
    (CountsEveryFile, test_conflict_copies),
    (CountsByThePrefix, test_conflict_copies),
    (ZeroWhenNotListed, test_conflict_copies),
    (OneCopiesInTheFolder, test_conflict_copies),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 1.15, 2.5a
    with pytest.raises(AssertionError):
        test(planted)
