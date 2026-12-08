"""The adapter for the C core (core/include/waypoint.h), for the random
comparison.

NOT RUN YET: the core does not exist.  What can be checked without it is
checked in harness/tests/test_compare_core.py: the ctypes mirror of every
struct against the header as gcc lays it out, the four interfaces on the
fakes, and that every `screen()` of the reference survives the way into
a `wp_screen` and back (so the header has a place for all of it).  The
calls into the library (`Core`) are written from the header alone.

Open points for whoever builds the core:
  - Cache faults.  The fakes' `fail_cache` is passed on with
    `wp_test_fail_cache` before every call; a cache deleted behind the
    app is the file at `cache_path` removed.  Whether the counts mean the
    same transactions as on the reference must be seen when both run.
  - The keys of app-private storage are taken to be WP_KEY_INSTALL_ID
    and WP_KEY_FOLDER of the header.
  - Unicode: the reference uses Python's tables (reference/usually.py);
    the core must bundle a utf8proc of the same Unicode version.
"""

import ctypes
import os
import tempfile
from ctypes import (
    CFUNCTYPE, POINTER, Structure, c_bool, c_char, c_char_p, c_int, c_int64,
    c_size_t, c_uint8, c_uint64, c_void_p)

from harness.compare.adapter import Implementation
from harness.fakes.interfaces import FolderError

PARTS = 4
VIEWS = ("day", "todo", "settings")
COLOURS = ("plain", "amber", "grey")
TIMERS = (None, "start", "stop")
UNDO_FIELDS = ("place", "len", "deleted")
FIELD_KINDS = ("title", "length", "step_title", "budget", "create_task",
               "create_todo", "create_step", "minutes_spent")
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
                                         POINTER(c_int), POINTER(c_int)))]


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


class WpCard(Structure):
    _fields_ = [("task", WpId), ("icon", c_char_p), ("title", c_char_p),
                ("ticked", c_bool), ("priority", c_char_p),
                ("texts", WpText * 4), ("text_count", c_size_t),
                ("timer", c_int), ("timer_display", c_char_p),
                ("length_undo", WpUndoOffer)]


class WpGroup(Structure):
    _fields_ = [("heading", c_char_p), ("cards", POINTER(WpCard)),
                ("card_count", c_size_t)]


class WpPart(Structure):
    _fields_ = [("heading", c_char_p), ("cards", POINTER(WpCard)),
                ("card_count", c_size_t), ("create", WpInput)]


class WpStep(Structure):
    _fields_ = [("step", WpId), ("title", WpInput), ("ticked", c_bool)]


class WpOffer(Structure):
    _fields_ = [("task", WpId), ("title", c_char_p), ("length", c_char_p),
                ("lines", WpText * 2), ("line_count", c_size_t), ("primary", c_bool)]


class WpScreen(Structure):
    _fields_ = [
        ("view", c_int), ("banner", c_char_p), ("can_edit", c_bool),
        ("day", WpDay), ("weekday", c_char_p), ("date", c_char_p),
        ("day_line", WpText), ("parts", WpPart * PARTS),
        ("groups", POINTER(WpGroup)), ("group_count", c_size_t),
        ("create_todo", WpInput),
        ("move_undo", WpUndoOffer),
        ("budgets", WpInput * 7), ("folder", c_char_p),
        ("damaged_lines", c_char_p), ("clock_warning", c_char_p),
        ("folder_error", c_char_p),
        ("delete_undo", WpUndoOffer),
        ("task", POINTER(WpCard)), ("task_title", WpInput),
        ("task_length", WpInput), ("create_step", WpInput),
        ("task_has_start_control", c_bool), ("task_start", c_int),
        ("steps", POINTER(WpStep)), ("step_count", c_size_t),
        ("panel_open", c_bool), ("offers", POINTER(WpOffer)),
        ("offer_count", c_size_t),
        ("note_use", c_char_p), ("note_keep", c_char_p), ("note_task", WpId),
        ("note_minutes", c_int),
        ("question", c_char_p), ("minutes_spent", WpInput),
        ("next_change", c_int64)]


STRUCTS = {"wp_clock": WpClock, "wp_random": WpRandom, "wp_folder": WpFolder,
           "wp_private": WpPrivate, "wp_host": WpHost, "wp_id": WpId,
           "wp_day": WpDay, "wp_field": WpField, "wp_text": WpText,
           "wp_input": WpInput, "wp_stamp": WpStamp, "wp_undo_offer": WpUndoOffer, "wp_card": WpCard,
           "wp_group": WpGroup, "wp_part": WpPart, "wp_step": WpStep,
           "wp_offer": WpOffer, "wp_screen": WpScreen}


# ---- text ---------------------------------------------------------------------

def to_c_text(text):
    """Text for the core: UTF-8 with U+0000 as C0 80 and an unpaired
    surrogate in its three-byte form, as the header allows for the
    content of a field."""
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

def make_host(clock, rng, private, disk, cache_path):
    """A `wp_host` whose calls go to the fakes.  Returns (host, keep):
    `keep` must stay alive as long as the host is used."""
    def folder_call(body):
        def call(*args):
            try:
                return bool(body(*args))
            except FolderError:
                return False
        return call

    def now_ms(_ctx):
        return max(-2 ** 63, min(clock.now(), 2 ** 63 - 1))

    def local_date(_ctx, year, month, day):
        year[0], month[0], day[0] = [
            max(-2 ** 31, min(v, 2 ** 31 - 1)) for v in civil(clock.local_day())]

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
        target.append(path(name), bytes(data[:length]))
        return True

    def flush(_ctx, folder, name):
        disk.folder(path(folder)).flush(path(name))
        return True

    def get(_ctx, key, out, cap, length):
        value = private.get(path(key)) or b""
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

    host.clock.now_ms = wrap(WpClock, "now_ms", now_ms)
    host.clock.local_date = wrap(WpClock, "local_date", local_date)
    host.random.bytes = wrap(WpRandom, "bytes", random_bytes)
    for name, function in (("list", list_), ("create", create), ("can_write", can_write),
                           ("size", size), ("read", read), ("append", append),
                           ("flush", flush)):
        setattr(host.folder, name, wrap(WpFolder, name, folder_call(function)))
    host.private_storage.get = wrap(WpPrivate, "get", get)
    host.private_storage.put = wrap(WpPrivate, "put", put)
    host.private_storage.take_lock = wrap(WpPrivate, "take_lock", take_lock)
    host.private_storage.delete_cache = wrap(WpPrivate, "delete_cache", delete_cache)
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
            else _stamp(card.length_undo.stamp)}


def _cards(pointer, count):
    return [_card(pointer[i]) for i in range(count)]


def screen_from_c(c):
    """A `wp_screen` as the plain data `screen()` of the reference gives."""
    view = VIEWS[c.view]
    out = {"view": view, "banner": from_c_text(c.banner), "can_edit": bool(c.can_edit),
           "day": None, "todo": None, "settings": None,
           "deleted": _undo(c.delete_undo), "task": None, "panel": None,
           "note": None, "question": None,
           "next_change": None if c.next_change == NOTHING_DUE else c.next_change}
    if view == "day":
        out["day"] = {"day": c.day.text.decode("ascii"),
                      "weekday": from_c_text(c.weekday), "date": from_c_text(c.date),
                      "line": _text(c.day_line), "moved": _undo(c.move_undo),
                      "parts": [{"heading": from_c_text(part.heading),
                                 "cards": _cards(part.cards, part.card_count),
                                 "create": _input(part.create)} for part in c.parts]}
    elif view == "todo":
        out["todo"] = {"moved": _undo(c.move_undo),
                       "groups": [{"heading": from_c_text(c.groups[i].heading),
                                   "cards": _cards(c.groups[i].cards,
                                                   c.groups[i].card_count)}
                                  for i in range(c.group_count)],
                       "create": _input(c.create_todo)}
    else:
        out["settings"] = {"budgets": [_input(b) for b in c.budgets],
                           "folder": from_c_text(c.folder),
                           "folder_error": from_c_text(c.folder_error),
                           "damaged": from_c_text(c.damaged_lines),
                           "clock_warning": from_c_text(c.clock_warning)}
    if c.task:
        out["task"] = {"card": _card(c.task[0]), "title": _input(c.task_title),
                       "length": _input(c.task_length),
                       "start": None if c.task_start < 0 else c.task_start,
                       "has_start_control": bool(c.task_has_start_control),
                       "steps": [{"step": _id(c.steps[i].step),
                                  "title": _input(c.steps[i].title),
                                  "ticked": bool(c.steps[i].ticked)}
                                 for i in range(c.step_count)],
                       "create_step": _input(c.create_step)}
    if c.panel_open:
        out["panel"] = [{"task": _id(o.task), "title": from_c_text(o.title),
                         "length": from_c_text(o.length),
                         "lines": [_text(o.lines[k]) for k in range(o.line_count)],
                         "primary": bool(o.primary)}
                        for o in (c.offers[i] for i in range(c.offer_count))]
    if c.note_use is not None:
        out["note"] = {"task": _id(c.note_task), "use": from_c_text(c.note_use),
                       "keep": from_c_text(c.note_keep), "minutes": c.note_minutes}
    if c.question is not None:
        out["question"] = {"text": from_c_text(c.question),
                           "minutes_spent": _input(c.minutes_spent)}
    return out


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
        c.day = WpDay(day["day"].encode("ascii"))
        c.weekday, c.date, c.day_line = text(day["weekday"]), text(day["date"]), c_text(day["line"])
        c.move_undo = c_undo(day["moved"], 0)
        for i, part in enumerate(day["parts"]):
            cards = array(WpCard, [c_card(card) for card in part["cards"]])
            c.parts[i] = WpPart(text(part["heading"]), cards, len(part["cards"]),
                                c_input(part["create"]))
    if todo:
        c.move_undo = c_undo(todo["moved"], 0)
        groups = []
        for group in todo["groups"]:
            cards = array(WpCard, [c_card(card) for card in group["cards"]])
            groups.append(WpGroup(text(group["heading"]), cards, len(group["cards"])))
        c.groups, c.group_count = array(WpGroup, groups), len(groups)
        c.create_todo = c_input(todo["create"])
    if settings:
        for i, each in enumerate(settings["budgets"]):
            c.budgets[i] = c_input(each)
        c.folder, c.folder_error = text(settings["folder"]), text(settings["folder_error"])
        c.damaged_lines, c.clock_warning = text(settings["damaged"]), text(settings["clock_warning"])
    task = screen["task"]
    c.task_start = -1
    if task:
        c.task = array(WpCard, [c_card(task["card"])])
        c.task_title, c.task_length = c_input(task["title"]), c_input(task["length"])
        c.create_step = c_input(task["create_step"])
        c.task_has_start_control = task["has_start_control"]
        c.task_start = -1 if task["start"] is None else task["start"]
        c.steps = array(WpStep, [WpStep(c_id(s["step"]), c_input(s["title"]), s["ticked"])
                                 for s in task["steps"]])
        c.step_count = len(task["steps"])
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
    if screen["note"]:
        c.note_use, c.note_keep = text(screen["note"]["use"]), text(screen["note"]["keep"])
        c.note_task = c_id(screen["note"]["task"])
        c.note_minutes = screen["note"]["minutes"]
    if screen["question"]:
        c.question = text(screen["question"]["text"])
        c.minutes_spent = c_input(screen["question"]["minutes_spent"])
    c.next_change = NOTHING_DUE if screen["next_change"] is None else screen["next_change"]
    return c, keep


def field_to_c(field):
    """A field of reference/fields.py as a `wp_field`."""
    kind, which = field
    if kind == "create_task" and which == "todo":
        return WpField(FIELD_KINDS.index("create_todo"), WpId(), 0)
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
    "open_panel": ("wp_open_panel", None),
    "close_panel": ("wp_close_panel", None),
    "open_note": ("wp_open_note", lambda task, where=False: (
        WpId(task.encode("ascii")), c_bool(where))),
    "close_note": ("wp_close_note", lambda task: (id_to_c(task),)),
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
    "set_start": ("wp_set_start", lambda task, start: (
        WpId(task.encode("ascii")), c_int(start))),
    "clear_start": ("wp_clear_start", "task"),
    "tick_step": ("wp_tick_step", "task"),
    "untick_step": ("wp_untick_step", "task"),
    "delete_step": ("wp_delete_step", "task"),
    "move_step": ("wp_move_step", lambda step, before: (
        WpId(step.encode("ascii")),
        None if before is None else ctypes.pointer(WpId(before.encode("ascii"))))),
    "change_folder": ("wp_change_folder", lambda path: (path.encode("utf-8"),)),
    "move_to_next_day": ("wp_move_to_next_day", "task"),
    "start_timer": ("wp_start_timer", "task"),
    "stop_timer": ("wp_stop_timer", lambda task: (id_to_c(task),)),
    "still_working": ("wp_still_working", None),
    "stop_now": ("wp_stop_now", None),
    "save_minutes_spent": ("wp_save_minutes_spent", None),
    "undo": ("wp_undo", lambda task, field, stamp: (
        WpId(task.encode("ascii")), c_int(UNDO_FIELDS.index(field)), stamp_to_c(stamp))),
    # N is 5 or more (8.3); 0 is the N of no note.
    "use_usual": ("wp_use_usual", lambda task, n: (id_to_c(task), c_int(n or 0))),
    "keep_length": ("wp_keep_length", lambda task: (id_to_c(task),)),
}


class Core(Implementation):
    """One process of the C core, loaded from a shared library that was
    built with waypoint_test.h compiled in."""

    INSTALL_ID_KEY = "install id"       # WP_KEY_INSTALL_ID
    FOLDER_KEY = "folder"               # WP_KEY_FOLDER

    _cache_paths = {}                   # id(private storage) -> its cache file

    def __init__(self, library_path):
        self.lib = ctypes.CDLL(library_path)
        self.lib.wp_screen_now.restype = POINTER(WpScreen)
        self.core = c_void_p()
        self.exit = None
        self.private = None
        self._keep = None

    def start(self, clock, rng, private, disk):
        self.private = private
        if id(private) not in self._cache_paths:
            folder = tempfile.mkdtemp(prefix="waypoint-cache-")
            self._cache_paths[id(private)] = os.path.join(folder, "cache.sqlite")
        cache_path = self._cache_paths[id(private)]
        real_delete = private.delete_cache

        def delete_cache():             # the cache is deleted behind the app
            real_delete()
            if os.path.exists(cache_path):
                os.remove(cache_path)
        private.delete_cache = delete_cache
        host, self._keep = make_host(clock, rng, private, disk, cache_path)
        self._status(self.lib.wp_open(ctypes.byref(host), ctypes.byref(self.core)))

    def close(self):
        if self.core:
            self.lib.wp_close(self.core)
        self.core = c_void_p()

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
        if self.exit is not None:
            return                      # the app has ended: it does nothing
        if self.private.fail_cache:
            self.lib.wp_test_fail_cache(self.core, c_size_t(self.private.fail_cache_after),
                                        c_size_t(self.private.fail_cache))
            self.private.fail_cache = self.private.fail_cache_after = 0
        self._status(getattr(self.lib, name)(self.core, *args))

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

    def screen(self):
        if self.exit is not None:
            return {"exit": self.exit}
        shown = self.lib.wp_screen_now(self.core)
        if not shown:
            raise MemoryError("the core ran out of memory")
        return screen_from_c(shown.contents)


def core(library_path):
    """A factory of processes of the core, as `World` wants it."""
    return lambda: Core(library_path)
