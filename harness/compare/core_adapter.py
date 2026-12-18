"""The adapter for the C core (core/include/waypoint.h), for the random
comparison.

NOT RUN YET: the core does not exist.  What can be checked without it is
checked in harness/tests/test_compare_core.py: the ctypes mirror of every
struct against the header as gcc lays it out, the four interfaces on the
fakes, and that every `screen()` of the reference survives the way into
a `wp_screen` and back (so the header has a place for all of it).  The
calls into the library (`Core`) are written from the header alone.

How the fakes reach the core:
  - Cache faults.  The fakes' `fail_cache` and `fail_cache_after` stay
    the truth: they are passed on with `wp_test_fail_cache` before every
    call (and before `wp_open`, with a null core) and read back with
    `wp_test_cache_faults_left` after it, so that the simulator sees the
    faults the core has not used yet, as on the reference.
    waypoint_test.h lists what one transaction is, as the reference
    counts them.  A cache deleted
    behind the app is the file at `cache_path` removed; 1.9 notices it
    only at the next start, and an open SQLite file that is unlinked
    goes on working on POSIX.  (On Windows the removal of an open file
    fails; this adapter is for POSIX.)
  - Every storage object gets a cache file of its own (`cache_file`).
  - Exceptions do not cross C: see `Trouble`.  The fakes' "the app dies"
    faults end the process at that point (no later callback reaches the
    fakes) and `Died` is raised when the core returns.

Open points for whoever builds the core:
  - The keys of app-private storage are taken to be WP_KEY_INSTALL_ID
    and WP_KEY_FOLDER of the header.
  - Unicode: the reference uses Python's tables (reference/usually.py);
    the core must bundle a utf8proc of the same Unicode version.
"""

import ctypes
import json
import os
import shutil
import tempfile
import weakref
from ctypes import (
    CFUNCTYPE, POINTER, Structure, c_bool, c_char, c_char_p, c_int, c_int64,
    c_size_t, c_uint8, c_uint64, c_void_p)

from harness.compare.adapter import Implementation
from harness.fakes.interfaces import Died, FolderError

PARTS = 4
DAYS_MAX = 14                            # WP_DAYS_MAX
VIEWS = ("day", "todo", "settings", "month")
COLOURS = ("plain", "amber", "grey")
TIMERS = (None, "start", "stop")
FOLDS = (None, "folded", "unfolded")             # wp_fold
REPEATS = (None, "day", "weekday", "week", "month")   # wp_repeat (3.13)
UNDO_FIELDS = ("place", "len", "deleted", "seg")
FIELD_KINDS = ("title", "length", "step_title", "budget", "create_task",
               "create_todo", "create_step", "minutes_spent",
               "add_title", "add_length", "add_step", "typed_minutes")
OK, EXIT_ALREADY_RUNNING, EXIT_NO_LOCAL_DATA, RESTART, NO_MEMORY, INVALID_ARGUMENT = range(6)
NOTHING_DUE = 2 ** 63 - 1             # INT64_MAX: wp_screen.next_change
EXITS = {EXIT_ALREADY_RUNNING: "already running",
         EXIT_NO_LOCAL_DATA: "Cannot open local data", RESTART: "restart"}


# ---- the structs of waypoint.h ------------------------------------------------

EACH = CFUNCTYPE(None, c_void_p, c_char_p)


class WpClock(Structure):
    _fields_ = [("ctx", c_void_p),
                ("now_ms", CFUNCTYPE(c_int64, c_void_p)),
                ("local_date", CFUNCTYPE(None, c_void_p, POINTER(c_int),
                                         POINTER(c_int), POINTER(c_int))),
                ("today_start_ms", CFUNCTYPE(c_int64, c_void_p))]


class WpRandom(Structure):
    _fields_ = [("ctx", c_void_p),
                ("bytes", CFUNCTYPE(None, c_void_p, POINTER(c_uint8), c_size_t))]


class WpFolder(Structure):
    _fields_ = [
        ("ctx", c_void_p),
        ("list", CFUNCTYPE(c_bool, c_void_p, c_char_p, EACH, c_void_p)),
        ("create", CFUNCTYPE(c_bool, c_void_p, c_char_p)),
        ("can_write", CFUNCTYPE(c_bool, c_void_p, c_char_p)),
        ("size", CFUNCTYPE(c_bool, c_void_p, c_char_p, c_char_p, POINTER(c_uint64))),
        ("read", CFUNCTYPE(c_bool, c_void_p, c_char_p, c_char_p, c_uint64,
                           POINTER(c_uint8), c_size_t, POINTER(c_size_t))),
        ("append", CFUNCTYPE(c_bool, c_void_p, c_char_p, c_char_p,
                             POINTER(c_uint8), c_size_t)),
        ("flush", CFUNCTYPE(c_bool, c_void_p, c_char_p, c_char_p))]


class WpPrivate(Structure):
    _fields_ = [
        ("ctx", c_void_p),
        ("get", CFUNCTYPE(c_bool, c_void_p, c_char_p, POINTER(c_uint8), c_size_t,
                          POINTER(c_size_t))),
        ("put", CFUNCTYPE(c_bool, c_void_p, c_char_p, POINTER(c_uint8), c_size_t)),
        ("take_lock", CFUNCTYPE(c_bool, c_void_p)),
        ("delete_cache", CFUNCTYPE(c_bool, c_void_p)),
        ("default_folder", c_char_p),
        ("cache_path", c_char_p)]


class WpHost(Structure):
    _fields_ = [("clock", WpClock), ("random", WpRandom), ("folder", WpFolder),
                ("private_storage", WpPrivate)]


class WpId(Structure):
    _fields_ = [("text", c_char * 18)]


class WpDay(Structure):
    _fields_ = [("text", c_char * 11)]


class WpField(Structure):
    _fields_ = [("kind", c_int), ("item", WpId), ("index", c_int)]


class WpText(Structure):
    _fields_ = [("text", c_char_p), ("colour", c_int), ("tappable", c_bool)]


class WpInput(Structure):
    _fields_ = [("content", c_char_p), ("enabled", c_bool)]



class WpStamp(Structure):
    _fields_ = [("l", c_int64), ("c", c_int64), ("d", c_char * 17)]


class WpUndoOffer(Structure):
    _fields_ = [("text", c_char_p), ("task", WpId), ("field", c_int), ("stamp", WpStamp)]


class WpCardStep(Structure):
    _fields_ = [("step", WpId), ("title", c_char_p), ("ticked", c_bool), ("icon", c_char_p)]


class WpCard(Structure):
    _fields_ = [("task", WpId), ("icon", c_char_p), ("title", c_char_p),
                ("ticked", c_bool), ("priority", c_char_p),
                ("texts", WpText * 4), ("text_count", c_size_t),
                ("timer", c_int), ("timer_display", c_char_p),
                ("length_undo", WpUndoOffer),
                ("fold", c_int), ("steps", POINTER(WpCardStep)), ("step_count", c_size_t),
                ("typed_undo", WpUndoOffer),
                ("repeat", c_int)]


class WpGroup(Structure):
    _fields_ = [("heading", c_char_p), ("cards", POINTER(WpCard)),
                ("card_count", c_size_t), ("prio", c_int), ("create", WpInput)]


class WpSuggestion(Structure):
    _fields_ = [("title", c_char_p), ("icon", c_char_p), ("reason", c_char_p),
                ("added", c_bool)]


class WpPart(Structure):
    _fields_ = [("heading", c_char_p), ("cards", POINTER(WpCard)),
                ("card_count", c_size_t), ("create", WpInput)]


class WpStep(Structure):
    _fields_ = [("step", WpId), ("title", WpInput), ("ticked", c_bool), ("icon", c_char_p)]


class WpShownDay(Structure):
    _fields_ = [("day", WpDay), ("weekday", c_char_p), ("date", c_char_p),
                ("day_line", WpText), ("parts", WpPart * PARTS),
                ("move_undo", WpUndoOffer),
                ("has_next", c_bool), ("next", WpId), ("next_text", c_char_p)]


class WpGlanceCard(Structure):
    _fields_ = [("card", WpCard), ("part", c_int), ("start", c_int), ("len", c_int)]


class WpGlanceDay(Structure):
    _fields_ = [("day", WpDay), ("weekday", c_char_p), ("date", c_char_p),
                ("day_line", WpText), ("cards", POINTER(WpGlanceCard)),
                ("card_count", c_size_t)]


class WpOffer(Structure):
    _fields_ = [("task", WpId), ("title", c_char_p), ("length", c_char_p),
                ("lines", WpText * 2), ("line_count", c_size_t), ("primary", c_bool)]


class WpChip(Structure):
    _fields_ = [("task", WpId), ("icon", c_char_p), ("title", c_char_p), ("ticked", c_bool),
                ("part", c_int)]


class WpMonthDay(Structure):
    _fields_ = [("day", WpDay), ("number", c_char_p), ("in_month", c_bool), ("today", c_bool),
                ("chips", POINTER(WpChip)), ("chip_count", c_size_t)]


class WpAddStep(Structure):
    _fields_ = [("key", c_int), ("title", c_char_p)]


class WpAddSheet(Structure):
    _fields_ = [("title", WpInput), ("icon", c_char_p), ("prio", c_int), ("on_day", c_bool),
                ("day", WpDay), ("date", c_char_p), ("part", c_int), ("start", c_int),
                ("length", WpInput), ("steps", POINTER(WpAddStep)), ("step_count", c_size_t),
                ("create_step", WpInput), ("can_save", c_bool)]


class WpDeviceLine(Structure):
    _fields_ = [("text", c_char_p)]


class WpScreen(Structure):
    _fields_ = [
        ("view", c_int), ("banner", c_char_p), ("can_edit", c_bool),
        ("days", WpShownDay * DAYS_MAX), ("day_count", c_size_t),
        ("groups", POINTER(WpGroup)), ("group_count", c_size_t),
        ("move_undo", WpUndoOffer),
        ("suggestions", POINTER(WpSuggestion)), ("suggestion_count", c_size_t),
        ("budgets", WpInput * 7), ("folder", c_char_p),
        ("damaged_lines", c_char_p), ("clock_warning", c_char_p),
        ("folder_error", c_char_p),
        ("delete_undo", WpUndoOffer),
        ("task", POINTER(WpCard)), ("task_title", WpInput),
        ("task_length", WpInput), ("create_step", WpInput),
        ("task_has_start_control", c_bool), ("task_start", c_int),
        ("steps", POINTER(WpStep)), ("step_count", c_size_t),
        ("panel_open", c_bool), ("panel_day", WpDay), ("offers", POINTER(WpOffer)),
        ("offer_count", c_size_t),
        ("note_use", c_char_p), ("note_keep", c_char_p), ("note_task", WpId),
        ("note_minutes", c_int), ("note_lines", WpText * 2), ("note_line_count", c_size_t),
        ("question", c_char_p), ("minutes_spent", WpInput),
        ("next_change", c_int64),
        ("month", WpDay), ("month_title", c_char_p),
        ("month_days", POINTER(WpMonthDay)), ("month_day_count", c_size_t),
        ("add", POINTER(WpAddSheet)),
        ("glance", WpGlanceDay * 2), ("glance_count", c_size_t),
        ("running", POINTER(WpCard)), ("run_start", c_int64),
        ("has_next", c_bool), ("next", WpId),
        ("typed_label", c_char_p), ("typed_minutes", WpInput), ("typed_done", c_int64),
        ("this_device", c_char_p), ("devices", POINTER(WpDeviceLine)),
        ("device_count", c_size_t), ("conflict_copies", c_char_p),
        ("task_has_repeat_control", c_bool), ("task_repeat", c_int)]


STRUCTS = {"wp_clock": WpClock, "wp_random": WpRandom, "wp_folder": WpFolder,
           "wp_private": WpPrivate, "wp_host": WpHost, "wp_id": WpId,
           "wp_day": WpDay, "wp_field": WpField, "wp_text": WpText,
           "wp_input": WpInput, "wp_stamp": WpStamp, "wp_undo_offer": WpUndoOffer,
           "wp_card_step": WpCardStep, "wp_card": WpCard,
           "wp_group": WpGroup, "wp_part": WpPart, "wp_shown_day": WpShownDay,
           "wp_step": WpStep,
           "wp_offer": WpOffer, "wp_suggestion": WpSuggestion,
           "wp_chip": WpChip, "wp_month_day": WpMonthDay, "wp_add_step": WpAddStep,
           "wp_add_sheet": WpAddSheet,
           "wp_glance_card": WpGlanceCard, "wp_glance_day": WpGlanceDay,
           "wp_device_line": WpDeviceLine, "wp_screen": WpScreen}


# ---- text ---------------------------------------------------------------------

def to_c_text(text):
    """Text for the core: UTF-8 with U+0000 as C0 80 and a surrogate in
    its three-byte form (a pair as two of them, six bytes, as JNI gives
    it), as the header allows for the content of a field."""
    return text.encode("utf-8", "surrogatepass").replace(b"\x00", b"\xc0\x80")


def from_c_text(raw):
    return None if raw is None else raw.decode("utf-8")


def civil(days):
    """(year, month, day) of a number of days since 1970-01-01, for any
    integer (the fake clock can be far outside 1970..9999)."""
    z = days + 719468
    era = z // 146097
    doe = z - era * 146097
    yoe = (doe - doe // 1460 + doe // 36524 - doe // 146096) // 365
    doy = doe - (365 * yoe + yoe // 4 - yoe // 100)
    mp = (5 * doy + 2) // 153
    day = doy - (153 * mp + 2) // 5 + 1
    month = mp + 3 if mp < 10 else mp - 9
    return yoe + era * 400 + (1 if month <= 2 else 0), month, day


# ---- the four interfaces on the fakes ---------------------------------------

class Trouble:
    """What went wrong inside the callbacks of one process of the core.

    ctypes cannot carry an exception through C: one raised in a callback
    is printed and the C caller gets an arbitrary value.  So every
    callback catches everything.  `FolderError` is the fault the fake
    stands for and becomes `false`.  `Died` is the process dying at that
    point: from then on every callback does nothing and fails, as if the
    process were gone, and the caller of the core raises `Died` when the
    core returns (nothing the core did after that point reaches the
    fakes).  Anything else is a bug of the harness or a call the header
    does not allow, and fails the test (STYLE.md TEST-7)."""

    def __init__(self):
        self.died = None
        self.error = None

    def guard(self, body, failed=False):
        def call(*args):
            if self.died is not None or self.error is not None:
                return failed
            try:
                return body(*args)
            except FolderError:
                return failed
            except Died as died:
                self.died = died
            except Exception as error:      # noqa: BLE001 -- see the class
                self.error = error
            return failed
        return call

    def check(self):
        """Raise what happened inside the callbacks of the last call."""
        if self.error is not None:
            raise HarnessError("a callback of the core raised %r" % (self.error,)) \
                from self.error
        if self.died is not None:
            raise self.died


class HarnessError(Exception):
    """Something went wrong in the harness, not in the core (TEST-7)."""


def make_host(clock, rng, private, disk, cache_path, trouble=None):
    """A `wp_host` whose calls go to the fakes.  Returns (host, keep):
    both must stay alive as long as the core uses the host (its strings
    live in `host`).  `trouble`
    (a Trouble) collects what the callbacks could not return to C."""
    trouble = trouble or Trouble()

    def folder_call(body):
        return trouble.guard(lambda *args: bool(body(*args)), False)

    def now_ms(_ctx):
        return max(-2 ** 63, min(clock.now(), 2 ** 63 - 1))

    def local_date(_ctx, year, month, day):
        year[0], month[0], day[0] = [
            max(-2 ** 31, min(v, 2 ** 31 - 1)) for v in civil(clock.local_day())]

    def today_start_ms(_ctx):
        return max(-2 ** 63, min(clock.today_start(), 2 ** 63 - 1))

    # Ids are compared byte for byte.  The rule book leaves open how ids
    # are made from random bytes; waypoint.h (wp_random) pins it to what
    # the reference does, so a core that draws otherwise is reported.
    def random_bytes(_ctx, out, length):
        for i, byte in enumerate(rng.bytes(length)):
            out[i] = byte

    def path(raw):
        return raw.decode("utf-8")

    def list_(_ctx, folder, each, arg):
        for name in disk.folder(path(folder)).list():
            each(arg, name.encode("utf-8"))
        return True

    def create(_ctx, folder):
        # The header: "create the folder if it does not exist"; a folder
        # that exists is not created again, so no fault of creating meets
        # it (the reference does not create an existing folder).
        if not disk.exists(path(folder)):
            disk.create(path(folder))
        return True

    def can_write(_ctx, folder):
        return disk.folder(path(folder)).can_write()

    def size(_ctx, folder, name, out):
        out[0] = disk.folder(path(folder)).size(path(name))
        return True

    def read(_ctx, folder, name, offset, out, length, got):
        data = disk.folder(path(folder)).read(path(name), offset, length)
        for i, byte in enumerate(data):
            out[i] = byte
        got[0] = len(data)
        return True

    def append(_ctx, folder, name, data, length):
        target = disk.folder(path(folder))
        target.create(path(name))       # the header: append creates the file
        if length:                      # "`len` 0 only creates": no fault of
            target.append(path(name), bytes(data[:length]))     # appending meets it
        return True

    def flush(_ctx, folder, name):
        disk.folder(path(folder)).flush(path(name))
        return True

    def get(_ctx, key, out, cap, length):
        value = private.get(path(key)) or b""
        length[0] = len(value)          # also when it does not fit: the size needed
        if len(value) > cap:
            return False
        for i, byte in enumerate(value):
            out[i] = byte
        length[0] = len(value)
        return True

    def put(_ctx, key, data, length):
        private.put(path(key), bytes(data[:length]))
        return True

    def take_lock(_ctx):
        return private.take_lock()

    def delete_cache(_ctx):
        private.delete_cache()
        return True

    host = WpHost()
    keep = []

    def wrap(struct, name, function):
        made = dict(struct._fields_)[name](function)
        keep.append(made)
        return made

    host.clock.now_ms = wrap(WpClock, "now_ms", trouble.guard(now_ms, 0))
    host.clock.local_date = wrap(WpClock, "local_date", trouble.guard(local_date, None))
    host.clock.today_start_ms = wrap(WpClock, "today_start_ms",
                                     trouble.guard(today_start_ms, 0))
    host.random.bytes = wrap(WpRandom, "bytes", trouble.guard(random_bytes, None))
    for name, function in (("list", list_), ("create", create), ("can_write", can_write),
                           ("size", size), ("read", read), ("append", append),
                           ("flush", flush)):
        setattr(host.folder, name, wrap(WpFolder, name, folder_call(function)))
    host.private_storage.get = wrap(WpPrivate, "get", trouble.guard(get, False))
    host.private_storage.put = wrap(WpPrivate, "put", trouble.guard(put, False))
    host.private_storage.take_lock = wrap(WpPrivate, "take_lock",
                                          trouble.guard(take_lock, False))
    host.private_storage.delete_cache = wrap(WpPrivate, "delete_cache",
                                             trouble.guard(delete_cache, False))
    host.private_storage.default_folder = private.default_folder.encode("utf-8")
    host.private_storage.cache_path = cache_path.encode("utf-8")
    return host, keep


# ---- wp_screen to and from the plain data of reference/screen.py ---------------

def _id(c_id):
    return c_id.text.decode("ascii")


def _text(c_text):
    return {"text": from_c_text(c_text.text), "colour": COLOURS[c_text.colour],
            "tappable": bool(c_text.tappable)}


def _input(c_input):
    return {"content": from_c_text(c_input.content), "enabled": bool(c_input.enabled)}


def _stamp(stamp):
    return [stamp.l, stamp.c, stamp.d.decode("ascii")]


def stamp_to_c(stamp):
    """A slot stamp [l, c, d] of screen(), or None (no offer: all zero)."""
    if stamp is None:
        return WpStamp()
    return WpStamp(stamp[0], stamp[1], stamp[2].encode("ascii"))


def _undo(offer):
    if offer.text is None:
        return None
    return {"task": _id(offer.task), "text": from_c_text(offer.text),
            "stamp": _stamp(offer.stamp)}


def _card(card):
    return {"task": _id(card.task), "icon": from_c_text(card.icon),
            "title": from_c_text(card.title), "ticked": bool(card.ticked),
            "priority": from_c_text(card.priority),
            "texts": [_text(card.texts[i]) for i in range(card.text_count)],
            "timer": TIMERS[card.timer],
            "timer_display": from_c_text(card.timer_display),
            "len_undo": from_c_text(card.length_undo.text),
            "len_undo_stamp": None if card.length_undo.text is None
            else _stamp(card.length_undo.stamp),
            "fold": FOLDS[card.fold],
            "steps": [{"step": _id(card.steps[i].step), "title": from_c_text(card.steps[i].title),
                       "ticked": bool(card.steps[i].ticked),
                       "icon": from_c_text(card.steps[i].icon)} for i in range(card.step_count)],
            "typed_undo": None if card.typed_undo.text is None else {  # 6.6, 7.5
                "item": _id(card.typed_undo.task), "text": from_c_text(card.typed_undo.text),
                "stamp": _stamp(card.typed_undo.stamp)},
            "repeat": _repeat(card.repeat)}


def _repeat(value):
    """A wp_repeat as the reference shows it (3.13): None for WP_REPEAT_NEVER."""
    return REPEATS[value] if 0 <= value < len(REPEATS) else value


def _cards(pointer, count):
    return [_card(pointer[i]) for i in range(count)]


def _shown_day(day):
    return {"day": day.day.text.decode("ascii"),
            "weekday": from_c_text(day.weekday), "date": from_c_text(day.date),
            "line": _text(day.day_line), "moved": _undo(day.move_undo),
            "next": {"task": _id(day.next), "text": from_c_text(day.next_text)}
            if day.has_next else None,
            "parts": [{"heading": from_c_text(part.heading),
                       "cards": _cards(part.cards, part.card_count),
                       "create": _input(part.create)} for part in day.parts]}


def _glance(c):
    """10.8: the glance of a `wp_screen`."""
    days = [{"day": g.day.text.decode("ascii"), "weekday": from_c_text(g.weekday),
             "date": from_c_text(g.date), "line": _text(g.day_line),
             "cards": [{"card": _card(g.cards[i].card), "part": g.cards[i].part,
                        "start": None if g.cards[i].start < 0 else g.cards[i].start,
                        "len": g.cards[i].len} for i in range(g.card_count)]}
            for g in (c.glance[k] for k in range(min(c.glance_count, 2)))]
    return {"days": days, "running": _card(c.running[0]) if c.running else None,
            "run_start": c.run_start if c.running else None,
            "next": _id(c.next) if c.has_next else None}


def screen_from_c(c):
    """A `wp_screen` as the plain data `screen()` of the reference gives."""
    view = VIEWS[c.view]
    out = {"view": view, "banner": from_c_text(c.banner), "can_edit": bool(c.can_edit),
           "day": None, "next_days": None, "todo": None, "settings": None,
           "deleted": _undo(c.delete_undo), "task": None, "panel_day": None, "panel": None,
           "note": None, "question": None, "month": None, "add": None,
           "next_change": None if c.next_change == NOTHING_DUE else c.next_change,
           "glance": _glance(c)}
    if view == "day":
        days = [_shown_day(c.days[i]) for i in range(min(c.day_count, DAYS_MAX))]
        # A core that shows no day is compared as it is.
        out["day"], out["next_days"] = (days[0], days[1:]) if days else (None, [])
    if view == "month":
        out["month"] = {"month": c.month.text.decode("ascii")[:7],
                        "title": from_c_text(c.month_title),
                        "days": [_month_day(c.month_days[i])
                                 for i in range(c.month_day_count)]}
    if view in ("day", "todo", "month"):
        out["todo"] = {"moved": _undo(c.move_undo),
                       "groups": [{"heading": from_c_text(c.groups[i].heading),
                                   "cards": _cards(c.groups[i].cards,
                                                   c.groups[i].card_count),
                                   "create": _input(c.groups[i].create)
                                   if c.groups[i].prio >= 0 else None}
                                  for i in range(c.group_count)],
                       "suggested": [{"title": from_c_text(c.suggestions[i].title),
                                      "icon": from_c_text(c.suggestions[i].icon),
                                      "reason": from_c_text(c.suggestions[i].reason),
                                      "added": bool(c.suggestions[i].added)}
                                     for i in range(c.suggestion_count)]}
    if view == "settings":
        out["settings"] = {"budgets": [_input(b) for b in c.budgets],
                           "folder": from_c_text(c.folder),
                           "folder_error": from_c_text(c.folder_error),
                           "damaged": from_c_text(c.damaged_lines),
                           "clock_warning": from_c_text(c.clock_warning),
                           "this_device": from_c_text(c.this_device),          # 1.15
                           "devices": [from_c_text(c.devices[i].text)
                                       for i in range(c.device_count)],
                           "conflict_copies": from_c_text(c.conflict_copies)}
    if c.task:
        out["task"] = {"card": _card(c.task[0]), "title": _input(c.task_title),
                       "length": _input(c.task_length),
                       "start": None if c.task_start < 0 else c.task_start,
                       "has_start_control": bool(c.task_has_start_control),
                       "steps": [{"step": _id(c.steps[i].step),
                                  "title": _input(c.steps[i].title),
                                  "ticked": bool(c.steps[i].ticked),
                                  "icon": from_c_text(c.steps[i].icon)}
                                 for i in range(c.step_count)],
                       "create_step": _input(c.create_step),
                       "typed": None if c.typed_label is None else {      # 6.6
                           "text": from_c_text(c.typed_label),
                           "minutes": _input(c.typed_minutes), "done": c.typed_done},
                       "has_repeat_control": bool(c.task_has_repeat_control),
                       "repeat": _repeat(c.task_repeat)}
    if c.panel_open:
        out["panel_day"] = c.panel_day.text.decode("ascii")
        out["panel"] = [{"task": _id(o.task), "title": from_c_text(o.title),
                         "length": from_c_text(o.length),
                         "lines": [_text(o.lines[k]) for k in range(o.line_count)],
                         "primary": bool(o.primary)}
                        for o in (c.offers[i] for i in range(c.offer_count))]
    if c.note_use is not None:
        out["note"] = {"task": _id(c.note_task), "use": from_c_text(c.note_use),
                       "keep": from_c_text(c.note_keep), "minutes": c.note_minutes,
                       "lines": [_text(c.note_lines[k]) for k in range(c.note_line_count)]}
    if c.question is not None:
        out["question"] = {"text": from_c_text(c.question),
                           "minutes_spent": _input(c.minutes_spent)}
    if c.add:
        a = c.add[0]
        out["add"] = {"title": _input(a.title), "icon": from_c_text(a.icon), "prio": a.prio,
                      "day": a.day.text.decode("ascii") if a.on_day else None,
                      "date": from_c_text(a.date),
                      "part": a.part if a.on_day else None,
                      "start": None if a.start < 0 else a.start,
                      "length": _input(a.length),
                      "steps": [{"key": a.steps[i].key, "title": from_c_text(a.steps[i].title)}
                                for i in range(a.step_count)],
                      "create_step": _input(a.create_step), "can_save": bool(a.can_save)}
    return out


def _month_day(d):
    if not d.day.text:
        return {"day": None, "number": None, "in_month": bool(d.in_month), "today": False,
                "chips": []}
    return {"day": d.day.text.decode("ascii"), "number": from_c_text(d.number),
            "in_month": bool(d.in_month), "today": bool(d.today),
            "chips": [{"task": _id(d.chips[k].task), "icon": from_c_text(d.chips[k].icon),
                       "title": from_c_text(d.chips[k].title),
                       "ticked": bool(d.chips[k].ticked), "part": d.chips[k].part}
                      for k in range(d.chip_count)]}


def screen_to_c(screen):
    """The other way, as a core would fill it.  Used by the tests to see
    that the header holds everything a screen has.  Returns (wp_screen,
    keep)."""
    keep = []

    def text(value):
        return None if value is None else value.encode("utf-8")

    def c_id(value):
        return WpId(value.encode("ascii"))

    def c_text(value):
        return WpText(text(value["text"]), COLOURS.index(value["colour"]),
                      value["tappable"])

    def c_input(value):
        return WpInput(text(value["content"]), value["enabled"])

    def c_undo(line, field):
        if line is None:
            return WpUndoOffer(None, WpId(), field)
        return WpUndoOffer(text(line["text"]), c_id(line["task"]), field,
                           stamp_to_c(line["stamp"]))

    def c_card(card):
        out = WpCard()
        out.task, out.icon, out.title = c_id(card["task"]), text(card["icon"]), text(card["title"])
        out.ticked, out.priority = card["ticked"], text(card["priority"])
        for i, each in enumerate(card["texts"]):
            out.texts[i] = c_text(each)
        out.text_count = len(card["texts"])
        out.timer, out.timer_display = TIMERS.index(card["timer"]), text(card["timer_display"])
        out.length_undo = WpUndoOffer(text(card["len_undo"]), c_id(card["task"]), 1,
                                      stamp_to_c(card["len_undo_stamp"]))
        out.fold = FOLDS.index(card["fold"])
        if card["steps"]:
            out.steps = array(WpCardStep, [WpCardStep(c_id(s["step"]), text(s["title"]),
                                                      s["ticked"], text(s["icon"]))
                                           for s in card["steps"]])
        out.step_count = len(card["steps"])
        typed = card.get("typed_undo")
        out.typed_undo = c_undo(None, 0) if typed is None else c_undo(
            dict(typed, task=typed["item"]), 3)
        out.repeat = REPEATS.index(card["repeat"])
        return out

    def array(kind, values):
        made = (kind * max(1, len(values)))(*values)
        keep.append(made)
        return made

    c = WpScreen()
    c.view, c.banner, c.can_edit = VIEWS.index(screen["view"]), text(screen["banner"]), screen["can_edit"]
    c.delete_undo = c_undo(screen["deleted"], 2)
    day, todo, settings = screen["day"], screen["todo"], screen["settings"]
    if day:
        shown = [day] + (screen.get("next_days") or [])
        for k, each in enumerate(shown):
            out = c.days[k]
            out.day = WpDay(each["day"].encode("ascii"))
            out.weekday, out.date = text(each["weekday"]), text(each["date"])
            out.day_line = c_text(each["line"])
            out.move_undo = c_undo(each["moved"], 0)
            if each.get("next"):
                out.has_next, out.next = True, c_id(each["next"]["task"])
                out.next_text = text(each["next"]["text"])
            for i, part in enumerate(each["parts"]):
                cards = array(WpCard, [c_card(card) for card in part["cards"]])
                out.parts[i] = WpPart(text(part["heading"]), cards, len(part["cards"]),
                                      c_input(part["create"]))
        c.day_count = len(shown)
    if todo:
        c.move_undo = c_undo(todo["moved"], 0)
        groups = []
        for group, prio in zip(todo["groups"], (3, 2, 1, 0, -1)):
            cards = array(WpCard, [c_card(card) for card in group["cards"]])
            create = c_input(group["create"]) if group["create"] is not None else WpInput(b"", False)
            groups.append(WpGroup(text(group["heading"]), cards, len(group["cards"]), prio, create))
        c.groups, c.group_count = array(WpGroup, groups), len(groups)
        suggested = [WpSuggestion(text(s["title"]), text(s["icon"]), text(s["reason"]),
                                  s["added"]) for s in todo.get("suggested", [])]
        c.suggestions, c.suggestion_count = array(WpSuggestion, suggested), len(suggested)
    if settings:
        for i, each in enumerate(settings["budgets"]):
            c.budgets[i] = c_input(each)
        c.folder, c.folder_error = text(settings["folder"]), text(settings["folder_error"])
        c.damaged_lines, c.clock_warning = text(settings["damaged"]), text(settings["clock_warning"])
        c.this_device = text(settings["this_device"])                          # 1.15
        lines = [WpDeviceLine(text(t)) for t in settings["devices"]]
        c.devices, c.device_count = array(WpDeviceLine, lines), len(lines)
        c.conflict_copies = text(settings["conflict_copies"])
    task = screen["task"]
    c.task_start = -1
    if task:
        c.task = array(WpCard, [c_card(task["card"])])
        c.task_title, c.task_length = c_input(task["title"]), c_input(task["length"])
        c.create_step = c_input(task["create_step"])
        c.task_has_start_control = task["has_start_control"]
        c.task_start = -1 if task["start"] is None else task["start"]
        c.steps = array(WpStep, [WpStep(c_id(s["step"]), c_input(s["title"]), s["ticked"],
                                        text(s["icon"]))
                                 for s in task["steps"]])
        c.step_count = len(task["steps"])
        if task.get("typed"):                                               # 6.6
            c.typed_label = text(task["typed"]["text"])
            c.typed_minutes = c_input(task["typed"]["minutes"])
            c.typed_done = task["typed"]["done"]
        c.task_has_repeat_control = task["has_repeat_control"]
        c.task_repeat = REPEATS.index(task["repeat"])
    if screen["panel"] is not None:
        offers = []
        for offer in screen["panel"]:
            made = WpOffer()
            made.task, made.title, made.length = c_id(offer["task"]), text(offer["title"]), text(offer["length"])
            for i, line in enumerate(offer["lines"]):
                made.lines[i] = c_text(line)
            made.line_count, made.primary = len(offer["lines"]), offer["primary"]
            offers.append(made)
        c.panel_open, c.offers, c.offer_count = True, array(WpOffer, offers), len(offers)
        c.panel_day = WpDay(screen["panel_day"].encode("ascii"))
    if screen["note"]:
        c.note_use, c.note_keep = text(screen["note"]["use"]), text(screen["note"]["keep"])
        c.note_task = c_id(screen["note"]["task"])
        c.note_minutes = screen["note"]["minutes"]
        for i, line in enumerate(screen["note"]["lines"]):
            c.note_lines[i] = c_text(line)
        c.note_line_count = len(screen["note"]["lines"])
    if screen["question"]:
        c.question = text(screen["question"]["text"])
        c.minutes_spent = c_input(screen["question"]["minutes_spent"])
    c.next_change = NOTHING_DUE if screen["next_change"] is None else screen["next_change"]
    month = screen.get("month")
    if month:
        c.month = WpDay((month["month"] + "-01").encode("ascii"))
        c.month_title = text(month["title"])
        days = []
        for d in month["days"]:
            chips = array(WpChip, [WpChip(c_id(k["task"]), text(k["icon"]), text(k["title"]),
                                          k["ticked"], k["part"]) for k in d["chips"]])
            days.append(WpMonthDay(WpDay((d["day"] or "").encode("ascii")), text(d["number"]),
                                   d["in_month"], d["today"], chips, len(d["chips"])))
        c.month_days, c.month_day_count = array(WpMonthDay, days), len(days)
    add = screen.get("add")
    if add:
        made = WpAddSheet()
        made.title, made.icon, made.prio = c_input(add["title"]), text(add["icon"]), add["prio"]
        made.on_day = add["day"] is not None
        made.day = WpDay((add["day"] or "").encode("ascii"))
        made.date = text(add["date"])
        made.part = -1 if add["part"] is None else add["part"]
        made.start = -1 if add["start"] is None else add["start"]
        made.length, made.create_step = c_input(add["length"]), c_input(add["create_step"])
        made.steps = array(WpAddStep, [WpAddStep(k["key"], text(k["title"]))
                                       for k in add["steps"]])
        made.step_count, made.can_save = len(add["steps"]), add["can_save"]
        c.add = array(WpAddSheet, [made])
    glance = screen.get("glance")
    if glance:
        for k, each in enumerate(glance["days"]):
            out = c.glance[k]
            out.day = WpDay(each["day"].encode("ascii"))
            out.weekday, out.date = text(each["weekday"]), text(each["date"])
            out.day_line = c_text(each["line"])
            out.cards = array(WpGlanceCard, [
                WpGlanceCard(c_card(g["card"]), g["part"],
                             -1 if g["start"] is None else g["start"], g["len"])
                for g in each["cards"]])
            out.card_count = len(each["cards"])
        c.glance_count = len(glance["days"])
        if glance["running"] is not None:
            c.running = array(WpCard, [c_card(glance["running"])])
            c.run_start = glance["run_start"]
        if glance["next"] is not None:
            c.has_next, c.next = True, c_id(glance["next"])
    return c, keep


def field_to_c(field):
    """A field of reference/fields.py as a `wp_field`."""
    kind, which = field
    if kind == "create_task" and isinstance(which, str):       # "todo0" ... "todo3"
        return WpField(FIELD_KINDS.index("create_todo"), WpId(), int(which[4:]))
    if kind in ("step_title", "title", "length", "create_step"):
        # a field of the task view, named with its task (fields.py)
        return WpField(FIELD_KINDS.index(kind), id_to_c(which), 0)
    return WpField(FIELD_KINDS.index(kind), WpId(), which or 0)


def id_to_c(value):
    """An id, or all zero for None."""
    return WpId() if value is None else WpId(value.encode("ascii"))


# ---- the calls ------------------------------------------------------------------

# press name -> (function of waypoint.h, how its arguments are passed)
PRESSES = {
    "show_view": ("wp_show_view", lambda view: (VIEWS.index(view),)),
    "show_previous_day": ("wp_show_previous_day", None),
    "show_next_day": ("wp_show_next_day", None),
    "show_today": ("wp_show_today", None),
    "open_task": ("wp_open_task", "task"),
    "close_task": ("wp_close_task", lambda task: (id_to_c(task),)),
    "open_panel": ("wp_open_panel", lambda day: (WpDay(day.encode("ascii")),)),
    "set_day_count": ("wp_set_day_count", lambda count: (c_int(count),)),
    "close_panel": ("wp_close_panel", None),
    "open_note": ("wp_open_note", lambda task, where=False: (
        WpId(task.encode("ascii")), c_bool(where))),
    "close_note": ("wp_close_note", lambda task: (id_to_c(task),)),
    "fold_steps": ("wp_fold_steps", "task"),
    "unfold_steps": ("wp_unfold_steps", "task"),
    "set_icon": ("wp_set_icon", lambda task, icon: (
        WpId(task.encode("ascii")), icon.encode("ascii"))),
    "set_priority": ("wp_set_priority", lambda task, prio: (
        WpId(task.encode("ascii")), c_int(prio))),
    "tick": ("wp_tick", "task"),
    "untick": ("wp_untick", "task"),
    "delete_task": ("wp_delete_task", "task"),
    "put_on_todo": ("wp_put_on_todo", "task"),
    "put_on_day": ("wp_put_on_day", lambda task, day, part: (
        WpId(task.encode("ascii")), WpDay(day.encode("ascii")), c_int(part))),
    "drop_on_todo": ("wp_drop_on_todo", lambda task, before: (
        WpId(task.encode("ascii")),
        None if before is None else ctypes.pointer(WpId(before.encode("ascii"))))),
    "drop_on_day": ("wp_drop_on_day", lambda task, day, part, before: (
        WpId(task.encode("ascii")), WpDay(day.encode("ascii")), c_int(part),
        None if before is None else ctypes.pointer(WpId(before.encode("ascii"))))),
    "set_start": ("wp_set_start", lambda task, start: (
        WpId(task.encode("ascii")), c_int(start))),
    "clear_start": ("wp_clear_start", "task"),
    "tick_step": ("wp_tick_step", "task"),
    "untick_step": ("wp_untick_step", "task"),
    "delete_step": ("wp_delete_step", "task"),
    "tick_step_of": ("wp_tick_step_of", lambda task, step: (
        WpId(task.encode("ascii")), WpId(step.encode("ascii")))),
    "untick_step_of": ("wp_untick_step_of", lambda task, step: (
        WpId(task.encode("ascii")), WpId(step.encode("ascii")))),
    "set_repeat": ("wp_set_repeat", lambda task, every: (
        WpId(task.encode("ascii")), c_int(REPEATS.index(every)))),
    "set_step_icon": ("wp_set_step_icon", lambda step, icon: (
        WpId(step.encode("ascii")), icon.encode("ascii"))),
    "move_step": ("wp_move_step", lambda step, before: (
        WpId(step.encode("ascii")),
        None if before is None else ctypes.pointer(WpId(before.encode("ascii"))))),
    "change_folder_tapped": ("wp_change_folder_tapped", None),
    "change_folder": ("wp_change_folder", lambda path: (path.encode("utf-8"),)),
    "move_to_next_day": ("wp_move_to_next_day", "task"),
    "start_timer": ("wp_start_timer", "task"),
    "stop_timer": ("wp_stop_timer", lambda task: (id_to_c(task),)),
    "still_working": ("wp_still_working", None),
    "stop_now": ("wp_stop_now", None),
    "save_minutes_spent": ("wp_save_minutes_spent", None),
    # 1.15: no control; the shell gives the device's name after a start.
    "set_device_name": ("wp_set_device_name", lambda name: (
        name.encode("utf-8", "surrogatepass"),)),
    "save_typed_minutes": ("wp_save_typed_minutes", lambda task, done: (
        id_to_c(task), c_int64(done or 0))),
    "undo": ("wp_undo", lambda task, field, stamp: (
        WpId(task.encode("ascii")), c_int(UNDO_FIELDS.index(field)), stamp_to_c(stamp))),
    # N is 5 or more (8.3); 0 is the N of no note.
    "use_usual": ("wp_use_usual", lambda task, n: (id_to_c(task), c_int(n or 0))),
    "keep_length": ("wp_keep_length", lambda task: (id_to_c(task),)),
    "add_suggestion": ("wp_add_suggestion", lambda title, reason: (
        title.encode("utf-8", "surrogatepass"), reason.encode("utf-8", "surrogatepass"))),
    "take_back_suggestion": ("wp_take_back_suggestion", lambda title, reason: (
        title.encode("utf-8", "surrogatepass"), reason.encode("utf-8", "surrogatepass"))),
    "show_other_suggestions": ("wp_show_other_suggestions", None),
    "show_previous_month": ("wp_show_previous_month", None),
    "show_next_month": ("wp_show_next_month", None),
    "show_this_month": ("wp_show_this_month", None),
    "show_day": ("wp_show_day", lambda day: (WpDay(day.encode("ascii")),)),
    "open_add": ("wp_open_add", lambda day, part: (
        None if day is None else ctypes.pointer(WpDay(day.encode("ascii"))), c_int(part))),
    "add_set_icon": ("wp_add_set_icon", lambda icon: (icon.encode("ascii"),)),
    "add_set_priority": ("wp_add_set_priority", lambda prio: (c_int(prio),)),
    "add_put_on_todo": ("wp_add_put_on_todo", None),
    "add_put_on_day": ("wp_add_put_on_day", lambda day, part: (
        WpDay(day.encode("ascii")), c_int(part))),
    "add_set_start": ("wp_add_set_start", lambda start: (c_int(start),)),
    "add_clear_start": ("wp_add_clear_start", None),
    "add_delete_step": ("wp_add_delete_step", lambda key: (c_int(key),)),
    "add_save": ("wp_add_save", None),
    "add_cancel": ("wp_add_cancel", None),
}


class Core(Implementation):
    """One process of the C core, loaded from a shared library that was
    built with waypoint_test.h compiled in."""

    INSTALL_ID_KEY = "install id"       # WP_KEY_INSTALL_ID
    FOLDER_KEY = "folder"               # WP_KEY_FOLDER

    def __init__(self, library_path):
        # Symbols are looked up when first called (ctypes does that), so a
        # core that has only some of the API, as during M2 (no
        # wp_screen_now), runs every test that needs no more.
        self.lib = ctypes.CDLL(library_path)
        self.core = c_void_p()
        self.exit = None
        self.private = None
        self._keep = None
        self._trouble = Trouble()
        self.calls = 0

    def start(self, clock, rng, private, disk):
        self.private = private
        host, keep = make_host(clock, rng, private, disk, cache_file(private),
                               self._trouble)
        self._keep = (host, keep)       # the core keeps pointers into the host
        self._push_faults(None)
        try:
            self._status(self.lib.wp_open(ctypes.byref(host), ctypes.byref(self.core)))
        finally:
            self._pull_faults(self.core if self.core else None)
        self._after()

    def close(self):
        if self.core:
            self.lib.wp_close(self.core)
        self.core = c_void_p()

    def __del__(self):
        # The replays clone the core at every model state: a copy that is
        # dropped must give back its SQLite files, or the process runs out
        # of file descriptors ("unable to open database file").
        try:
            self.close()
        except Exception:
            pass

    def _alive(self):
        if not self.core:
            raise HarnessError("a call on a core that is gone (exit %r)" % (self.exit,))

    def _after(self):
        """After a call of the core: what its callbacks could not return.
        A process that died is gone: its core is never called again (it
        is left as it is; its callbacks do nothing any more)."""
        try:
            self._trouble.check()
        except Died:
            self.core = c_void_p()
            self.exit = "died"
            raise

    def _status(self, status):
        if status == NO_MEMORY:
            raise MemoryError("the core ran out of memory")
        if status == INVALID_ARGUMENT:
            # The reference raises ValueError for an argument no control
            # can give (reference/views.py, _checked).
            raise ValueError("the core refused an argument as invalid")
        if status != OK:
            self.exit = EXITS[status]

    def _call(self, name, *args):
        self.calls += 1                 # what the core shows may change
        if self.exit is not None:
            return                      # the app has ended: it does nothing
        self._push_faults(self.core)
        try:
            self._status(getattr(self.lib, name)(self.core, *args))
        finally:
            self._pull_faults(self.core)
        self._after()

    def _push_faults(self, core):
        """The fakes' pending cache faults, to the core (to the next
        wp_open when `core` is None).  (0, 0) clears faults the fakes no
        longer have (the simulator's "heal")."""
        self.lib.wp_test_fail_cache(core, c_size_t(self.private.fail_cache_after),
                                    c_size_t(self.private.fail_cache))

    def _pull_faults(self, core):
        """What the core has left of them, back to the fakes, also when
        the call died (the reference's fakes count every transaction made
        before the death).  With a null core: what a wp_open that made no
        core left of the faults passed for it."""
        good, failing = c_size_t(), c_size_t()
        self.lib.wp_test_cache_faults_left(core, ctypes.byref(good), ctypes.byref(failing))
        self.private.fail_cache_after, self.private.fail_cache = good.value, failing.value

    def press(self, name, *args):
        function, convert = PRESSES[name]
        if convert is None:
            self._call(function)
        elif convert == "task":
            self._call(function, WpId(args[0].encode("ascii")))
        else:
            self._call(function, *convert(*args))

    def field_changed(self, field, content, before=None):
        self._call("wp_field_changed", field_to_c(field), to_c_text(content),
                   None if before is None else to_c_text(before))

    def field_enter(self, field):
        self._call("wp_field_enter", field_to_c(field))

    def read_pass(self):
        self._call("wp_folder_changed")

    def thirty_seconds_passed(self):
        self._call("wp_thirty_seconds_passed")

    def time_passed(self):
        self._call("wp_time_passed")

    def apply_line(self, line):
        """wp_test_apply_line (waypoint_test.h): True when the line is
        valid (1.3) and was applied.  For the golden lines."""
        self._alive()
        valid = ctypes.c_bool()
        data = (ctypes.c_uint8 * max(1, len(line))).from_buffer_copy(line or b"\0")
        self._status(self.lib.wp_test_apply_line(self.core, data, c_size_t(len(line)),
                                                 ctypes.byref(valid)))
        self._after()
        return valid.value

    def screen(self):
        if self.exit is not None:
            return {"exit": self.exit}
        self.lib.wp_screen_now.restype = POINTER(WpScreen)
        shown = self.lib.wp_screen_now(self.core)
        self._after()
        if not shown:
            raise MemoryError("the core ran out of memory")
        return screen_from_c(shown.contents)


    # ---- the store calls of waypoint_test.h (layers 2 and 4) -------------

    def _test(self, name, *args):
        """A test entry point: no fault forwarding, no "the app has ended"
        rule (the harness asks; the user does not act)."""
        self._alive()
        self._status(getattr(self.lib, name)(self.core, *args))
        self._after()

    def entry(self, item, field):
        """wp_test_entry: (l, c, d, value bytes) of the cache entry, or None."""
        found, l, c = c_bool(), c_int64(), c_int64()
        d = ctypes.create_string_buffer(17)
        value, length = POINTER(c_uint8)(), c_size_t()
        self._test("wp_test_entry", item.encode("utf-8"), field.encode("utf-8"),
                   ctypes.byref(found), ctypes.byref(l), ctypes.byref(c), d,
                   ctypes.byref(value), ctypes.byref(length))
        if not found.value:
            return None
        return l.value, c.value, d.value.decode("ascii"), ctypes.string_at(value, length.value)

    def next_stamp(self):
        """wp_test_next_stamp: (l, c) a new edit would get now, or None
        when step 3 stops."""
        refused, l, c = c_bool(), c_int64(), c_int64()
        self._test("wp_test_next_stamp", ctypes.byref(refused), ctypes.byref(l),
                   ctypes.byref(c))
        return None if refused.value else (l.value, c.value)

    def each_entry(self):
        """wp_test_each_entry: {(item, field): (l, c, d, value bytes)}."""
        out = {}

        def each(_arg, item, field, l, c, d, value, length):
            out[(item.decode("utf-8"), field.decode("utf-8"))] = (
                l, c, d.decode("ascii"), ctypes.string_at(value, length))
        callback = EACH_ENTRY(each)
        self._test("wp_test_each_entry", callback, None)
        return out

    def newest_lc(self):
        l, c = c_int64(), c_int64()
        self._test("wp_test_newest_lc", ctypes.byref(l), ctypes.byref(c))
        return l.value, c.value

    def value(self, item, field):
        """wp_test_value: the effective value (1.6) as JSON text."""
        text = c_char_p()
        self._test("wp_test_value", item.encode("utf-8"), field.encode("utf-8"),
                   ctypes.byref(text))
        return from_c_text(text.value)

    def after_read_pass(self, now):
        """wp_test_after_read_pass: the last step of a read pass (6.3)."""
        self._test("wp_test_after_read_pass", c_int64(now))

    def own_run(self):
        """wp_test_own_run: None or {"task": id, "start": time} (2.4)."""
        running, task, start = c_bool(), WpId(), c_int64()
        self._test("wp_test_own_run", ctypes.byref(running), ctypes.byref(task),
                   ctypes.byref(start))
        if not running.value:
            return None
        return {"task": task.text.decode("ascii"), "start": start.value}

    def measured_minutes(self, task):
        """wp_test_measured_minutes: 6.4."""
        minutes = c_int64()
        self._test("wp_test_measured_minutes", id_to_c(task), ctypes.byref(minutes))
        return minutes.value

    def edit(self, writes):
        """wp_test_edit: one edit of raw writes [(item, field, value)] as a
        user action at the clock's now; the outcome as
        reference/storage.py App.edit names it (None when the app had
        ended).  Cache faults of the fakes are passed on, as for any
        action."""
        from harness.reference.line import _string, value_text
        array = "[" + ",".join("[%s,%s,%s]" % (_string(i), _string(f), value_text(v))
                               for i, f, v in writes) + "]"
        outcome = c_char_p()
        self._call("wp_test_edit", array.encode("utf-8"), ctypes.byref(outcome))
        return from_c_text(outcome.value)

    def store_shown(self):
        """wp_test_store_shown: (unavailable, damaged lines, clock warning,
        folder error), the texts None when not shown."""
        unavailable = c_bool()
        texts = [c_char_p() for _ in range(3)]
        self._test("wp_test_store_shown", ctypes.byref(unavailable),
                   *[ctypes.byref(t) for t in texts])
        return (unavailable.value,) + tuple(from_c_text(t.value) for t in texts)

    # ---- the M4 calls of waypoint_test.h (docs/PLAN.md H12b) --------------

    def day(self, day):
        """wp_test_day: (free minutes, the day line's text, amber) of any
        day (5.1, 5.2)."""
        free, line, amber = c_int64(), c_char_p(), c_bool()
        self._test("wp_test_day", WpDay(day.encode("ascii")), ctypes.byref(free),
                   ctypes.byref(line), ctypes.byref(amber))
        return free.value, from_c_text(line.value), amber.value

    def offers(self, day):
        """wp_test_offers: [{"task": id, "blue": bool}] of any day, in the
        order shown (5.3-5.5)."""
        out = []

        def each(_arg, task, blue):
            out.append({"task": _id(task), "blue": bool(blue)})
        callback = EACH_OFFER(each)
        self._test("wp_test_offers", WpDay(day.encode("ascii")), callback, None)
        return out

    def undo_offered(self, task, field):
        """wp_test_undo_offered: 7.2 for any task and field."""
        offered = c_bool()
        self._test("wp_test_undo_offered", id_to_c(task), c_int(UNDO_FIELDS.index(field)),
                   ctypes.byref(offered))
        return offered.value

    def user_action(self, name, *args):
        """wp_test_user_action: the rule of a user action of harness/sim/
        adapter.py Install, without its control (D-M4-7).  Returns what the
        method returns (the new id of create_task and create_step, else
        None); None too when the app had ended.  Cache faults of the fakes
        are passed on, as for any action."""
        result = c_char_p()
        self._call("wp_test_user_action", name.encode("ascii"),
                   action_args_json(name, args).encode("ascii"), ctypes.byref(result))
        if self.exit is not None or result.value is None:
            return None
        return json.loads(result.value.decode("utf-8"))

    def clone(self, clock, rng, private, disk):
        """wp_test_clone: an independent copy of this process on other fakes
        (their folder must hold copies of this one's files)."""
        other = Core.__new__(Core)
        other.lib, other.exit, other.private = self.lib, None, private
        other._trouble = Trouble()
        other.calls = 0
        other.core = c_void_p()
        host, keep = make_host(clock, rng, private, disk, cache_file(private),
                               other._trouble)
        other._keep = (host, keep)      # the core keeps pointers into the host
        self._alive()
        status = self.lib.wp_test_clone(self.core, ctypes.byref(host), ctypes.byref(other.core))
        if status != OK:
            raise HarnessError("wp_test_clone returned %d" % status)
        other._after()
        return other


EACH_OFFER = CFUNCTYPE(None, c_void_p, WpId, c_bool)


def action_args_json(name, args):
    """The arguments of a user action as the JSON array
    wp_test_user_action takes: every argument of the method of
    harness/sim/adapter.py Install, an optional one left out given as
    null (create_task); ASCII, every other character escaped (a U+0000
    in a title is kept, as \\u0000); integers as integers."""
    import inspect
    from harness.sim.adapter import Install
    if name not in USER_ACTIONS:
        raise HarnessError("not a user action: %r" % (name,))
    wanted = len(inspect.signature(getattr(Install, name)).parameters) - 1
    if len(args) > wanted:
        raise HarnessError("%s takes %d arguments, not %d" % (name, wanted, len(args)))
    args = tuple(args) + (None,) * (wanted - len(args))
    for value in args:
        if isinstance(value, bool) or not isinstance(value, (str, int, type(None))):
            raise HarnessError("not an argument of a user action: %r" % (value,))
        if isinstance(value, int) and not -2 ** 53 < value < 2 ** 53:
            raise HarnessError("an integer the core does not take: %d" % value)
    return json.dumps(list(args), ensure_ascii=True, separators=(",", ":"))


EACH_ENTRY = CFUNCTYPE(None, c_void_p, c_char_p, c_char_p, c_int64, c_int64, c_char_p,
                       POINTER(c_uint8), c_size_t)


def read_cache_file(library_path, cache_path):
    """wp_test_read_cache_file: None when there is no cache file, else
    (generation, {log name: (pos, head)})."""
    lib = ctypes.CDLL(library_path)
    exists, generation = c_bool(), c_uint64()
    logs = {}

    def each(_arg, name, pos, head):
        logs[name.decode("utf-8")] = (pos, head)
    callback = CFUNCTYPE(None, c_void_p, c_char_p, c_uint64, ctypes.c_uint32)(each)
    status = lib.wp_test_read_cache_file(cache_path.encode("utf-8"), ctypes.byref(exists),
                                         ctypes.byref(generation), callback, None)
    if status != OK:
        raise HarnessError("wp_test_read_cache_file returned %d" % status)
    return (generation.value, logs) if exists.value else None


class CoreStore:
    """One model device of harness/replay/store.py on the core: the four
    calls StoreAdapter wants, through waypoint_test.h.  Its install id is
    the model device's (forced as the first random draw); a clone is a
    core copied with wp_test_clone onto copies of the fakes."""

    def __init__(self, library_path, device, _from=None):
        from harness.fakes.interfaces import FakeClock, FakeDisk, FakePrivateStorage, FakeRandom
        self.library_path = library_path
        if _from is not None:
            self.clock, self.rng, self.private, self.disk, self.core = _from
            return
        self.clock, self.rng = FakeClock(now_ms=0), FakeRandom(device)
        self.rng.force(bytes.fromhex("%016x" % device))
        self.private, self.disk = FakePrivateStorage(), FakeDisk()
        self.core = Core(library_path)
        self.core.start(self.clock, self.rng, self.private, self.disk)
        if self.core.exit is not None:
            raise HarnessError("the core did not start: " + self.core.exit)

    def clone(self):
        from harness.fakes.interfaces import FakeDisk, FakeFolder
        clock, rng, private = self.clock.clone(), self.rng.clone(), self.private.clone()
        disk = FakeDisk()
        for path, folder in self.disk.folders.items():
            copy = FakeFolder()
            for name, data in folder.files.items():
                copy.deliver(name, bytes(data))
            disk.folders[path] = copy
        core = self.core.clone(clock, rng, private, disk)
        return CoreStore(self.library_path, None, (clock, rng, private, disk, core))

    def apply_line(self, line):
        self.core.apply_line(line)

    def entry(self, item, field):
        """(l, c, d, value) with the value as the reference reads it."""
        from harness.reference.line import _Json
        got = self.core.entry(item, field)
        if got is None:
            return None
        l, c, d, raw = got
        return l, c, d, _Json(raw).text()

    def next_stamp(self, now, install_id):
        self.clock.now_ms = now
        got = self.core.next_stamp()
        return None if got is None else got + (install_id,)


# The rules of the user actions (harness/sim/adapter.py Install), each
# carried out through wp_test_user_action with its arguments as given.
USER_ACTIONS = ("create_task", "set_title", "set_icon", "set_priority", "set_length",
                "tick", "untick", "delete", "put_on_todo", "put_on_day", "set_start",
                "change_budget", "create_step", "rename_step", "tick_step", "untick_step",
                "delete_step", "move_step", "move", "start_timer", "stop_timer",
                "still_working", "stop_now", "save_minutes", "undo")


def _user_action(name):
    def call(self, *args):
        return self.core.user_action(name, *args)
    call.__name__ = name
    return call


class CoreReplayInstall:
    """The core as harness/replay/move.py and undo.py want an install
    (the methods of harness.reference.install.Install they call), through
    waypoint_test.h (docs/PLAN.md H12b): one process on fakes of its own,
    with its install id forced as the first random draw.  `clock` is the
    FakeClock the replay moves; a date change is noticed by the core at
    its next call (D-M4-6), as the reference notices it.  `new_core`
    makes the process (Core on the library, or a stand-in for the
    harness's own tests)."""

    def __init__(self, new_core, install_id, clock, rng, _from=None):
        from harness.fakes.interfaces import FakeDisk, FakePrivateStorage
        self.new_core = new_core
        if _from is not None:
            self.clock, self.rng, self.private, self.disk, self.core = _from
            return
        self.clock, self.rng = clock, rng
        self.rng.force(bytes.fromhex(install_id))
        self.private, self.disk = FakePrivateStorage(), FakeDisk()
        self.core = new_core()
        self.core.start(self.clock, self.rng, self.private, self.disk)
        if self.core.exit is not None:
            raise HarnessError("the core did not start: " + self.core.exit)

    def clone(self):
        from harness.fakes.interfaces import FakeDisk, FakeFolder
        clock, rng, private = self.clock.clone(), self.rng.clone(), self.private.clone()
        disk = FakeDisk()
        for path, folder in self.disk.folders.items():
            copy = FakeFolder()
            for name, data in folder.files.items():
                copy.deliver(name, bytes(data))
            disk.folders[path] = copy
        core = self.core.clone(clock, rng, private, disk)
        return CoreReplayInstall(self.new_core, None, None, None, (clock, rng, private, disk, core))

    # ---- what the replays ask ----------------------------------------------

    def value(self, item, field):
        """The effective value (1.6), as the reference gives it."""
        return json.loads(self.core.value(item, field))

    def free(self, day):
        return self.core.day(day)[0]

    def day_line(self, day):
        return self.core.day(day)[1:]

    def offers(self, day):
        return self.core.offers(day)

    def undo_offered(self, task, field):
        return self.core.undo_offered(task, field)

    def entry(self, item, field):
        """(l, c, d) of the winning write, or None (reference Install.entry)."""
        got = self.core.entry(item, field)
        return None if got is None else got[:3]

    def newest_lc(self):
        return self.core.newest_lc()

    def apply_line(self, line):
        return self.core.apply_line(line)

    # ---- what harness/replay/timer_driver.py asks besides (H12c) -----------

    @property
    def log(self):
        """The bytes of this install's own log (the one log of its folder:
        other installs' lines come by apply_line)."""
        own_log = getattr(self.core, "own_log", None)
        if own_log is not None:         # a stand-in with no folder (harness/tests)
            return own_log()
        logs = [bytes(data) for folder in self.disk.folders.values()
                for name, data in folder.files.items() if name.endswith(".log")]
        if len(logs) > 1:
            raise HarnessError("more than one log in the folder of a replay install")
        return logs[0] if logs else b""

    def after_read_pass(self, now):
        return self.core.after_read_pass(now)

    def own_run(self):
        return self.core.own_run()

    def measured_minutes(self, task):
        return self.core.measured_minutes(task)

    def question_shown(self):
        """6.5: the question is on the screen."""
        return self.core.screen()["question"] is not None


for _name in USER_ACTIONS:
    setattr(CoreReplayInstall, _name, _user_action(_name))


def core_install(library_path, new_core=None):
    """`new_install(install_id, clock, rng)` for harness/replay/move.py
    MoveAdapter and undo.py UndoAdapter, on the core."""
    new_core = new_core or (lambda: Core(library_path))
    return lambda install_id, clock, rng: CoreReplayInstall(new_core, install_id, clock, rng)


def core_store(library_path):
    """`new_install` for harness/replay/store.py StoreAdapter."""
    return lambda device: CoreStore(library_path, device)


_CACHES = None          # the directory of the caches of this test run


def cache_file(private):
    """The cache file of one app-private storage: a new one for every
    FakePrivateStorage object, kept on the object itself (an id() can be
    used again by a later object, and that object would find a cache that
    is not its own).  The deletion of the cache, a fault of the fake,
    removes the file too.  The file goes with the storage object (a replay
    or the timer driver makes one for every state it visits: kept until the
    run ends they filled the disk), the rest when the test run ends."""
    global _CACHES
    path = getattr(private, "core_cache_file", None)
    if path is not None:
        return path
    if _CACHES is None:
        _CACHES = tempfile.TemporaryDirectory(prefix="waypoint-caches-")
    path = os.path.join(tempfile.mkdtemp(dir=_CACHES.name), "cache.sqlite")
    private.core_cache_file = path
    real_delete = private.delete_cache

    def delete_cache():                 # once per storage, however many starts
        real_delete()
        if os.path.exists(path):
            os.remove(path)
    private.delete_cache = delete_cache
    weakref.finalize(private, shutil.rmtree, os.path.dirname(path), True)
    return path


def core(library_path):
    """A factory of processes of the core, as `World` wants it."""
    return lambda: Core(library_path)
