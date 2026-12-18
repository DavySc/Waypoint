"""The steps a random sequence is made of, and how a step becomes
operations on the worlds (HARNESS.md layer 3).

A **step** is a plain tuple: its kind and a few small integers and texts.
It names nothing by id: "tick the third card", not "tick t0f3a...".  So a
sequence stays meaningful when steps are taken out of it, which is what
lets a failing sequence be shrunk, and it can be written down and pasted
as a regression test.

`Resolver.operations(step)` turns a step into the operations of world.py,
looking at what the reference world shows at that moment.  One step can
be several operations (type a title, press Enter); the comparison is made
after each.  `VOCABULARY` lists every kind with its weight and the ranges
of its arguments, for the generators of generate.py.
"""

import calendar
import datetime
import re

from harness.reference import items
from harness.reference.screen import HOW_LONG
from harness.reference.line import LIMIT, Invalid, Number, crc32, parse_line, write_line

REMOTE = "00000000000000ee"             # an install that is only lines
PINNER = "00000000000000ff"             # its line stops every edit (1.12 step 3)
REMOTE_LOG = REMOTE + ".log"
PINNER_LOG = PINNER + ".log"
NAMER = "00000000000000dc"              # an install that only names itself (1.15)
NAMER_LOG = NAMER + ".log"
WHOLE = 1 << 30                         # a tear after more bytes than any append has
MINUTE = 60_000
DAY = 86_400_000

VIEWS = ("day", "todo", "settings")
# The controls of the Month view and the add sheet (10.9, 3.12) are no step:
# a new step would change every random sequence, and with it the corpus and
# its measured hints (docs/PLAN.md, "Month view and add sheet", D-MA-5).  The
# vectors of api_ui_ma check them on the core, and the reference's tests
# (test_month.py, test_add_sheet.py) catch their plants.
OUTSIDE_THE_CORPUS = frozenset({
    "show_previous_month", "show_next_month", "show_this_month", "show_day", "open_add",
    "add_set_icon", "add_set_priority", "add_put_on_todo", "add_put_on_day", "add_set_start",
    "add_clear_start", "add_delete_step", "add_save", "add_cancel"})
PATHS = ("/shared/a", "/shared/b", "/private/logs", "/shared/read-only", "/missing")
UNDO_FIELDS = ("len", "place", "deleted")

# Titles.  Several spell one key of 8.1 (case, runs of white space, NFC
# and NFD, U+0130, a titlecase digraph); some are what 0.3 and 3.1 clean.
TITLES = (
    "Write report", "write  report", "WRITE REPORT", "Write　Report",
    "Café", "CAFÉ", "café ",
    "İstanbul", "istanbul",
    "ǅungla", "ǆungla",
    "Σίσυφος", "ΣΊΣΥΦΟΣ",
    "Straße", "STRASSE",
    "x", "X", " x\t", "Call Bob", "call\nbob",
    "", "   ", " ", "​",
    "nul\x00del\x7fc1\x85end", "lone\ud800surrogate", "😀 emoji",
    "a" * 199 + " b", "b" * 250, "c" * 198 + "  d",
)
# 2.1 counts code points: 120 of them here, 240 UTF-16 units, 480 bytes.
TITLES += ("😀" * 120, "     " + "d" * 200, "é" * 150)
# 0.3: as UTF-16 and JNI's modified UTF-8 carry a character past U+FFFF:
# a pair is that character, the wrong order is two unpaired surrogates.
TITLES += ("pair \ud83d\ude00 as UTF-16", "\ude00\ud83d backwards")
# The titles the "sample" and "usual" steps use.
KEYS = (("Write report", "write  report", "WRITE REPORT", "Write　Report"),
        ("Café", "CAFÉ", "café", "CAFÉ"),
        ("İstanbul", "istanbul", "ISTANBUL", "Istanbul"))
# In each of these groups the first spelling has another key than the
# rest: 8.1 does not use NFKC, keeps the one space, and knows U+0085,
# U+200B and U+001F for what they are.
KEYS += (("\ufb01x it", "fix it", "FIX IT", "Fix it"),
         ("ab c", "a bc", "A BC", "a  bc"),
         ("a\u0085b", "a b", "A B", "a  b"),
         ("a\u200bb", "a b", "A B", "a  b"),
         ("a\x1fb", "a b", "A B", "a  b"))
# What a user types into a number field.
NUMBERS = ("30", "45", "60", "5", "0", "1", "15", "90", "120", "240", "480",
           "1440", "1441", "9999", "99999", "", "12a3", "１２", " 20 ",
           "-5", "007", "2", "12345", "01234", "a1b2c3d4e5", "35")
ADVANCES = (1, 1_000, 30_000, MINUTE, 5 * MINUTE, 25 * MINUTE, 61 * MINUTE,
            3 * 60 * MINUTE, DAY, 7 * DAY, 999, 59_999)
ZONES = (0, -600, 60, 540, -300, 840, 330)  # minutes from UTC (0.1)
COUNTDOWNS = (1, 5, 25, 30, 60)         # lengths the "countdown" step plans
FORGOTTEN = (25, 40, 61, 121, 180, 300)     # minutes the "forgot" step waits
SAMPLE_MINUTES = (1, 4, 21, 22, 23, 48, 90, 0, 1500, 1600, 2)
STARTS = (570, 0, 719, 720, 1079, 1080, 1439, 600)
# Days for 3.6: offsets from the day shown, and three fixed days.
DAYS = (0, 1, 2, -1, 7, 3, "1970-01-01", "9999-12-31", "2028-02-29")
LENGTHS = (30, 45, 60, 0, 10, 90, 240, 480, 1440, 20, 11, 29, 14)
# What an interface gives as the device's name (1.15), cleaned or not (0.3,
# 3.1), and what another install's lines write as its `name` (2.5a).
DEVICE_NAMES = ("Office PC", " Pixel 8\t", "", "   ", "DESKTOP-7K2Q", "Office PC",
                "e" * 230, "tab\there", "lone\ud800 name", "😀 phone", "\u3000", "office pc")
REMOTE_NAMES = ("Laptop", " padded ", "", 5, None, "f" * 201)
LASTS = 4                               # steps a fault lasts (Resolver._mend)
STEP_TEXT = re.compile("[0-9]+/[0-9]+")
END_OF_TIME = (datetime.date(9999, 12, 31) - datetime.date(1970, 1, 1)).days * DAY

# kind -> (weight, argument ranges).  "d": a device; an integer n: 0..n-1;
# "t": a title text; "u": a number text.
#
# The `covers:` lines name the rules each group of steps reaches; after
# every operation the comparison holds the implementation's screen and
# files against the reference's (compare.py), so these are the rules
# layer 3 checks on an implementation.  test_compare.py shows that the
# corpus reaches every step, event, edit outcome and part of the screen.
VOCABULARY = {
    # fields (0.7) and the actions that go through them (3.2, 3.3, 3.8, 3.9, 6.5)
    # covers: 0.3, 0.4, 0.5, 0.7, 2.1, 2.2, 2.5, 2.6, 3.1, 3.2, 3.3, 3.8, 3.9
    # covers: 4.3, 6.5, 10.7
    "create": (12, ("d", 4, "t")),
    "type": (7, ("d", 8, "t", "u")),
    "enter": (4, ("d", 8)),
    "length": (7, ("d", 8, "u")),
    "title": (3, ("d", 8, "t")),
    "step": (6, ("d", 8, "t")),
    "budget": (2, ("d", 7, "u")),
    "minutes": (2, ("d", "u", 2)),
    "dirty": (4, ("d", 8, "t", "u")),
    "step_title": (3, ("d", 4, "t", 2)),
    "meanwhile": (8, ("d", 8, 5, 7, 4, "t", "u", 2)),
    "blocked": (3, ("d", 8, 2, 5, 5, "t")),
    "asked": (3, ("d", 8, 5, "u")),
    "redo": (2, ("d", 8, "u")),
    "reorder": (3, ("d", 8, 4, 4)),
    # navigation (10.2, 10.7)
    # covers: 3.11, 4.1, 4.2, 4.5, 5.2, 5.3, 8.5, 10.2, 10.7
    "view": (5, ("d", 3)),
    "next": (3, ("d",)),
    "prev": (2, ("d",)),
    "today": (2, ("d",)),
    "open_task": (6, ("d", 8)),
    "close_task": (2, ("d",)),
    "open_panel": (3, ("d",)),
    "close_panel": (1, ("d",)),
    "open_note": (4, ("d", 8, 2)),
    "close_note": (1, ("d",)),
    "fold": (3, ("d", 8)),
    # user actions (section 3, 5.6, 6, 7.3, 8.5)
    # covers: 1.1, 2.3, 2.4, 2.6, 2.7, 3.4, 3.5, 3.6, 3.7, 3.8, 3.10, 3.13, 4.4
    # covers: 5.1, 5.3, 5.4, 5.5, 5.6, 6.1, 6.2, 6.4, 6.5, 7.1, 7.2, 7.3, 7.5
    # covers: 8.1, 8.2, 8.3, 8.4, 8.5, 10.3, 10.4, 10.5, 10.6
    "tick": (4, ("d", 8)),
    "untick": (2, ("d", 8)),
    "icon": (1, ("d", 8, len(items.ICONS))),
    "prio": (3, ("d", 8, 4)),
    "delete": (2, ("d", 8)),
    "todo": (2, ("d", 8)),
    "put": (5, ("d", 8, len(DAYS), 4)),
    "drop": (5, ("d", 16, 14, 6, 8)),
    "set_start": (3, ("d", 8, len(STARTS))),
    "clear_start": (1, ("d", 8)),
    "tick_step": (3, ("d", 4)),
    "untick_step": (2, ("d", 4)),
    "delete_step": (3, ("d", 4)),
    "move_step": (3, ("d", 4, 4)),
    "card_step": (3, ("d", 8, 4)),
    "step_icon": (3, ("d", 4, len(items.ICONS) + 1)),
    "repeat": (4, ("d", 8, len(items.REPEATS) + 2, 4)),
    "folder": (2, ("d", len(PATHS) + 1)),
    "move": (4, ("d", 4)),
    "start": (6, ("d", 8)),
    "stop": (2, ("d",)),
    "still": (2, ("d",)),
    "stop_now": (1, ("d",)),
    "save": (1, ("d",)),
    "undo": (5, ("d", 3, 8)),
    "use": (2, ("d",)),
    "keep": (2, ("d",)),
    "sample": (3, ("d", len(KEYS), 4, len(SAMPLE_MINUTES))),
    "countdown": (3, ("d", len(COUNTDOWNS), 4)),
    "forgot": (4, ("d", 8, len(FORGOTTEN), 4, "u")),
    "invalid": (3, ("d", 8, 5)),
    "stray": (3, ("d", 25, 8)),
    "after": (5, ("d", 8, 4, 6, 2)),
    "noted": (5, ("d", 2, 5, 11, len(SAMPLE_MINUTES))),
    "panel": (3, ("d", 6, 8)),
    "edge": (1, ("d", 2, 2)),
    "waited": (8, ("d", 13, 8, 4, 2, "t")),
    # read passes, 30-second ticks, clocks
    # covers: 0.1, 0.2, 1.7, 1.14, 6.3, 6.5, 7.4, 9.1
    "pass": (3, ("d",)),
    "thirty": (4, ("d",)),
    "advance": (9, (len(ADVANCES),)),
    "jump": (2, ("d", 9)),
    "zone": (2, ("d", 7, 2)),
    # the other installs
    # covers: 1.3, 1.4, 1.5, 1.6, 1.7, 1.9, 1.11, 1.14, 5.6, 6.3
    "sync": (6, ("d", 4, 2)),
    "remote": (10, ("d", 16, 8, 8, "t")),
    "usual": (4, ("d", len(KEYS), len(LENGTHS), 4)),
    "crowd": (4, ("d", 4, len(LENGTHS), 4)),
    "rival": (4, ("d", 8, 8, 4)),
    "conflict": (2, ("d", 8)),
    "damage": (2, ("d", 6)),
    "odd": (7, ("d", 44, 8)),
    "litter": (2, ("d", 5)),
    "copy": (3, ("d", len(PATHS), 7)),
    # stopped edits (1.12 steps 2, 3, 5, 6) and other faults
    # covers: 1.2, 1.5, 1.8, 1.9, 1.10, 1.12, 1.13, 7.4, 10.1
    "behind": (2, ("d", 8)),
    "limit": (1, ("d", 2)),
    "heal": (1, ("d",)),
    "fail_append": (2, ("d", 3)),
    "fail_cache": (2, ("d", 3)),
    "delete_cache": (1, ("d", 2)),
    "folder_off": (1, ("d", 4)),
    "cold": (3, ("d", 4, 2, 6)),
    "folder_on": (2, ("d",)),
    "restart": (3, ("d",)),
    "reinstall": (1, ("d", 2)),
    "second": (1, ("d",)),
    # lines another writer formats in its own way
    # covers: 0.6, 1.3, 1.4
    "order": (1, ("d", 8, 2)),
    "golden": (3, ("d", 12, 64)),
    # the power goes off
    # covers: 1.8, 1.12
    "power": (2, ("d", 3)),
    # input whose characters are all dropped; samples done at one time; a
    # step with no title between two others
    # covers: 0.7, 2.6, 3.8, 8.2, 8.3
    "dropped": (1, ("d", 8, "t")),
    "tie": (1, ("d", len(KEYS))),
    "untitled": (1, ("d", 8, 4)),
    # the glance and the next task, in any view (docs/PLAN.md D-E)
    # covers: 0.1, 10.8, 10.10
    "glance_tick": (4, ("d", 8, 4)),
    "start_next": (3, ("d",)),
    # time entered after the fact and its Undo (docs/PLAN.md D-L)
    # covers: 0.1, 0.7, 6.6, 7.1, 7.3, 7.5, 8.2, 8.3
    "typed": (3, ("d", 8, "u", 4)),
    "typed_undo": (2, ("d", 8)),
    # device names and the devices in Settings (docs/PLAN.md D-D)
    # covers: 0.3, 1.1, 1.10, 1.12, 1.15, 2.5a, 3.1, 10.2
    "device_name": (3, ("d", 12, 6)),
}


def pick(things, n):
    return things[n % len(things)] if things else None


def shown_days(screen):
    """The days of the Day view (10.2), in order; none in another view."""
    return [screen["day"]] + (screen.get("next_days") or []) if screen.get("day") else []


def moved_lines(screen):
    """The `place` undo lines shown (7.5): of each day, then of the To-do
    list."""
    lines = [day["moved"] for day in shown_days(screen)]
    lines.append((screen.get("todo") or {}).get("moved"))
    return [line for line in lines if line]


def glance_cards(screen):
    """10.8: the cards of the glance, today's and then the next day's, and
    the running card; none on a screen of an app that has ended."""
    glance = screen.get("glance")
    if not glance:
        return []
    cards = [g["card"] for day in glance["days"] for g in day["cards"]]
    return cards + ([glance["running"]] if glance["running"] is not None else [])


def view_cards(screen):
    """The cards of the view, in the order shown: of the days shown in the
    Day view, of the To-do list in the To-do view.  The To-do list beside
    the days (10.2) is left out: its cards are the To-do view's, and the
    steps pick from the days there as they did before (a pick that changes
    would change every sequence of the corpus)."""
    if screen.get("day"):
        return [c for day in shown_days(screen) for part in day["parts"] for c in part["cards"]]
    if screen.get("todo"):
        return [c for group in screen["todo"]["groups"] for c in group["cards"]]
    return []


def all_cards(screen):
    """The cards of the view and the card of the open task view."""
    cards = view_cards(screen)
    if screen.get("task"):
        cards = cards + [screen["task"]["card"]]
    return cards


def shown_fields(screen):
    """Every field on the screen, as (kind, which) of reference/fields.py."""
    out = []
    if screen.get("question"):
        out.append(("minutes_spent", None))
    if screen.get("task"):
        out += [("title", None), ("length", None), ("create_step", None)]
        out += [("step_title", step["step"]) for step in screen["task"]["steps"]]
        if screen["task"].get("typed"):
            out.append(("typed_minutes", None))                 # 6.6
    if screen.get("settings"):
        out += [("budget", i) for i in range(7)]
    out += [("create_task", p) for p in range(4 * len(shown_days(screen)))]
    if screen.get("todo"):
        out += [("create_task", "todo%d" % q) for q in range(4)]
    return out


def is_number(field):
    return field[0] in ("length", "budget", "minutes_spent", "typed_minutes")


class Resolver:
    """Turns steps into operations.  It looks at the reference world only
    through what the comparison sees of it (the screens) and through the
    fakes."""

    def __init__(self, world, screens):
        self.world = world
        self.screens = screens          # device -> its screen, kept current
                                        # by whoever applies the operations
        self.tasks = []                 # every task id seen, oldest first
        self.steps = []
        self.typed = {}                 # device -> the field last typed in
        self.timed = {}                 # device -> the task last started here
        self.mending = {}               # (device, fault) -> steps until it ends
        self.ended = {}                 # device -> steps its app has been ended
        self.made = 0                   # ids and stamps of remote lines

    # ---- what the resolver knows -------------------------------------------

    def note(self, screen):
        """Remember the ids on a screen."""
        for card in all_cards(screen):
            if card["task"] not in self.tasks:
                self.tasks.append(card["task"])
        shown = (screen.get("task") or {"steps": []})["steps"] \
            + [s for card in view_cards(screen) for s in card.get("steps") or []]
        for step in shown:
            if step["step"] not in self.steps:
                self.steps.append(step["step"])

    def now(self, d):
        t = self.world.devices[d].clock.now()
        return t if 0 <= t < LIMIT else 0

    def today(self, d):
        first, last = items.FIRST_DAY.toordinal(), items.LAST_DAY.toordinal()
        local = self.world.devices[d].clock.local_day()
        return items.to_day(datetime.date.fromordinal(min(max(first + local, first), last)))

    def day(self, d, n):
        """The n-th day of DAYS, from the day shown or else from today."""
        choice = DAYS[n % len(DAYS)]
        if isinstance(choice, str):
            return choice
        screen = self.screens[d]
        base = screen["day"]["day"] if screen.get("day") else self.today(d)
        first, last = items.FIRST_DAY.toordinal(), items.LAST_DAY.toordinal()
        there = items.to_date(base).toordinal() + choice
        return items.to_day(datetime.date.fromordinal(min(max(there, first), last)))

    def _focus(self, d, n):
        """The task a change made elsewhere is about: the one whose task
        view or note is open; else, for odd `n`, a card with a note to
        tap; else the n-th card shown; else any task ever seen."""
        screen = self.screens[d]
        if screen.get("task"):
            return screen["task"]["card"]["task"]
        if screen.get("note"):
            return screen["note"]["task"]
        cards = view_cards(screen)
        noted = [c for c in cards if any(t["tappable"] for t in c["texts"])]
        card = pick(noted if n % 2 and noted else cards, n)
        return card["task"] if card else pick(self.tasks, n)

    def _id(self, letter):
        self.made += 1
        return "%s%016x" % (letter, 0xfeed_0000_0000 + self.made)

    def _line(self, d, writes, ahead=1, by=REMOTE):
        """A line of the remote install, stamped `ahead` after the clock
        of device `d`."""
        self.made += 1
        return write_line(max(0, self.now(d) + ahead), self.made, by, writes)

    # ---- steps ---------------------------------------------------------------

    def operations(self, step):
        """The operations of a step, one at a time.  The caller applies
        each to every world and brings `screens` up to date before it
        asks for the next."""
        kind = step[0]
        if kind not in VOCABULARY:
            raise ValueError("no such step: %r" % (step,))
        yield from self._mend()
        yield from getattr(self, "_" + kind)(*step[1:])

    def _mend(self):
        """A fault lasts for a few steps, so that a sequence goes on
        after it: the line that stops every edit vanishes, the folder
        comes back, an app that has ended ("Cannot open local data") is
        started again."""
        for (d, fault), left in list(self.mending.items()):
            if left > 0:
                self.mending[d, fault] = left - 1
                continue
            del self.mending[d, fault]
            yield from (self._heal(d) if fault == "limit" else self._folder_on(d))
        for d, screen in list(self.screens.items()):
            self.ended[d] = self.ended.get(d, 0) + 1 if "exit" in screen else 0
            if self.ended[d] > 2:
                yield ("restart", d)

    def _open(self, d, n):
        """Make sure a task view is open: the one that is, or the n-th
        card's.  Gives the task, or None when there is no card."""
        screen = self.screens[d]
        if screen.get("task"):
            return screen["task"]["card"]["task"]
        card = pick(view_cards(screen), n)
        if card is None:
            return None
        yield ("press", d, "open_task", card["task"])
        screen = self.screens[d]
        return screen["task"]["card"]["task"] if screen.get("task") else None

    def _to_view(self, d, view):
        if self.screens[d].get("view") not in (None, view):
            yield ("press", d, "show_view", view)

    # fields

    def _create(self, d, part, text):
        if self.screens[d].get("view") == "settings":
            yield ("press", d, "show_view", ("day", "todo")[part % 2])
        days = len(shown_days(self.screens[d]))
        # With three days shown, the day is picked by the text (10.2).
        field = ("create_task", "todo%d" % (len(text) % 4)) \
            if self.screens[d].get("view") == "todo" \
            else ("create_task", part + 4 * (len(text) % days if days > 1 else 0))
        yield ("field_changed", d, field, text)
        yield ("field_enter", d, field)

    def _type(self, d, n, text, number):
        field = pick(shown_fields(self.screens[d]), n) or ("title", None)
        self.typed[d] = field
        yield ("field_changed", d, field, number if is_number(field) else text)

    def _enter(self, d, n):
        fields = shown_fields(self.screens[d])
        field = self.typed.get(d)
        if n % 2 or field not in fields:
            field = pick(fields, n) or ("title", None)
        yield ("field_enter", d, field)

    def _length(self, d, n, number):
        if (yield from self._open(d, n)) is not None:
            yield ("field_changed", d, ("length", None), number)
            yield ("field_enter", d, ("length", None))

    def _title(self, d, n, text):
        if (yield from self._open(d, n)) is not None:
            yield ("field_changed", d, ("title", None), text)
            yield ("field_enter", d, ("title", None))

    def _step(self, d, n, text):
        if (yield from self._open(d, n)) is not None:
            yield ("field_changed", d, ("create_step", None), text)
            yield ("field_enter", d, ("create_step", None))
            if n % 2:
                yield ("field_changed", d, ("create_step", None), text + " 2")
                yield ("field_enter", d, ("create_step", None))

    def _budget(self, d, weekday, number):
        yield from self._to_view(d, "settings")
        yield ("field_changed", d, ("budget", weekday), number)
        yield ("field_enter", d, ("budget", weekday))

    def _minutes(self, d, number, enter):
        yield ("field_changed", d, ("minutes_spent", None), number)
        if enter:                       # Enter is not "Save" (0.7)
            yield ("field_enter", d, ("minutes_spent", None))
        yield ("press", d, "save_minutes_spent")

    def _dirty(self, d, n, text, number):
        """A field that edits an existing value is changed and left
        dirty: whatever comes next commits it first (0.7)."""
        if self.screens[d].get("view") != "settings":
            yield from self._open(d, n)
        fields = [f for f in shown_fields(self.screens[d])
                  if f[0] in ("title", "length", "step_title", "budget")]
        field = pick(fields, n)
        if field is not None:
            self.typed[d] = field
            yield ("field_changed", d, field, number if is_number(field) else text)

    def _step_title(self, d, n, text, enter):
        step = yield from self._a_step(d, n)
        if step is not None:
            field = ("step_title", step["step"])
            self.typed[d] = field
            yield ("field_changed", d, field, text)
            if enter:
                yield ("field_enter", d, field)

    # navigation

    def _view(self, d, n):
        screen = self.screens[d]
        if VIEWS[n] == "day" and screen.get("view") == "day":
            # Already there: the Day view's other control, the number of
            # days (10.2), from one to three to fourteen and back.  (A step
            # of its own would change every sequence of the corpus.)
            shown = len(screen.get("next_days") or []) + 1
            yield ("press", d, "set_day_count", {1: 3, 3: 14}.get(shown, 1))
        else:
            yield ("press", d, "show_view", VIEWS[n])

    def _suggest(self, d, shown):
        """The first suggestion not added is added; with all added, the
        first is taken back.  With none shown, in turn: the others are
        asked for, or a suggestion that is not shown is added or taken
        back, which 0.1 says does nothing."""
        for name, added in (("add_suggestion", False), ("take_back_suggestion", True)):
            for s in shown:
                if s["added"] == added:
                    return ("press", d, name, s["title"], s["reason"])
        turn = sum(len(g["cards"]) for g in self.screens[d]["todo"]["groups"]) % 3
        if turn == 0:
            return ("press", d, "show_other_suggestions")
        name = ("add_suggestion", "take_back_suggestion")[turn - 1]
        return ("press", d, name, "Write report", "Usual on Mondays")

    def _next(self, d):
        yield ("press", d, "show_next_day")

    def _prev(self, d):
        yield ("press", d, "show_previous_day")

    def _today(self, d):
        yield ("press", d, "show_today")

    def _open_task(self, d, n):
        card = pick(view_cards(self.screens[d]), n)
        if card is not None:
            yield ("press", d, "open_task", card["task"])

    def _close_task(self, d):
        yield self.close_press(d, "close_task")

    def panel_day(self, d):
        """The day whose day total a tap on "the day total" hits: the
        first day shown that has a tappable one, else the first day shown
        (a day of no screen when the Day view is not shown)."""
        days = shown_days(self.screens[d])
        tappable = [day["day"] for day in days if day["line"]["tappable"]]
        return (tappable or [day["day"] for day in days] or ["2026-12-07"])[0]

    def _open_panel(self, d):
        yield ("press", d, "open_panel", self.panel_day(d))

    def _close_panel(self, d):
        yield ("press", d, "close_panel")

    def _open_note(self, d, n, where):
        screen = self.screens[d]
        if where and screen.get("task"):
            yield ("press", d, "open_note", screen["task"]["card"]["task"], True)
            return
        cards = view_cards(screen)
        noted = [c for c in cards if any(t["tappable"] for t in c["texts"])]
        card = pick(noted or cards, n)
        if card is not None:
            yield ("press", d, "open_note", card["task"], False)

    def _close_note(self, d):
        screen = self.screens[d]
        if not screen.get("note") and not screen.get("task") and screen.get("todo"):
            # No note to close: a control of the suggested tasks (3.11,
            # 4.5) instead, as they have no step of their own (a new kind
            # would change every sequence of the corpus).
            yield self._suggest(d, screen["todo"]["suggested"])
        else:
            yield self.close_press(d, "close_note")

    def close_press(self, d, name):
        """The close control of the task view or the note the screen
        shows, which names its task (0.1); of none when none is shown."""
        screen = self.screens[d]
        if name == "close_task":
            return ("press", d, name, screen["task"]["card"]["task"]
                    if screen.get("task") else None)
        return ("press", d, name, screen["note"]["task"] if screen.get("note") else None)

    # user actions

    def _card(self, d, n, wanted=lambda card: True):
        cards = all_cards(self.screens[d])
        return pick([c for c in cards if wanted(c)] or cards, n)

    def _tick(self, d, n):
        card = self._card(d, n, lambda c: not c["ticked"])
        if card is not None:
            yield ("press", d, "tick", card["task"])

    def _untick(self, d, n):
        card = self._card(d, n, lambda c: c["ticked"])
        if card is not None:
            yield ("press", d, "untick", card["task"])

    def _icon(self, d, n, icon):
        task = yield from self._open(d, n)
        if task is not None:
            yield ("press", d, "set_icon", task, items.ICONS[icon])

    def _prio(self, d, n, prio):
        task = yield from self._open(d, n)
        if task is not None:
            yield ("press", d, "set_priority", task, prio)

    def _delete(self, d, n):
        task = yield from self._open(d, n)
        if task is not None:
            yield ("press", d, "delete_task", task)

    def _todo(self, d, n):
        card = self._card(d, n)
        if card is not None:
            yield ("press", d, "put_on_todo", card["task"])

    def _put(self, d, n, day, part):
        card = self._card(d, n)
        if card is not None:
            yield ("press", d, "put_on_day", card["task"], self.day(d, day), part)

    def _drop(self, d, n, target, place, then):
        """3.6: a card is dragged onto a target on the same screen and
        dropped before one of its cards, or at its end (`place` 5).  The
        cards and targets are the days shown and the To-do list beside them
        or in its view; `target` 0 is the target the card is on, so that
        reordering by hand is frequent.  `then` 0-4: nothing more; 5: its
        task view sets a start time (3.7); 6: the task view of a card the
        target showed before the drop clears its start time (3.7), so a
        task given a start after an earlier drop comes back to a hand
        position the drop may have given another task too; 7: its
        priority (3.3).  3.3 and 3.7 leave `pos`, so tasks with a start
        and a hand position, and tasks with the same `pos` in one list,
        come about (4.1, 4.2)."""
        screen = self.screens[d]
        if screen.get("view") == "settings":
            yield ("press", d, "show_view", ("day", "todo")[n % 2])
            screen = self.screens[d]
        targets = [(day["day"], p, [c["task"] for c in part["cards"]])
                   for day in shown_days(screen) for p, part in enumerate(day["parts"])]
        if screen.get("todo"):
            targets.append((None, None, [c["task"] for group in screen["todo"]["groups"]
                                         for c in group["cards"]]))
        task = pick([t for _, _, cards in targets for t in cards], n)
        if task is None:
            return
        if target == 0:
            to = next(t for t in targets if task in t[2])
        else:
            to = pick(targets, target - 1)
        day, part, cards = to
        before = None if place == 5 or not cards else pick(cards, place)
        if day is None:
            yield ("press", d, "drop_on_todo", task, before)
        else:
            yield ("press", d, "drop_on_day", task, day, part, before)
        if then < 5:
            return
        if then == 6:
            task = pick(cards, n + place) or task
        view = self.screens[d].get("task")
        if not view or view["card"]["task"] != task:
            yield ("press", d, "open_task", task)
            view = self.screens[d].get("task")
        if not view or view["card"]["task"] != task:
            return
        if then == 5:
            yield ("press", d, "set_start", task, STARTS[(n + place) % len(STARTS)])
        elif then == 6:
            yield ("press", d, "clear_start", task)
        else:
            yield ("press", d, "set_priority", task, (n + place) % 4)

    def _set_start(self, d, n, start):
        task = yield from self._open(d, n)
        if task is not None:
            yield ("press", d, "set_start", task, STARTS[start])

    def _clear_start(self, d, n):
        task = yield from self._open(d, n)
        if task is not None:
            yield ("press", d, "clear_start", task)

    def _a_step(self, d, n, wanted=lambda step: True):
        """The n-th step of the open task view (of those `wanted` gives,
        if any); when no task view is open, of the first card that says
        it has steps (10.7, text 4)."""
        screen = self.screens[d]
        if not screen.get("task"):
            for card in view_cards(screen):
                if any(STEP_TEXT.fullmatch(t["text"]) for t in card["texts"]):
                    yield ("press", d, "open_task", card["task"])
                    break
            screen = self.screens[d]
        if not screen.get("task"):
            return None
        steps = screen["task"]["steps"]
        return pick([s for s in steps if wanted(s)] or steps, n)

    def _folding(self, d, n):
        """The cards of the view that have a fold control (10.7), after
        leaving Settings, which has no cards."""
        if self.screens[d].get("view") == "settings":
            yield ("press", d, "show_view", ("day", "todo")[n % 2])
        return [c for c in view_cards(self.screens[d]) if c.get("fold")]

    def _fold(self, d, n):
        """10.7: the fold control of the n-th card that has one.  For n 7
        the other control of any card, which it does not show (0.1: a fold
        control that has become an unfold control, or a card with no
        visible step, does nothing)."""
        cards = yield from self._folding(d, n)
        if n == 7:
            card = pick(view_cards(self.screens[d]), n)
            if card is not None:
                yield ("press", d, "fold_steps" if card.get("fold") != "unfolded"
                       else "unfold_steps", card["task"])
            return
        card = pick(cards, n)
        if card is not None:
            yield ("press", d, "unfold_steps" if card["fold"] == "folded" else "fold_steps",
                   card["task"])

    def _card_step(self, d, n, m):
        """3.8 from a card (10.7): the m-th step of the n-th card with steps
        ticked or un-ticked (for m 2, and then back), after unfolding the
        card if it is folded.  For
        m 3 the press had to wait while Settings was opened, where no card
        is shown (0.1: it does nothing)."""
        cards = yield from self._folding(d, n)
        card = pick(cards, n)
        if card is None:
            return
        if card["fold"] == "folded":
            yield ("press", d, "unfold_steps", card["task"])
            card = next((c for c in view_cards(self.screens[d]) if c["task"] == card["task"]),
                        None)
        step = pick(card["steps"], m) if card else None
        if step is None:
            return
        if m == 3:
            yield ("press", d, "show_view", "settings")
        # A card's control names its task (D-R-12): Thursday's and Friday's
        # cards of one series show the same steps.  For m 1 a tick is the
        # press without the task, which does for a task that does not repeat.
        name = "untick_step" if step["ticked"] else "tick_step"
        if m == 1 and not step["ticked"]:
            yield ("press", d, name, step["step"])
        else:
            yield ("press", d, name + "_of", card["task"], step["step"])
        if m == 2:
            # and back: the control of the same card is now the other one
            yield ("press", d, ("tick_step_of" if step["ticked"] else "untick_step_of"),
                   card["task"], step["step"])

    def _tick_step(self, d, n):
        step = yield from self._a_step(d, n, lambda s: not s["ticked"])
        if step is not None:
            yield ("press", d, "tick_step", step["step"])

    def _untick_step(self, d, n):
        step = yield from self._a_step(d, n, lambda s: s["ticked"])
        if step is not None:
            yield ("press", d, "untick_step", step["step"])

    def _step_icon(self, d, n, icon):
        """3.8 (docs/PLAN.md D-I-2, D-I-3): the icon control of the n-th
        step of the task view.  For the last `icon` the press had to wait
        while the task view was closed and the card unfolded: the step is
        on the card with its tick control only (0.1: it does nothing).
        For a quarter of the others the step's title is dirty first, so
        its commit comes before the icon is written (0.7)."""
        step = yield from self._a_step(d, n)
        if step is None:
            return
        if icon < len(items.ICONS) and icon % 4 == n:
            field = ("step_title", step["step"])
            self.typed[d] = field
            yield ("field_changed", d, field, "Renamed %d" % icon)
        if icon == len(items.ICONS):
            task = self.screens[d]["task"]["card"]["task"]
            other = items.ICONS[(items.ICONS.index(step["icon"]) + 1) % len(items.ICONS)]
            yield ("press", d, "close_task", task)
            yield ("press", d, "unfold_steps", task)
            yield ("press", d, "set_step_icon", step["step"], other)
            return
        yield ("press", d, "set_step_icon", step["step"], items.ICONS[icon])

    def _repeat(self, d, n, rule, how):
        """3.13 (2.7; docs/PLAN.md D-R-1 to D-R-12): the repeat control of
        the task view of the n-th card set to Never or to a rule.  For the
        last `rule` the press had to wait while the task view was closed,
        where there is no repeat control (0.1: it does nothing).  Never
        with an odd n is pressed in the view of another card of the same
        series, when one is shown: the series stops after that day.
        `how` 1 first ticks a step in the task view and then shows two
        weeks (10.2: every weekday and a week's repeat); `how` 2 makes it Every month from a 31st and shows the
        last day of the next month that is shorter (2.7); `how` 3 then
        closes the task view and drops the card on the To-do list, where
        an occurrence never goes (3.6)."""
        task = yield from self._open(d, n)
        if task is None:
            return
        choices = (None,) + items.REPEATS
        if rule == len(choices):
            yield ("press", d, "close_task", task)
            yield ("press", d, "set_repeat", task, choices[n % len(choices)])
            return
        if how == 2:
            yield from self._month_end(d, task)
            return
        card = self.screens[d]["task"]["card"]
        if rule == 0 and n % 2 and card.get("repeat"):
            others = [c for c in view_cards(self.screens[d])
                      if c["task"] != task and c.get("repeat") and c["title"] == card["title"]]
            if others:
                yield ("press", d, "close_task", task)
                yield ("press", d, "open_task", others[-1]["task"])
                if not self.screens[d].get("task"):
                    return
                task = self.screens[d]["task"]["card"]["task"]
        if how == 1 and rule:
            # a step ticked before: the first occurrence takes the tick (3.13)
            step = pick([x for x in self.screens[d]["task"]["steps"] if not x["ticked"]], n)
            if step is not None:
                yield ("press", d, "tick_step", step["step"])
        yield ("press", d, "set_repeat", task, choices[rule])
        if how == 1:
            yield ("press", d, "set_day_count", 14)
        if how == 3 and self.screens[d].get("task"):
            task = self.screens[d]["task"]["card"]["task"]
            yield ("press", d, "close_task", task)
            yield ("press", d, "drop_on_todo", task, None)

    def _month_end(self, d, task):
        """Every month from the 31st of a month before one that is shorter;
        the Day view then goes (one day at a time, as a user does) to the
        last day of that shorter month, the occurrence's day."""
        shown = shown_days(self.screens[d])
        if not shown or not self.screens[d].get("task"):
            return
        start = items.to_date(shown[0]["day"])
        if start.year >= 9999:
            return                      # 10.2: no later month to show
        year, month = start.year, start.month
        for _ in range(3):
            # `month` with 31 days before one that is shorter
            after = (year + month // 12, month % 12 + 1)
            first = datetime.date(year, month, calendar.monthrange(year, month)[1])
            last = datetime.date(*after, calendar.monthrange(*after)[1])
            if first.day == 31 and last.day < 31 and first >= start:
                break
            year, month = after
        else:
            return
        yield ("press", d, "put_on_day", task, items.to_day(first), 1)
        if not self.screens[d].get("task"):
            return
        task = self.screens[d]["task"]["card"]["task"]
        yield ("press", d, "set_repeat", task, "month")
        yield ("press", d, "close_task", self.screens[d]["task"]["card"]["task"]
               if self.screens[d].get("task") else task)
        yield ("press", d, "set_day_count", 1)
        for _ in range(min((last - start).days, 70)):
            yield ("press", d, "show_next_day")

    def _delete_step(self, d, n):
        step = yield from self._a_step(d, n)
        if step is not None:
            yield ("press", d, "delete_step", step["step"])

    def _move_step(self, d, n, place):
        step = yield from self._a_step(d, n)
        if step is not None:
            yield ("press", d, "move_step", step["step"],
                   self._before(self.screens[d]["task"]["steps"], place))

    @staticmethod
    def _before(steps, place):
        """3.8: where a step is dropped, "before step s" or, for `place`
        3, "at the end" (None).  It can be the step itself: a move to the
        place the step already has."""
        return None if place == 3 or not steps else pick(steps, place)["step"]

    def _folder(self, d, n):
        """3.10: "Change" is tapped, then a folder is chosen in the
        picker, or (the last `n`) the picker is cancelled."""
        yield from self._to_view(d, "settings")
        yield ("press", d, "change_folder_tapped")
        if n < len(PATHS):
            yield ("press", d, "change_folder", PATHS[n])

    def _move(self, d, n):
        screen = self.screens[d]
        if not screen.get("panel"):
            if not any(day["line"]["tappable"] for day in shown_days(screen)):
                return
            yield ("press", d, "open_panel", self.panel_day(d))
        offer = pick(self.screens[d].get("panel") or [], n)
        if offer is not None:
            yield ("press", d, "move_to_next_day", offer["task"])

    def _start(self, d, n):
        card = self._card(d, n, lambda c: c["timer"] == "start")
        if card is not None:
            self.timed[d] = card["task"]
            yield ("press", d, "start_timer", card["task"])

    def _glance_tick(self, d, n, m):
        """10.8: a control of the n-th card of the glance, in whatever view
        is shown: for m 0 its tick, 1 the tick of one of its steps (all of
        them, folded or not), 2 its Start or Stop, 3 its task view."""
        card = pick(glance_cards(self.screens[d]), n)
        if card is None:
            return
        task = card["task"]
        step = pick(card["steps"], n) if m == 1 else None
        if step is not None and n % 4 == 0:
            # the press without the task: of the step's own task (D-R-12), so
            # nothing on the card of an occurrence
            yield ("press", d, "untick_step" if step["ticked"] else "tick_step", step["step"])
        elif step is not None:
            yield ("press", d, "untick_step_of" if step["ticked"] else "tick_step_of", task,
                   step["step"])
        elif m == 2 and card["timer"] == "start":
            self.timed[d] = task
            yield ("press", d, "start_timer", task)
        elif m == 2 and card["timer"] == "stop":
            yield ("press", d, "stop_timer", task)
        elif m == 3:
            yield ("press", d, "open_task", task)
        else:
            yield ("press", d, "untick" if card["ticked"] else "tick", task)

    def _device_name(self, d, n, m):
        """1.15: the interface gives the device's name after a start (m 0:
        a restart first), or twice (m 1: the second is the same name); an
        install that writes nothing else names itself, allowed or not (2.5a,
        1.6), its line stamped now (m 2) or exactly two days before the
        start of today (m 3); Settings is shown first (m 4, 5), and for m 5
        a conflict copy is put in the folder and read, then the folder is
        unavailable for a read pass and the name is given in that mode."""
        if m == 0:
            yield ("restart", d)
        elif m in (2, 3):
            value = REMOTE_NAMES[n % len(REMOTE_NAMES)]
            ahead = 1
            if m == 3:
                ahead = self.world.devices[d].clock.today_start() - 2 * DAY - self.now(d)
            line = self._line(d, [("d" + NAMER, "name", value)], ahead, by=NAMER)
            yield ("append", d, NAMER_LOG, line)
            yield ("read_pass", d)
            return
        elif m >= 4:
            yield from self._to_view(d, "settings")
        own = self.world.install_id(d)
        if m == 5 and own is not None and self.world.folder(d) is not None:
            copy = own + ".sync-conflict-20261207-090000-ABCDEFG.log"
            yield ("append", d, copy, self._line(d, [(self._id("t"), "title", "Copy")], by=own))
            yield ("read_pass", d)
            yield ("fault", d, "available", False)
            yield ("read_pass", d)
        yield ("press", d, "set_device_name", DEVICE_NAMES[n])
        if m == 1:
            yield ("press", d, "set_device_name", DEVICE_NAMES[n])
        elif m == 5:
            yield ("fault", d, "available", True)

    def _start_next(self, d):
        """10.10: Start on the line of the next task (the glance names it in
        every view; the Day view shows the line on today)."""
        glance = self.screens[d].get("glance")
        if glance and glance["next"] is not None:
            self.timed[d] = glance["next"]
            yield ("press", d, "start_timer", glance["next"])

    def _typed(self, d, n, number, m):
        """6.6: "How long did it take?" in the task view of the n-th card
        that shows "how long?" (when none does, of any card, ticked first
        unless m is 3), opened first unless a task view is open (m 3:
        always).  The minutes are typed,
        then for m 0 "Save"; 1 Enter, then "Save"; 2 for even n the task
        un-ticked and ticked again before "Save" names the `done` the
        screen showed, for odd n a "Save" with another `done` (0.1, 0.7);
        3 "Save" pressed at once."""
        screen = self.screens[d]
        if not screen.get("task") or m == 3:
            cards = all_cards(screen)
            card = pick([c for c in cards if any(t["text"] == HOW_LONG for t in c["texts"])], n)
            if card is None:                # none: a card ticked now is untimed today
                card = pick(cards, n)
                if card is None:
                    return
                if not card["ticked"] and m != 3:
                    yield ("press", d, "tick", card["task"])
            yield ("press", d, "open_task", card["task"])
        view = self.screens[d].get("task")
        if not view:
            return
        task, typed = view["card"]["task"], view.get("typed")
        if typed is None:
            if m == 2:                      # a Save that is not shown (0.1)
                yield ("press", d, "save_typed_minutes", task, 0)
            return
        field = ("typed_minutes", None)
        self.typed[d] = field
        yield ("field_changed", d, field, number)
        if m == 1:                          # Enter is not "Save" (6.6)
            yield ("field_enter", d, field)
        done = typed["done"]
        if m == 2 and n % 2:                # a Save of an older screen (0.1)
            done -= 1
        elif m == 2:
            yield ("press", d, "untick", task)
            yield ("press", d, "tick", task)
        yield ("press", d, "save_typed_minutes", task, done)

    def _typed_undo(self, d, n):
        """7.3, 7.5: Undo of "Saved N" on the n-th card that offers it (when
        none does, after a "Save" of 6.6 as `typed` makes it); for odd n
        with a stale stamp, as a press that waited (0.1)."""
        card = self._card(d, n, lambda c: c.get("typed_undo") is not None)
        if card is None or card.get("typed_undo") is None:
            yield from self._typed(d, n, NUMBERS[n % len(NUMBERS)], 0)
            card = self._card(d, n, lambda c: c.get("typed_undo") is not None)
        if card is None or card.get("typed_undo") is None:
            return
        offer = card["typed_undo"]
        stamp = offer["stamp"]
        if n % 2:
            stamp = [stamp[0], stamp[1] + 1, stamp[2]]
        yield ("press", d, "undo", offer["item"], "seg", stamp)

    def _stop(self, d):
        yield self.stop_press(d)

    def stop_press(self, d):
        """The Stop control as the screen shows it: of the running card,
        or of no card (STACK.md: a shell reports the item it used)."""
        running = [c["task"] for c in all_cards(self.screens[d]) + glance_cards(self.screens[d])
                   if c["timer"] == "stop"]
        return ("press", d, "stop_timer", running[0] if running else None)

    def undo_press(self, d, task, field):
        """Undo of `field` of `task`, with the slot stamp the screen gives
        that offer, or None when it shows no such offer (0.1, 7.5)."""
        screen = self.screens[d]
        stamp = None
        if field == "len":
            stamp = next((c["len_undo_stamp"] for c in all_cards(screen)
                          if c["task"] == task and c["len_undo"] is not None), None)
        else:
            lines = [screen.get("deleted")] if field == "deleted" else moved_lines(screen)
            line = next((line for line in lines if line and line["task"] == task), None)
            if line:
                stamp = line["stamp"]
        return ("press", d, "undo", task, field, stamp)

    def note_press(self, d, name):
        """"Use N" or "Keep N'" of the note the screen shows, if any;
        "Use N" names its N (0.1)."""
        note = self.screens[d].get("note")
        if name == "use_usual":
            return ("press", d, name) + ((note["task"], note["minutes"]) if note
                                         else (None, None))
        return ("press", d, name, note["task"] if note else None)

    def _still(self, d):
        yield ("press", d, "still_working")

    def _stop_now(self, d):
        yield ("press", d, "stop_now")

    def _save(self, d):
        yield ("press", d, "save_minutes_spent")

    def _undo(self, d, which, n):
        screen = self.screens[d]
        field = UNDO_FIELDS[which]
        if field == "len":
            card = self._card(d, n, lambda c: c["len_undo"] is not None)
            task = None if card is None else card["task"]
        else:
            lines = [screen.get("deleted")] if field == "deleted" else moved_lines(screen)
            line = pick([line for line in lines if line], n)
            task = line["task"] if line else pick(self.tasks, n)
        if task is not None:
            yield self.undo_press(d, task, field)

    def _a_note(self, d):
        """Open a note when none is open and one can be opened."""
        screen = self.screens[d]
        if screen.get("note") is None and "exit" not in screen:
            for card in view_cards(screen):
                if any(t["tappable"] for t in card["texts"]):
                    yield ("press", d, "open_note", card["task"], False)
                    break

    def _use(self, d):
        yield from self._a_note(d)
        yield self.note_press(d, "use_usual")

    def _keep(self, d):
        yield from self._a_note(d)
        yield self.note_press(d, "keep_length")

    def _sample(self, d, key, spelling, minutes):
        """A task like the others of its key, timed and ticked (8.2)."""
        task = yield from self._new_task(d, spelling, KEYS[key][spelling])
        if task is None:
            return
        self.timed[d] = task
        yield ("press", d, "start_timer", task)
        yield ("advance", SAMPLE_MINUTES[minutes] * MINUTE)
        yield ("press", d, "tick", task)

    def _new_task(self, d, part, text):
        """Create a task in the view shown; its id, or None."""
        if self.screens[d].get("view") == "settings":
            yield ("press", d, "show_view", "day")
        before = {c["task"] for c in view_cards(self.screens[d])}
        yield from self._create(d, part, text)
        new = [c["task"] for c in view_cards(self.screens[d]) if c["task"] not in before]
        return new[0] if len(new) == 1 else None

    def _countdown(self, d, length, late):
        """A task with a planned length is timed for exactly that long,
        or a little less or more (10.4)."""
        task = yield from self._new_task(d, length % 4, "Countdown")
        if task is None:
            return
        yield ("press", d, "open_task", task)
        yield ("field_changed", d, ("length", None), "%d" % COUNTDOWNS[length])
        yield ("field_enter", d, ("length", None))
        self.timed[d] = task
        yield ("press", d, "start_timer", task)
        yield ("advance", COUNTDOWNS[length] * MINUTE + (0, -MINUTE, MINUTE, 30_000)[late])

    def _forgot(self, d, n, wait, answer, number):
        """A timer is left running until the question of 6.5 may show,
        and the question is answered."""
        if not any(c["timer"] == "stop" for c in all_cards(self.screens[d])):
            yield from self._start(d, n)
        yield ("advance", FORGOTTEN[wait] * MINUTE)
        if answer == 0:
            yield ("press", d, "still_working")
        elif answer == 1:
            yield ("press", d, "stop_now")
        elif answer == 2:
            yield from self._minutes(d, number, 0)

    def _invalid(self, d, n, which):
        """A value that is not allowed reaches the cache (1.6), and the
        user then sets the field to its default: the write is not dropped,
        since step 1 of 1.12 looks at the raw value."""
        task = yield from self._open(d, n)
        if task is None:
            return
        field, value = (("len", 5000), ("place", {"day": "2026-02-30", "part": 0,
                                                  "start": None, "at": 1}),
                        ("prio", 7), ("done", "yes"), ("len", 0))[which]
        if which == 4:                  # the budgets (3.7): 480 is the default
            yield ("append", d, REMOTE_LOG,
                   self._line(d, [("settings", "budget", [480] * 6)]))
            yield ("read_pass", d)
            yield from self._to_view(d, "settings")
            yield ("field_changed", d, ("budget", n % 7), "5")
            yield ("field_changed", d, ("budget", n % 7), "480")
            yield ("field_enter", d, ("budget", n % 7))
            return
        yield ("append", d, REMOTE_LOG, self._line(d, [(task, field, value)]))
        yield ("read_pass", d)
        if not self.screens[d].get("task"):
            return
        if which == 0:
            # The field shows "0" already; only a dirty field commits (0.7).
            yield ("field_changed", d, ("length", None), "5")
            yield ("field_changed", d, ("length", None), "0")
            yield ("field_enter", d, ("length", None))
            yield self.undo_press(d, task, "len")
        elif which == 1:
            yield ("press", d, "put_on_todo", task)
            yield self.undo_press(d, task, "place")
        elif which == 2:
            yield ("press", d, "set_priority", task, 0)
        else:
            yield ("press", d, "untick", task)

    def _order(self, d, n, part):
        """A valid line of another writer with the members of a `place`
        object in another order than section 2's (1.3 accepts any order);
        the user moves the task and undoes the move, which writes that
        value back (1.12 step 4: in the order of section 2)."""
        task = yield from self._open(d, n)
        if task is None:
            return
        self.made += 1
        now = self.now(d)
        j = ('{"w":[["%s","place",{"at":%d,"start":null,"part":%d,"day":"%s"}]],'
             '"d":"%s","c":%d,"l":%d}' % (task, now, part + 1, self.today(d), REMOTE,
                                          self.made, now + 1)).encode("utf-8")
        yield ("append", d, REMOTE_LOG, b"%08x %s\n" % (crc32(j), j))
        yield ("read_pass", d)
        if self.screens[d].get("task"):
            yield ("press", d, "put_on_todo", task)
            yield self.undo_press(d, task, "place")

    def _power(self, d, how):
        """The power goes off (1.12 step 5: "flush"): right after an edit,
        after a short write, or after a flush that failed."""
        if how == 1:
            yield ("fault", d, "tear_append", 5)
        elif how == 2:
            yield ("fault", d, "fail_flush", 1)
        yield from self._create(d, 0, "Before the power went")
        yield ("power", d)

    def _dropped(self, d, n, text):
        """0.7: "in a number field input whose characters are all dropped
        is input".  The title is left dirty, then letters are typed after
        the length shown: the length keeps its content, and the title is
        committed first."""
        task = yield from self._open(d, n)
        if task is None or not self.screens[d].get("task"):
            return
        yield ("field_changed", d, ("title", None), text)
        if self.screens[d].get("task"):
            shown = self.screens[d]["task"]["length"]["content"]
            yield ("field_changed", d, ("length", None), shown + " min")

    def _tie(self, d, key):
        """8.2: samples are ordered by `done`, then id.  Four tasks of one
        key: two done now (10 and 50 minutes), two done 100 minutes ago
        (20 and 40 minutes); the third sample is the one of the smaller
        id, so a fifth task of 90 minutes usually takes 20 (8.3, 8.4)."""
        now = self.now(d)
        writes = []
        for k, (back, minutes) in enumerate(((0, 10), (0, 50), (100, 20), (100, 40))):
            done = self._id("t")
            end = max(1, now - back * MINUTE)
            writes += [(done, "created", now), (done, "title", KEYS[key][0]),
                       (done, "done", end),
                       (self._id("g"), "seg", {"task": done, "by": REMOTE, "end": end,
                                               "start": max(0, end - minutes * MINUTE)})]
        new = self._id("t")
        writes += [(new, "created", now), (new, "title", KEYS[key][0]), (new, "len", 90),
                   (new, "place", {"day": self.day(d, 0), "part": 0, "start": None,
                                   "at": now})]
        yield ("append", d, REMOTE_LOG, self._line(d, writes))
        yield ("read_pass", d)

    def _untitled(self, d, n, place):
        """3.8: a move writes `pos` to the task's visible steps only.
        Another install adds three steps to the task of the open task
        view; the middle one has no title (2.6: not shown).  Then a step
        is moved."""
        task = yield from self._open(d, n)
        if task is None:
            return
        writes = []
        for k, title in enumerate(("Above", None, "Below")):
            step = self._id("s")
            writes += [(step, "task", task), (step, "pos", k + 1)]
            if title is not None:
                writes.append((step, "title", title))
        yield ("append", d, REMOTE_LOG, self._line(d, writes))
        yield ("read_pass", d)
        if self.screens[d].get("task"):
            steps = self.screens[d]["task"]["steps"]
            step = pick(steps, n)
            if step is not None:
                yield ("press", d, "move_step", step["step"], self._before(steps, place))

    def _golden(self, d, which, n):
        """A line of another writer that is just inside or just outside one
        part of 1.3, or a valid line with one byte of its JSON text
        changed and the right checksum in front.  It makes a task on today
        or names it twice, so a wrong verdict shows."""
        self.made += 1
        now = self.now(d)
        task = self._id("t")
        title = ('"Golden %d"' % which, '"Golden \\ud83d %d"' % which,
                 '"Golden \\ud83d\\ude00"', '"\\u0047olden"')[
            {2: 1, 8: 2, 9: 3}.get(which, 0)]
        w = ('[["%s","created",%d],["%s","title",%s],'
             '["%s","place",{"day":"%s","part":0,"start":null,"at":%d}]%s]'
             % (task, now, task, title, task, self.today(d), now,
                ',["%s","title","Twice"]' % task if which == 7 else ""))
        l, c, by = now + 1, self.made, REMOTE
        if which == 5:
            l = LIMIT                   # (e): 2^53 is out of range
        if which == 6:
            by = REMOTE.upper().replace("EE", "EF")     # (f): not lower case
        j = '{"l":%d,"c":%d,"d":"%s","w":%s}' % (l, c, by, w)
        if which == 3:
            j = j[:-1] + ',"c":%d}' % c                 # (c): a name twice
        elif which in (4, 9):
            j = ' {"w":%s, "future":[{"a":1}],"d":"%s","c":%d,"l":%d}\t' % (w, by, c, l)
        raw = j.encode("utf-8")
        if which == 1:
            raw = b"\xef\xbb\xbf" + raw               # (b): a byte order mark
        elif which in (10, 11):         # one byte changed, the checksum right
            i = n % len(raw)
            new = (b'"', b"\\", b"}", b"]", b",", b"0", b"A", b"\xff", b"", None)[n % 10]
            raw = raw[:i] + (raw[i:i + 1] * 2 if new is None else new) + raw[i + 1:]
        head = b"%08x" % crc32(raw)
        if which == 0:
            head = head.upper() if head != head.upper() else b"%08X" % (crc32(raw) ^ 1)
        yield ("append", d, REMOTE_LOG, head + b" " + raw + b"\n")
        yield ("read_pass", d)
        if which == 5:                  # a stamp at the limit would stop the next edit
            yield from self._create(d, 0, "After the golden line")

    def _stray(self, d, which, n):
        """An event that names something the screen does not show, or a
        control that is not there: it must do nothing at all."""
        screen = self.screens[d]
        shown = {c["task"] for c in all_cards(screen)}
        task = pick([t for t in self.tasks if t not in shown] or self.tasks, n) \
            or "t" + "0" * 16
        there = screen["task"]["steps"] if screen.get("task") else []
        step = pick([s for s in self.steps
                     if all(s != x["step"] for x in there)] or self.steps, n) \
            or "s" + "0" * 16
        near = (pick(view_cards(screen), n) or {"task": task})["task"]
        known = pick(self.steps, n) or step
        noted = ([c["task"] for c in view_cards(screen)
                  if any(t["tappable"] for t in c["texts"])
                  and c["task"] != (screen.get("task") or {"card": c})["card"]["task"]]
                 or [near])[0]
        fields = shown_fields(screen)
        absent = [f for f in (("title", None), ("length", None), ("create_step", None),
                              ("minutes_spent", None), ("budget", n % 7),
                              ("create_task", n % 4), ("create_task", "todo%d" % (n % 4)),
                              ("step_title", step)) if f not in fields]
        events = (
            ("press", d, "tick", task), ("press", d, "open_task", task),
            ("press", d, "delete_task", task), ("press", d, "set_priority", task, n % 4),
            ("press", d, "start_timer", task), self.undo_press(d, task, "len"),
            self.undo_press(d, task, "place"), self.undo_press(d, task, "deleted"),
            ("press", d, "tick_step", step), ("press", d, "move_to_next_day", task),
            ("press", d, "put_on_day", task, self.day(d, n), n % 4),
            ("press", d, "change_folder", PATHS[n % 2]),
            # controls of a task view that is not open (10.7), of the
            # panel that is not open (5.4), for something that is shown
            ("press", d, "set_start", near, STARTS[n]),
            ("press", d, "clear_start", near),
            ("press", d, "tick_step", known), ("press", d, "delete_step", known),
            ("press", d, "move_step", known, None),
            ("press", d, "move_to_next_day", near),
            # dropped before a step that is not a visible step of the task
            # view, or before itself (3.8)
            ("press", d, "move_step", (pick(there, n) or {"step": known})["step"], step),
            ("press", d, "move_step", (pick(there, n) or {"step": known})["step"],
             (pick(there, n) or {"step": known})["step"]),
            # the note of a card, as if it were the note of the open task view
            ("press", d, "open_note", noted, True),
            ("field_changed", d, pick(absent, n) or ("title", None), "Stray"),
            ("field_enter", d, pick(absent, n) or ("title", None)),
            # controls of the task view for a card that is shown (10.7)
            ("press", d, "set_icon", near, items.ICONS[n % len(items.ICONS)]),
            ("press", d, "set_priority", near, n % 4))
        yield events[which]

    # read passes, 30-second ticks, clocks

    def _pass(self, d):
        yield ("read_pass", d)

    def _thirty(self, d):
        yield ("thirty", d)

    def _advance(self, n):
        yield ("advance", ADVANCES[n])

    def _zone(self, d, n, then):
        """The device's time zone changes (a trip, daylight saving time):
        "today" can move with no clock change (0.1, 9.1)."""
        yield ("zone", d, ZONES[n])
        if then:
            yield ("press", d, "show_today")

    def _jump(self, d, n):
        now = self.world.devices[d].clock.now()
        midnight = (now // DAY + 1) * DAY
        yield ("jump", d, (now - 60 * MINUTE, now - DAY, midnight - 1, midnight - 1,
                           0, -1, LIMIT, END_OF_TIME + 23 * 60 * MINUTE,
                           self.world.devices[1 - d].clock.now())[n])

    # the other installs

    def _sync(self, source, cut, then_read):
        """The sync tool brings one install's own log, or a prefix of it,
        to the other install."""
        folder = self.world.folder(source)
        name = self.world.install_id(source) + ".log"
        if folder is None or name not in folder.files:
            return
        data = bytes(folder.files[name])
        if cut == 1:                    # all but the last line
            data = data[:data.rfind(b"\n", 0, len(data) - 1) + 1]
        elif cut == 2:                  # the last line is torn
            data = data[:max(0, len(data) - 7)]
        elif cut == 3:
            data = data[:len(data) // 2]
        yield ("deliver", 1 - source, name, data)
        if then_read:
            yield ("read_pass", 1 - source)

    def _remote(self, d, what, a, b, text):
        """Lines of an install that exists only as a log.  They reach
        device `d`; unless `b` says otherwise a read pass follows."""
        now = self.now(d)
        task = (self._focus(d, a) if b % 2 else pick(self.tasks, a)) or self._id("t")
        today = self.today(d)
        typed = items.entered_text(text)            # not cleaned (3.1)
        text = items.clean_title(typed)
        ahead = -DAY if b == 7 else 1   # a stamp that loses, now and then
        if what == 0:                   # a task on a day, with a length
            new = self._id("t")
            start = STARTS[a] if b % 3 == 0 else None
            part = items.part_of(start) if start is not None else b % 4
            writes = [(new, "created", now), (new, "title", text or "Remote"),
                      (new, "place", {"day": self.day(d, a), "part": part,
                                      "start": start, "at": now}),
                      (new, "len", LENGTHS[b]), (new, "prio", a % 4)]
        elif what == 1:                 # a task on the To-do list
            new = self._id("t")
            writes = [(new, "created", now - a), (new, "title", text or "Remote"),
                      (new, "prio", b % 4), (new, "icon", items.ICONS[a])]
        elif what == 2:                 # another install's timer (6.3 rule 3)
            writes = [("r" + REMOTE, "run", {"task": task, "start": max(0, now - a * MINUTE)})]
        elif what == 3:                 # ... which ends
            writes = [("r" + REMOTE, "run", None)]
        elif what == 4:                 # a tick elsewhere (6.3 rule 1)
            writes = [(task, "done", max(0, now - a * MINUTE))]
        elif what == 5:
            writes = [(task, "done", None)]
        elif what == 6:                 # deleted elsewhere (6.3 rule 2)
            writes = [(task, "deleted", b % 2 == 0)]
        elif what == 7:                 # a title elsewhere; "" is not allowed (1.6)
            writes = [(task, "title", (text, typed)[b % 2])]
        elif what == 8:                 # values that are not allowed (1.6)
            writes = [((task, "len", 5000), (task, "icon", "rocket"), (task, "prio", 7),
                       (task, "title", " padded "), (task, "done", "yes"),
                       (task, "place", {"day": today, "part": 1, "start": 900, "at": now}),
                       (task, "place", {"day": "2026-02-30", "part": 0, "start": None,
                                        "at": now}),
                       (task, "kept", -1))[b]]
        elif what == 9:                 # this install's own run, written elsewhere (2.4)
            own = self.world.install_id(d)
            writes = [("r" + own, "run",
                       {"task": ("no task at all", task, "t" + "9" * 16)[b % 3],
                        "start": max(0, now - a * MINUTE)})]
        elif what == 10:                # steps, with `pos` tied and far apart
            writes = []
            for k in range(1 + b % 3):
                new = self._id("s")
                writes += [(new, "task", task), (new, "title", "%s %d" % (text or "Step", k)),
                           (new, "pos", (1, 1, LIMIT - 1, 10, 9)[(a + k) % 5]),
                           (new, "done", k == 1)]
            if b >= 4:                  # and hand positions (3.6), tied too, in one list
                screen = self.screens[d]
                lists = [[c["task"] for c in part["cards"]]
                         for day in shown_days(screen) for part in day["parts"]]
                if screen.get("todo"):
                    lists += [[c["task"] for c in group["cards"]]
                              for group in screen["todo"]["groups"]]
                mates = next(([t for t in cards if t != task] for cards in lists
                              if task in cards), [])
                other = pick(mates, a) or pick(self.tasks, a + b)
                writes.append((task, "pos", (1, 1, LIMIT - 1, 10, 9)[a % 5]))
                if other is not None and other != task:
                    writes.append((other, "pos", (1, 1, LIMIT - 1, 10, 9)[(a + b) % 5]))
        elif what == 11:                # budgets (2.5), allowed or not
            writes = [("settings", "budget",
                       ([LENGTHS[a]] * 7, [0] * 7, [480] * 6, [60, 120, 180, 240, 300, 360, 1440],
                        [480] * 7, [1441] * 7, "none", [30] * 7)[b])]
        elif what == 12:                # measured time (6.4): segments that overlap
            writes = []
            for k in range(1 + b % 3):
                start = max(0, now - (a + 2 + 10 * k) * MINUTE)
                writes.append((self._id("g"), "seg",
                               {"task": task, "by": REMOTE, "start": start,
                                "end": start + (5 + 7 * b) * MINUTE}))
        elif what == 13:                # items and fields no version knows (1.6)
            writes = [("x" + typed, "y", [a, b]), (task, "colour", "red"),
                      ("settings", "theme", {"dark": True})]
        elif what == 14:                # a length, a kept length
            writes = [(task, ("len", "kept")[b % 2], LENGTHS[a])]
        else:                           # a far future stamp (1.14)
            writes = [(task, "prio", a % 4)]
            ahead = (600_001, 3 * 60 * MINUTE, 600_000, DAY)[b % 4]
        line = self._line(d, writes, ahead)
        if what == 13 and b == 6:       # a damaged line (1.3, 1.9)
            line = line[:9] + b"x" + line[10:]
        yield ("append", d, REMOTE_LOG, line)
        if b % 4 != 3:
            yield ("read_pass", d)

    def _crowd(self, d, day, length, n):
        """Tasks with lengths on one day and one on the day after, so that
        days are over and tasks are offered for moving (5.3, 5.4)."""
        now = self.now(d)
        where = self.day(d, day)
        writes = []
        for k in range(2 + n % 2):
            new = self._id("t")
            writes += [(new, "created", now), (new, "title", "Crowd %d" % k),
                       (new, "place", {"day": where, "part": (n + k) % 4, "start": None,
                                       "at": now + k}),
                       (new, "len", LENGTHS[(length + 3 * k) % len(LENGTHS)] or 300)]
        after = items.day_after(where)
        if n >= 2 and after is not None:
            new = self._id("t")
            writes += [(new, "created", now), (new, "title", "Next"),
                       (new, "place", {"day": after, "part": 0, "start": None, "at": now}),
                       (new, "len", (240, 470)[n % 2])]
        yield ("append", d, REMOTE_LOG, self._line(d, writes))
        yield ("read_pass", d)

    def _rival(self, d, how, a, fault):
        """What ends a running timer after a read pass (6.3): a tick, a
        delete or an emptied title elsewhere, another install's run.
        `fault`: the edit that ends it meets a failing append or a failing
        cache transaction (1.12 steps 5 and 6 in the last step of a pass)."""
        stop = [c["task"] for c in all_cards(self.screens[d]) if c["timer"] == "stop"]
        task = stop[0] if stop else self.timed.get(d)
        if task is None:
            return
        now = self.now(d)
        writes = ([(task, "done", max(0, now - a * MINUTE))],
                  [(task, "deleted", True)],
                  [(task, "title", "")],
                  [("r" + REMOTE, "run", {"task": task, "start": max(0, now - a * MINUTE)})],
                  [("r" + REMOTE, "run", {"task": self._id("t"), "start": now})],
                  [(task, "done", now + a * MINUTE)],
                  # two rules hold at once: the first in the order of 6.3 decides
                  [(task, "done", max(0, now - (a + 1) * MINUTE)),
                   ("r" + REMOTE, "run", {"task": task, "start": now})],
                  [(task, "deleted", True),
                   (task, "done", max(0, now - (a + 1) * MINUTE))])[how]
        yield ("append", d, REMOTE_LOG, self._line(d, writes))
        if fault == 1:
            yield ("fault", d, "fail_cache", 1, 1)
        elif fault == 2:
            yield ("fault", d, "fail_append", 1)
        yield ("read_pass", d)

    def _conflict(self, d, n):
        """A conflict copy of the own log (1.1, 1.7): another device with
        this install id has written a line.  For `n` of 6 and 7 that line
        has the whole stamp of a line of the own log and another value for
        its first write: two devices with one install id made one stamp
        (1.5 decides by the value)."""
        own = self.world.install_id(d)
        task = pick(self.tasks, n) or self._id("t")
        line = self._line(d, [(task, "prio", (n + 1) % 4)], by=own)
        if n >= 6:
            line = self._same_stamp(d, n) or line
        yield ("append", d, own + ".sync-conflict-20261207-090000-ABCDEFG.log", line)
        if n % 4:
            yield ("read_pass", d)

    def _same_stamp(self, d, n):
        """A line with the stamp of the last valid line of the own log that
        writes `prio` or `title`, giving that write another value; None
        when there is none."""
        folder = self.world.folder(d)
        data = bytes(folder.files.get(self.world.install_id(d) + ".log", b"")) \
            if folder is not None else b""
        for raw in reversed(data.splitlines(keepends=True)):
            try:
                edit = parse_line(raw)
            except Invalid:
                continue
            for w in edit.writes:
                if w.field == "prio" and isinstance(w.value, int) and 0 <= w.value <= 3:
                    value = (w.value + (1, 3)[n % 2]) % 4
                elif w.field == "title" and isinstance(w.value, str):
                    value = (w.value + "!", "!" + w.value)[n % 2]
                else:
                    continue
                return write_line(edit.l, edit.c, edit.d, [(w.item, w.field, value)])
        return None

    def _damage(self, d, n):
        """A line is damaged on disk (1.3, 1.7); for odd `n` the cache is
        deleted too, so that the damaged lines are counted (1.9)."""
        folder = self.world.folder(d)
        name = REMOTE_LOG if n < 4 else self.world.install_id(d) + ".log"
        if folder is not None and len(folder.files.get(name, b"")) > 20:
            if n < 2:
                yield ("append", d, name, b"not a line at all\n")
            else:
                yield ("damage", d, name, (len(folder.files[name]) * (3 + n)) // 11)
        if n % 2:
            yield ("fault", d, "delete_cache")
            yield ("restart", d)        # found missing at the start (1.9)
        yield ("read_pass", d)

    def _usual(self, d, key, length, spelling):
        """Three done tasks of one key with measured time, and a fourth
        with a planned length, on the day shown or, for odd `length`, on
        the To-do list (8.2-8.4)."""
        now = self.now(d)
        day = self.day(d, 0)
        writes = []
        for k in range(3):
            done = self._id("t")
            minutes = SAMPLE_MINUTES[(length + spelling + k) % len(SAMPLE_MINUTES)]
            end = max(1, now - k * 100 * MINUTE)
            writes += [(done, "created", now), (done, "title", KEYS[key][k]),
                       (done, "done", end),
                       (self._id("g"), "seg", {"task": done, "by": REMOTE,
                                               "start": max(0, end - minutes * MINUTE),
                                               "end": end})]
        new = self._id("t")
        writes += [(new, "created", now), (new, "title", KEYS[key][spelling]),
                   (new, "len", LENGTHS[length])]
        if length % 2 == 0:
            writes.append((new, "place", {"day": day, "part": spelling, "start": None,
                                          "at": now}))
        yield ("append", d, REMOTE_LOG, self._line(d, writes))
        yield ("read_pass", d)

    # what happens elsewhere while something is open here

    def _meanwhile(self, d, n, kind, remote, then, text, number, same):
        """A field of the task view is dirty when a change to what it
        edits arrives from elsewhere (0.7); for `same`, the field was
        only given the content it had."""
        task = yield from self._open(d, n)
        if task is None:
            return
        if kind == 3 and not self.screens[d]["task"]["steps"]:
            yield ("field_changed", d, ("create_step", None), "First")
            yield ("field_enter", d, ("create_step", None))
        view = self.screens[d].get("task")
        if not view:
            return
        step = pick(view["steps"], n)
        shown = {("title", None): view["title"]["content"],
                 ("length", None): view["length"]["content"],
                 ("create_step", None): view["create_step"]["content"]}
        field = (("title", None), ("length", None), ("create_step", None),
                 ("step_title", step["step"]) if step else ("title", None),
                 ("minutes_spent", None) if self.screens[d].get("question")
                 else ("length", None))[kind]
        if step:
            shown[("step_title", step["step"])] = step["title"]["content"]
        content = number if is_number(field) else text
        if same and field in shown:
            content = shown[field]
        self.typed[d] = field
        yield ("field_changed", d, field, content)
        writes = ([(task, "title", "Elsewhere")], [(task, "deleted", True)],
                  [(step["step"], "title", "Step elsewhere")] if step
                  else [(task, "title", "Elsewhere")],
                  [(step["step"], "deleted", True)] if step else [(task, "title", "")],
                  [(task, "len", LENGTHS[n])], [(task, "title", "")],
                  [(step["step"], "task", pick([t for t in self.tasks if t != task], n)
                    or self._id("t"))] if step else [(task, "prio", 2)])[
            # what is about the step for a step's title, the rest for the rest
            (2, 3, 6, 2, 3, 6, 1)[remote] if kind == 3 else (0, 1, 4, 5, 4, 5, 0)[remote]]
        yield ("append", d, REMOTE_LOG, self._line(d, writes))
        yield ("read_pass", d)
        if then == 1:
            yield ("field_enter", d, field)
        elif then == 2:
            yield ("press", d, "close_task", task)
        elif then == 3:
            yield self.undo_press(d, task, "len")

    def _redo(self, d, n, number):
        """Undo is pressed while the field of the same value is dirty:
        the commit comes first, and Undo no longer offers what it did
        (0.7, 7.3)."""
        task = yield from self._open(d, n)
        if task is None:
            return
        yield ("field_changed", d, ("length", None), "35")
        yield ("field_enter", d, ("length", None))
        yield ("field_changed", d, ("length", None), number)
        yield self.undo_press(d, task, "len")

    def _reorder(self, d, n, j, index):
        """A task gets steps until it has two or three, and one is moved
        (3.8, 3.9)."""
        if (yield from self._open(d, n)) is None:
            return
        for k in range(3):
            view = self.screens[d].get("task")
            if not view or len(view["steps"]) >= 2 + j % 2:
                break
            yield ("field_changed", d, ("create_step", None), "Step %d" % k)
            yield ("field_enter", d, ("create_step", None))
        view = self.screens[d].get("task")
        if view and view["steps"]:
            yield ("press", d, "move_step", pick(view["steps"], j)["step"],
                   self._before(view["steps"], index))

    def _after(self, d, n, action, remote, undo):
        """The user does something Undo can take back, and then the same
        task is changed elsewhere (7.1-7.5)."""
        if self.screens[d].get("view") == "settings":
            yield ("press", d, "show_view", ("day", "todo")[n % 2])
        cards = view_cards(self.screens[d])
        card = pick(cards, n)
        if card is None:
            return
        task = card["task"]
        if action == 0:
            if (yield from self._open(d, n)) is None:
                return
            task = self.screens[d]["task"]["card"]["task"]
            yield ("field_changed", d, ("length", None), "35")
            yield ("field_enter", d, ("length", None))
            field, echo = "len", 35
        elif action == 1:
            yield ("press", d, "put_on_todo" if self.screens[d].get("day") else "put_on_day",
                   *((task,) if self.screens[d].get("day") else (task, self.today(d), 0)))
            field, echo = "place", None
        else:
            # Delete is a control of the task view (10.7).
            yield self.close_press(d, "close_task")
            if action == 3 and len(cards) > 1:      # two deletes: the newer is `task`
                other = pick([c for c in cards if c["task"] != task], n)["task"]
                yield ("press", d, "open_task", other)
                yield ("press", d, "delete_task", other)
            yield ("press", d, "open_task", task)
            yield ("press", d, "delete_task", task)
            field, echo = "deleted", True
        writes = ([(task, field, echo)], [(task, "title", "Renamed elsewhere")],
                  [(task, "title", "")], [(task, "title", " padded ")],
                  [(task, "len", 50)], [])[remote]
        if writes:
            yield ("append", d, REMOTE_LOG, self._line(d, writes))
            yield ("read_pass", d)
        if undo:
            yield self.undo_press(d, task, field)

    def _noted(self, d, where, change, tap, minutes):
        """A note is open (8.5) when its task, or what the task usually
        takes, changes elsewhere; then something is tapped."""
        screen = self.screens[d]
        if "exit" in screen:
            return
        if screen.get("note") is None:
            noted = [c for c in view_cards(screen) if any(t["tappable"] for t in c["texts"])]
            if not noted:
                yield from self._usually_25(d)
                noted = [c for c in view_cards(self.screens[d])
                         if any(t["tappable"] for t in c["texts"])]
            if not noted:
                return
            if where:
                yield ("press", d, "open_task", noted[0]["task"])
            yield ("press", d, "open_note", noted[0]["task"], bool(where))
        note = self.screens[d].get("note")
        if not note:
            return
        task, usual = note["task"], note["minutes"]
        titles = [c["title"] for c in all_cards(self.screens[d]) if c["task"] == task]
        now = self.now(d)
        if change == 0 and titles:      # one more sample of the key, the newest
            new = self._id("t")
            writes = [(new, "created", now), (new, "title", titles[0]), (new, "done", now),
                      (self._id("g"), "seg",
                       {"task": new, "by": REMOTE, "end": now,
                        "start": max(0, now - SAMPLE_MINUTES[minutes] * MINUTE)})]
        elif change == 1:
            writes = [(task, "len", LENGTHS[minutes])]
        elif change == 2:
            writes = [(task, "kept", (7, "25", Number("25.5"), 25, "20", Number("20.5"), 20,
                                      5, "5", 50, 90)[minutes])]
        elif change == 3:
            writes = [(task, "deleted", True)]
        else:
            writes = []
        if writes:
            yield ("append", d, REMOTE_LOG, self._line(d, writes))
            yield ("read_pass", d)
        view = self.screens[d].get("task")
        taps = (None, ("open_note", task, False), ("use_usual", task, usual),
                ("keep_length", task), ("show_next_day",), ("show_view", "todo"),
                ("close_note", task), ("close_task", view["card"]["task"] if view else None),
                ("open_note", task, True), ("open_panel", self.panel_day(d)),
                ("use_usual", task, usual))[tap]
        if tap == 10 and self.screens[d].get("task"):
            # The commit of this length closes the note: "Use" is not
            # carried out (0.7, "the control is still shown").
            yield ("field_changed", d, ("length", None), "30")
        if taps:
            yield ("press", d) + taps

    def _usually_25(self, d):
        """A task of an hour that usually takes 25 minutes, in the view
        shown (8.2-8.4): samples of 21, 23 and 48 minutes."""
        yield from self._to_view(d, "day" if self.screens[d].get("view") == "settings"
                                 else self.screens[d].get("view"))
        now = self.now(d)
        title = "Noted %d" % self.made
        writes = []
        for k, minutes in enumerate((21, 23, 48)):
            done = self._id("t")
            end = max(1, now - k * 100 * MINUTE)
            writes += [(done, "created", now), (done, "title", title), (done, "done", end),
                       (self._id("g"), "seg", {"task": done, "by": REMOTE, "end": end,
                                               "start": max(0, end - minutes * MINUTE)})]
        new = self._id("t")
        writes += [(new, "created", now), (new, "title", title.upper()), (new, "len", 60)]
        if self.screens[d].get("day"):
            writes.append((new, "place", {"day": self.screens[d]["day"]["day"], "part": 0,
                                          "start": None, "at": now}))
        yield ("append", d, REMOTE_LOG, self._line(d, writes))
        yield ("read_pass", d)

    def _blocked(self, d, n, which, fault, action, text):
        """A field is dirty and its commit, which comes before the next
        action (0.7), is stopped or fails (1.12 steps 2, 3, 5, 6)."""
        task = yield from self._open(d, n)
        if task is None:
            return
        field = (("title", None), ("length", None))[which]
        yield ("field_changed", d, field, "35" if which else text)
        if fault == 0:
            yield ("fault", d, "fail_append", 1)
        elif fault == 1:
            yield ("fault", d, "fail_cache", 1, 0)
        elif fault == 2:
            yield from self._behind(d, 0)
        elif fault == 3:
            yield from self._limit(d)
        yield ("press", d) + (("tick", task), ("delete_task", task), ("close_task", task),
                              ("show_view", "todo"), ("set_priority", task, 3))[action]

    def _asked(self, d, n, how, number):
        """The question of 6.5 is open and the minutes are typed in; then
        the save is stopped, or another field is dirty too, or the
        question goes away and comes back."""
        if not self.screens[d].get("question"):
            yield from self._forgot(d, n, 3, 3, "")
        if not self.screens[d].get("question"):
            return
        yield ("field_changed", d, ("minutes_spent", None), number)
        if how == 0:                    # stopped at step 2 of 1.12: the field keeps
            yield from self._behind(d, 0)       # what was typed
            yield ("press", d, "save_minutes_spent")
        elif how == 1:                  # stopped at step 3
            yield from self._limit(d)
            yield ("press", d, "save_minutes_spent")
        elif how == 2:
            running = [c["task"] for c in view_cards(self.screens[d]) if c["timer"] == "stop"]
            if running and not self.screens[d].get("task"):
                yield ("press", d, "open_task", running[0])
            if self.screens[d].get("task"):
                yield ("field_changed", d, ("title", None), "Typed before the save")
                # Enter in the field of 6.5 does nothing, after the commit
                # of the title (0.7).
                yield ("field_enter", d, ("minutes_spent", None))
            yield ("press", d, "save_minutes_spent")
        elif how == 3:
            yield ("press", d, "still_working")
            yield ("advance", 121 * MINUTE)
            yield ("thirty", d)
        else:
            own = self.world.install_id(d)
            stop = [c["task"] for c in all_cards(self.screens[d]) if c["timer"] == "stop"]
            yield ("append", d, REMOTE_LOG, self._line(d, [("r" + own, "run", None)]))
            yield ("read_pass", d)
            if stop:
                yield ("press", d, "start_timer", stop[0])
                yield ("advance", 121 * MINUTE)
                yield ("thirty", d)

    def _cold(self, d, how, wait, fails):
        """A start that finds no cache and cannot read the folder (1.9,
        1.10): the pass that rebuilds the cache comes later, and a cache
        transaction of it may fail."""
        own = self.world.install_id(d)
        folder = self.world.folder(d)
        if own is None or folder is None:
            return
        copy = own + ".sync-conflict-20261207-090000-ABCDEFG.log"
        stop = [c["task"] for c in all_cards(self.screens[d]) if c["timer"] == "stop"]
        if stop:                        # the last step of that pass will edit (6.3)
            yield ("append", d, REMOTE_LOG,
                   self._line(d, [(stop[0], "done", max(0, self.now(d) - MINUTE))]))
        yield ("fault", d, "delete_cache")
        if how == 0:
            yield ("fault", d, "available", False)
        elif how == 1:
            yield ("unreadable", d, None, own + ".log", 0)
        elif how == 2:
            yield ("append", d, copy, self._line(d, [(self._id("t"), "title", "Copy")], by=own))
            yield ("unreadable", d, None, copy, 0)
        else:
            yield ("fault", d, "gone")  # the folder itself is no longer there
        yield ("restart", d)
        if wait:
            yield ("thirty", d)
        yield ("fault", d, "back")
        yield ("fault", d, "available", True)
        yield ("unreadable", d, None, own + ".log", None)
        yield ("unreadable", d, None, copy, None)
        lines = sum(bytes(data).count(b"\n") for name, data in folder.files.items()
                    if name.endswith(".log"))
        after = (None, 0, 1, 2, lines, 1 + lines)[fails]
        if after is not None:
            yield ("fault", d, "fail_cache", 1, after)
        yield ("thirty", d)
        yield ("thirty", d)

    def _panel(self, d, how, n):
        """The day shown is over, and the panel of 5.4 is open."""
        yield from self._to_view(d, "day")
        screen = self.screens[d]
        if not screen.get("day"):
            return
        if not screen["day"]["line"]["tappable"]:
            yield from self._crowd(d, 0, 7, 3)
        yield ("press", d, "open_panel", self.panel_day(d))
        offers = self.screens[d].get("panel") or []
        offered = pick(offers, n)
        if how == 0 and n % 2 == 1 and offers:
            # The day total of a day no longer shown (5.3, 10.2): nothing.
            over = self.panel_day(d)
            yield ("press", d, "show_next_day")
            yield ("press", d, "open_panel", over)
        elif how == 0:
            yield ("press", d, "open_panel", self.panel_day(d))
        elif how == 1 and offered:
            yield ("press", d, "close_panel")
            yield ("press", d, "move_to_next_day", offered["task"])
        elif how == 2:
            others = [c["task"] for c in view_cards(self.screens[d])
                      if all(c["task"] != o["task"] for o in offers)]
            if others:
                yield ("press", d, "move_to_next_day", pick(others, n))
        elif how == 3:
            yield ("advance", DAY)
            yield ("thirty", d)
        elif how == 4:
            card = pick(view_cards(self.screens[d]), n)
            if card:
                yield ("press", d, "open_note", card["task"], False)
        else:                           # the day stops being over, and is over again
            for budget in ([1440] * 7, [30] * 7):
                yield ("append", d, REMOTE_LOG, self._line(d, [("settings", "budget", budget)]))
                yield ("read_pass", d)

    def _edge(self, d, end, back):
        """The first and the last day there is (10.2)."""
        clock = self.world.devices[d].clock
        was = clock.now()
        offset = clock.utc_offset_min * MINUTE
        yield ("jump", d, (0, END_OF_TIME + 12 * 60 * MINUTE)[end] - offset)
        yield ("press", d, "show_view", "day")
        yield ("press", d, "show_today")
        yield ("press", d, ("show_previous_day", "show_next_day")[end ^ back])
        yield ("press", d, ("show_previous_day", "show_next_day")[end])
        yield ("jump", d, was)

    def _odd(self, d, which, n):
        """Values at and past every limit of section 2, and of every JSON
        type, written elsewhere to the task in front (1.6); steps whose
        `pos` is such a value, next to a step with an ordinary one."""
        task = self._focus(d, n) or self._id("t")
        if which == 17:                 # `created` decides the order of the To-do list
            yield from self._to_view(d, "todo")
            cards = view_cards(self.screens[d])
            if cards:
                task = cards[-1]["task"]
        now = self.now(d)
        today = self.today(d)
        one, two = self._id("s"), self._id("s")

        def place(start, part):
            return [(task, "place", {"day": today, "part": part, "start": start, "at": now})]

        def pair(first, second):
            return [(one, "task", task), (one, "title", "one")] + first \
                + [(two, "task", task), (two, "title", "two")] + second

        table = (
            [(task, "len", Number("30.5"))], [(task, "kept", Number("30.5"))],
            [(task, "len", "30")], [(task, "len", True)], [(task, "len", 1441)],
            [(task, "len", -30)], [(task, "kept", 7)],
            [("settings", "budget", [Number("30.5")] * 7)],
            [("settings", "budget", [30, 60, 90, 120, 150, 180])],
            place(1440, 3), place(Number("570.5"), 1), place(-1, 1), place(570, 0),
            [(task, "title", "é" * 100 + "x")], [(task, "title", "é" * 200)],
            [(task, "prio", 4)], [(task, "prio", -1)], [(task, "created", LIMIT)],
            [(task, "done", LIMIT)], [(task, "deleted", "true")], [(task, "icon", "Task")],
            pair([], [(two, "pos", 0)]),
            pair([(one, "pos", LIMIT)], [(two, "pos", 0)]),
            pair([(one, "pos", Number("2.5"))], [(two, "pos", 1)]),
            pair([(one, "pos", True)], [(two, "pos", 0)]),
            pair([(one, "pos", 0)], [(two, "pos", -1)]),
            pair([(one, "pos", 10)], [(two, "pos", 9)]),
            pair([(one, "pos", 1), (one, "done", 1)], [(two, "pos", 2), (two, "deleted", "true")]),
            [(one, "task", task), (one, "title", "x "), (one, "pos", 1)],
            [(one, "task", None), (one, "title", "no task"), (one, "pos", 1)],
            [("s" + "z" * 16, "task", task), ("s" + "z" * 16, "title", "no step"),
             ("s" + "z" * 16, "pos", 1)],
            [(one, "task", task), (one, "pos", 7), (two, "task", task), (two, "title", "two"),
             (two, "pos", 1)],
            [(one, "task", task), (one, "title", "a" * 201), (one, "pos", 1)],
            [(one, "task", "t" + "9" * 16), (one, "title", "of no task"), (one, "pos", 1)],
            pair([(one, "pos", LIMIT - 1)], [(two, "pos", 5)]),
            # two tasks with one start: `at` decides, not the id (4.2)
            [(item, field, value) for k, item in enumerate((self._id("t"), self._id("t")))
             for field, value in (("created", now), ("title", "Same start %d" % k),
                                  ("place", {"day": today, "part": items.part_of(600), "start": 600,
                                             "at": now + 5 - 5 * k}))],
            # a step's icon (2.2, D-I-1): allowed, and values that are not (shown as `task`)
            pair([(one, "pos", 1), (one, "icon", "home")], [(two, "pos", 2), (two, "icon", "Home")]),
            pair([(one, "icon", 3)], [(two, "icon", "people"), (two, "done", True)]),
            # repeating tasks (2.1, 2.7): a rule written elsewhere, values that are none,
            # an occurrence's own lines, and an `occ` whose id is not its own
            [(task, "repeat", {"every": "day", "until": None})],
            [(task, "repeat", {"every": "weekday", "until": today})],
            [(task, "repeat", {"every": "year", "until": None})],
            [(task, "repeat", "week")],
            [(task, "repeat", {"every": "day", "until": None}),
             (items.occ_id(task, today), "occ", {"task": task, "day": today}),
             (items.occ_id(task, today), "done", now), (one, "task", task),
             (one, "title", "one"), (one, "pos", 1), (items.occ_id(task, today), one, True)],
            [(task, "repeat", {"every": "week", "until": None}),
             (self._id("t"), "occ", {"task": task, "day": today})],
        )
        yield ("append", d, REMOTE_LOG, self._line(d, table[which]))
        yield ("read_pass", d)
        if self.screens[d].get("task") and n % 4 == 1:
            yield ("field_changed", d, ("create_step", None), "After")
            yield ("field_enter", d, ("create_step", None))
        elif self.screens[d].get("task") and n % 4 == 3:
            yield from self._reorder(d, 0, n, 0)

    def _litter(self, d, n):
        """Files in the folder that are not logs (1.1) but hold a line;
        a log with a damaged line that then goes away (1.9)."""
        new = self._id("t")
        line = self._line(d, [(new, "created", self.now(d)), (new, "title", "From no log"),
                              (new, "place", {"day": self.today(d), "part": 0, "start": None,
                                              "at": self.now(d)})],
                          by="00000000000000dd")
        name = ("notes.txt", "00000000000000dd.log.tmp", "00000000000000DD.log",
                ".00000000000000dd.log", "00000000000000dd.log")[n]
        if n == 4:
            yield ("append", d, name, b"00000000 {damaged}\n" + line)
            yield ("read_pass", d)
            yield ("remove", d, name)
            yield ("fault", d, "delete_cache")
            yield ("restart", d)        # found missing at the start (1.9)
        else:
            yield ("append", d, name, line)
        yield ("read_pass", d)

    def _copy(self, d, n, how):
        """3.10 with something in its way: a log that cannot be read, or
        not to its end; a flush or an append in the new folder that
        fails; a file of the same name there."""
        path = PATHS[n]
        own = self.world.install_id(d) + ".log"
        source = self.world.folder(d)
        names = sorted(source.files) if source is not None else []
        name = REMOTE_LOG if REMOTE_LOG in names else own
        other = self._line(d, [(self._id("t"), "title", "Was there")])
        if how == 0:
            # its damaged lines were counted (1.9: only a read pass that
            # starts from an empty cache counts them, so the cache is
            # rebuilt first); the new folder's pass counts anew
            yield ("append", d, name, b"junk\njunk\n")
            yield ("fault", d, "delete_cache")
            yield ("restart", d)
            yield ("unreadable", d, None, name, 0)
        elif how == 1 and n % 2 == 0 and name == REMOTE_LOG:
            # 1.7: "A log's bytes from `pos` to its end are read before any
            # of its lines is applied": two new lines, the second cannot
            # be read, and a read pass applies neither.
            task = self._id("t")
            yield ("append", d, name, self._line(
                d, [(task, "created", self.now(d)), (task, "title", "Read in pieces"),
                    (task, "place", {"day": self.today(d), "part": 0, "start": None,
                                     "at": self.now(d)})])
                + self._line(d, [(task, "prio", 1)]))
            yield ("unreadable", d, None, name, len(source.files[name]) - 3)
            yield ("read_pass", d)
        elif how == 1:
            size = len(source.files.get(name, b"")) if source is not None else 0
            yield ("unreadable", d, None, name, max(1, size // 2))
        elif how == 2:
            yield ("fault_at", d, path, "fail_flush", 1)
        elif how == 3:
            yield ("fault_at", d, path, ("tear_append", "fail_append")[n % 2], (5, 1)[n % 2])
        elif how == 4:
            yield ("put", d, path, name, other)
            yield ("put", d, path, "%s.from-%d-0.log" % (name[:16], self.now(d)), b"")
        elif how == 5:
            yield ("put", d, path, name, other)
            yield ("unreadable", d, path, name, 0)
        else:
            long = own[:16] + ".sync-conflict-20261207-090000-ABCDEFG.log"
            yield ("append", d, long, self._line(d, [(self._id("t"), "title", "Conflict")],
                                                 by=own[:16]))
            yield ("put", d, path, long, other)
        yield from self._to_view(d, "settings")
        yield ("press", d, "change_folder_tapped")
        yield ("press", d, "change_folder", path)
        if how in (0, 1):
            yield ("unreadable", d, None, name, None)
        elif how == 5:
            yield ("unreadable", d, path, name, None)
        if how == 0:
            yield from self._to_view(d, "settings")

    # actions that had to wait (0.1)

    def _waited(self, d, what, n, between, dirty, text):
        """The user chooses a control, or makes input in a field, on the
        screen as it is; a read pass or another action runs first; then
        the chosen one is used, as the shell reports it (0.1, 0.7).
        `between`: 0 a change elsewhere to the item it is for, 1 a read
        pass that brings nothing, 2 the same choice made once before it
        (a second tap), 3 another action of the user that puts something
        else where the chosen control was (`_meantime`).  `dirty`: a field that
        edits an existing value is dirty first, so the commit of 0.7
        comes before the chosen action."""
        if "exit" in self.screens[d]:
            return
        if dirty and (yield from self._open(d, n)) is not None:
            yield ("field_changed", d, ("length", None), "%d" % (n + 41))
        chosen = yield from self._choose(d, what, n, text)
        if chosen is None:
            return
        op, writes = chosen
        if between == 0 and writes:
            yield ("append", d, REMOTE_LOG, self._line(d, writes))
            yield ("read_pass", d)
            if op[2] == "use_usual" and op[3] is not None:
                # The note is opened again, with the N of now (8.5); the
                # "Use N" that waited names the N of before (0.1).
                yield ("press", d, "close_note", op[3])
                yield ("press", d, "open_note", op[3], False)
        elif between == 1:
            yield ("read_pass", d)
        elif between == 2:
            yield op
        elif between == 3:
            yield self._meantime(d, op)
        yield op

    def _meantime(self, d, op):
        """Another task's timer started, another task's note or task view
        opened; else another view shown."""
        screen = self.screens[d]
        item = op[3] if len(op) > 3 else None
        others = [c for c in view_cards(screen) if c["task"] != item]
        if op[2] == "stop_timer":
            card = next((c for c in others if c["timer"] == "start"), None)
            if card is not None:
                return ("press", d, "start_timer", card["task"])
        if op[2] in ("use_usual", "keep_length", "close_note"):
            card = next((c for c in others if any(t["tappable"] for t in c["texts"])), None)
            if card is not None:
                return ("press", d, "open_note", card["task"], False)
        if op[2] == "open_task":
            return ("press", d, "show_view", "settings")
        if screen.get("task") and others:
            return ("press", d, "open_task", others[-1]["task"])
        return ("press", d, "show_view", ("todo", "day")[screen.get("view") == "todo"])

    def _choose(self, d, what, n, text):
        """The operation the user chooses now, and writes from elsewhere
        that make it stand for something else or take it away."""
        now = self.now(d)
        if what in (0, 1, 8):           # tick, un-tick, open a task view
            card = self._card(d, n, lambda c: c["ticked"] == (what == 1))
            if card is None:
                return None
            task = card["task"]
            name = ("tick", "untick", None, None, None, None, None, None, "open_task")[what]
            return ("press", d, name, task), [
                [(task, "done", now if what != 1 else None)],
                [(task, "deleted", True)], [(task, "title", items.entered_text(text) or "x")],
                [(task, "place", None)]][n % 4]
        if what == 2:                   # Undo
            offers = [(c["task"], "len") for c in all_cards(self.screens[d])
                      if c["len_undo"] is not None]
            screen = self.screens[d]
            offers += [(line["task"], "place") for line in moved_lines(screen)]
            offers += [(screen["deleted"]["task"], "deleted")] if screen.get("deleted") else []
            if not offers:
                task = yield from self._open(d, n)
                if task is None:
                    return None
                yield ("field_changed", d, ("length", None), "%d" % (n + 21))
                yield ("field_enter", d, ("length", None))
                offers = [(task, "len")]
            task, field = pick(offers, n)
            value = {"len": LENGTHS[n], "place": None, "deleted": False}[field]
            return self.undo_press(d, task, field), [(task, field, value)]
        if what == 3:                   # a step is dropped
            if (yield from self._open(d, n)) is None:
                return None
            for k in range(3):
                view = self.screens[d].get("task")
                if not view or len(view["steps"]) >= 3:
                    break
                yield ("field_changed", d, ("create_step", None), "Step %d" % k)
                yield ("field_enter", d, ("create_step", None))
            view = self.screens[d].get("task")
            if not view or not view["steps"]:
                return None
            step = pick(view["steps"], n)["step"]
            before = self._before([s for s in view["steps"] if s["step"] != step]
                                  or view["steps"], n // 2)
            gone = before if before is not None and n % 2 else step
            return ("press", d, "move_step", step, before), [(gone, "deleted", True)]
        if what == 4:                   # Stop
            if not any(c["timer"] == "stop" for c in all_cards(self.screens[d])):
                yield from self._start(d, n)
            op = self.stop_press(d)
            if op[-1] is None:
                return None
            return op, [[(op[-1], "done", now)], [("r" + REMOTE, "run",
                                                    {"task": op[-1], "start": now})]][n % 2]
        if what == 5:                   # "Use N", "Keep N'"
            noted = [c for c in view_cards(self.screens[d])
                     if any(t["tappable"] for t in c["texts"])]
            for _ in range(2 - len(noted) if n % 2 == 0 else 0):
                yield from self._usually_25(d)      # another note to open meanwhile
            yield from self._a_note(d)
            if not self.screens[d].get("note"):
                yield from self._usually_25(d)
                yield from self._a_note(d)
            op = self.note_press(d, ("use_usual", "keep_length")[n % 2])
            if op[3] is None:
                return None
            titles = [c["title"] for c in all_cards(self.screens[d]) if c["task"] == op[3]]
            if n % 4 == 0 and titles:
                # three newer samples of the task's key: another U (8.2)
                return op, self._samples(titles[0], (95, 100, 97))
            return op, [(op[3], "len", LENGTHS[n])]
        if what in (6, 7):              # input in the title or the length
            task = yield from self._open(d, n)
            view = self.screens[d].get("task")
            if task is None or not view:
                return None
            kind = ("title", "length")[what - 6]
            before = view[kind]["content"]
            # the length: characters all dropped, or digits
            content = text if what == 6 else (before + "x", before + "5", "")[n % 3]
            if what == 6 and n % 3 == 2:
                # the same text once 0.3 has cleaned it: no input (0.7)
                content = before.replace(" ", "\t")
            value = items.clean_title(items.entered_text(text)) or "Elsewhere" \
                if what == 6 else LENGTHS[n]
            return ("field_changed", d, (kind, task), content, before), \
                [(task, ("title", "len")[what - 6], value)]
        if what == 10:                  # close the task view
            task = yield from self._open(d, n)
            if task is None:
                return None
            return ("press", d, "close_task", task), \
                [[(task, "title", items.entered_text(text) or "x")], [(task, "deleted", True)]][n % 2]
        if what == 11:                  # close the note
            noted = [c for c in view_cards(self.screens[d])
                     if any(t["tappable"] for t in c["texts"])]
            for _ in range(2 - len(noted) if n % 2 == 0 else 0):
                yield from self._usually_25(d)      # another note to open meanwhile
            yield from self._a_note(d)
            if not self.screens[d].get("note"):
                yield from self._usually_25(d)
                yield from self._a_note(d)
            op = self.close_press(d, "close_note")
            if op[3] is None:
                return None
            return op, [(op[3], "len", LENGTHS[n])]
        if what == 12:                  # a task is dropped before a card (3.6)
            screen = self.screens[d]
            targets = [(day["day"], p, [c["task"] for c in part["cards"]])
                       for day in shown_days(screen) for p, part in enumerate(day["parts"])]
            if screen.get("todo"):
                targets.append((None, None, [c["task"] for group in screen["todo"]["groups"]
                                             for c in group["cards"]]))
            targets = [t for t in targets if t[2]]
            to = pick(targets, n)
            task = pick([t for _, _, cards in targets for t in cards], n // 2)
            if to is None or task is None:
                return None
            day, part, cards = to
            before = pick(cards, n // 4)
            gone = before if n % 2 else task
            op = ("press", d, "drop_on_todo", task, before) if day is None else \
                ("press", d, "drop_on_day", task, day, part, before)
            return op, [[(gone, "deleted", True)], [(gone, "place", None)]][n // 2 % 2]
        # what == 9: a control of the task view
        task = yield from self._open(d, n)
        if task is None:
            return None
        return ("press", d, "set_priority", task, 1 + n % 3), [(task, "deleted", True)]

    def _samples(self, title, minutes):
        """Writes of done tasks with this title, measured these minutes,
        newer than any sample before (8.2)."""
        now = max(len(minutes), self.now(0), self.now(1))
        writes = []
        for k, m in enumerate(minutes):
            done = self._id("t")
            end = now - k
            writes += [(done, "created", end), (done, "title", title), (done, "done", end),
                       (self._id("g"), "seg", {"task": done, "by": REMOTE, "end": end,
                                               "start": max(0, end - m * MINUTE)})]
        return writes

    # stopped edits and other faults

    def _behind(self, d, n):
        """1.12 step 2: the own log is changed behind the app."""
        own = self.world.install_id(d)
        task = pick(self.tasks, n) or self._id("t")
        if n % 4 == 3:                  # the own log is gone (1.7, 1.12)
            yield ("remove", d, own + ".log")
            yield ("read_pass", d)
            yield from self._create(d, 0, "After the log went")
            return
        yield ("append", d, own + ".log",
               self._line(d, [(task, "prio", n % 4)], ahead=0, by=own))

    def _limit(self, d, then=0):
        """1.12 step 3: a line with `c` = 2^53 - 1 and an `l` ahead of the
        clock.  `then`: a timer runs, and the pass that reads that line
        also reads a tick elsewhere, so the edit of 6.3 in its last step
        is refused."""
        if then:
            task = yield from self._new_task(d, 0, "Pinned while it runs")
            if task is not None:
                self.timed[d] = task
                yield ("press", d, "start_timer", task)
        self.made += 1
        yield ("append", d, PINNER_LOG,
               write_line(min(LIMIT - 1, self.now(d) + 1000 * DAY), LIMIT - 1, PINNER,
                          [("pinned", "by", self.made)]))
        if then:
            yield from self._rival(d, 0, 1, 0)
        else:
            yield ("read_pass", d)
        self.mending[d, "limit"] = LASTS

    def _heal(self, d):
        """That line is gone from the folder, and the cache with it."""
        self.mending.pop((d, "limit"), None)
        yield ("remove", d, PINNER_LOG)
        yield ("fault", d, "delete_cache")
        yield ("restart", d)            # found missing at the start (1.9)
        yield ("read_pass", d)

    def _fail_append(self, d, how):
        """1.12 step 5: the next append or flush fails.  A torn append
        writes 5 bytes on device 0; on device 1 it writes every byte it
        was given and still fails, so the line is all in the log, `\\n`
        included (1.12: "a step 5 failure with the whole line in the
        file"), and an append made in two calls shows."""
        tear = 5 if d == 0 else WHOLE
        yield ("fault", d) + (("fail_append", 1), ("fail_flush", 1), ("tear_append", tear))[how]

    def _fail_cache(self, d, good):
        """1.12 step 6, 1.9: a cache transaction fails."""
        yield ("fault", d, "fail_cache", 1, good)

    def _delete_cache(self, d, how):
        """1.9: the cache is deleted.  It is "found missing only when the
        app starts": for `how` 1 the running app first reads and edits
        on with the cache it has open; the restart then finds it missing
        and rebuilds it."""
        yield ("fault", d, "delete_cache")
        if how:
            yield ("read_pass", d)
            yield from self._create(d, 0, "While the cache is gone")
        yield ("restart", d)

    def _folder_off(self, d, how):
        yield ("fault", d) + (("available", False), ("read_only", True),
                              ("unreadable_own", True), ("gone",))[how]
        self.mending[d, "folder"] = LASTS

    def _folder_on(self, d):
        self.mending.pop((d, "folder"), None)
        yield ("fault", d, "available", True)
        yield ("fault", d, "read_only", False)
        yield ("fault", d, "unreadable_own", False)
        yield ("fault", d, "back")

    def _restart(self, d):
        yield ("restart", d)

    def _reinstall(self, d, n):
        yield ("reinstall", d, ("install id", "folder")[n])

    def _second(self, d):
        yield ("second", d)
