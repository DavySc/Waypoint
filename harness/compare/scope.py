"""A scope for the comparison (docs/PLAN.md D-M3-13, H13b).

The core of a milestone has only some of the app: M3 has no timer, no
undo, no panel, no note, no "Did you forget" question.  Layer 3 for that
milestone runs under a **scope**, which is four things:

(a) an operations filter: the presses and field events of later
    milestones are not made, on either side, and a step that makes only
    such operations is left out of the scope's vocabulary;
(b) a reference with the features of later milestones switched off
    (`Scope.app`), so that what it shows and writes is what the core of
    that milestone can show and write;
(c) a projection, applied to what each side shows: the parts of the
    screen later milestones own are dropped;
(d) texts compared up to their first U+0000, as a C string reaches the
    shell.

`record`, `check` and `compare` of compare.py, `generate`, and
`measure.Corpus` take a scope; none given, nothing is left out.  Each
later milestone widens the scope; at M6 it is the whole comparison.
"""

import functools
import re

from harness.compare.steps import VOCABULARY


class Scope:
    def __init__(self, name, presses, fields, steps, app_off, drop, card_drop,
                 rules, plant_files, card_notes=False):
        self.name = name
        self.rules = frozenset(rules)           # the rules of the milestone (SPEC.md)
        self.plant_files = frozenset(plant_files)   # test files whose plants are of its rules
        self.presses = frozenset(presses)       # controls that are not pressed
        self.fields = frozenset(fields)         # kinds of field with no events
        self.left_out = frozenset(steps)        # steps that make only such operations
        self._app_off = app_off
        self.drop = tuple(drop)                 # paths of the screen: ("day", "line")
        self.card_drop = tuple(card_drop)       # keys of every card
        # The note of 8.4 among a card's texts: the core shows it from M6 on
        # (pulled forward), a scope of an earlier milestone drops it.
        self.card_notes = card_notes
        self.vocabulary = {k: v for k, v in VOCABULARY.items() if k not in self.left_out}
        self.kinds = tuple(k for k, (weight, _) in self.vocabulary.items()
                           for _ in range(weight))
        assert self.left_out <= set(VOCABULARY)

    # (a) the operations
    def allows(self, op):
        """False for an operation of a later milestone."""
        if op[0] == "press":
            return op[2] not in self.presses
        if op[0] in ("field_changed", "field_enter"):
            return op[2][0] not in self.fields
        return True

    # (b) the reference
    def app(self, new_app):
        """`new_app` (the reference or a plant) with the features of
        later milestones off."""
        return self._app_off(new_app)

    def has_plant(self, name, cls):
        """True when a planted bug (plants.everything()) is on the rules
        of this scope: a plant of `compare.py` whose docstring names one
        of them before its first colon ("3.8, 0.7: ..."), or any plant of a
        test file written for them."""
        module = name.split(".")[0]
        if module == "compare":
            named = re.findall(r"\b\d+\.\d+\b", (cls.__doc__ or "").split(":")[0])
            return bool(self.rules.intersection(named))
        return module in self.plant_files

    # (c) and (d) what is compared
    def project(self, screen):
        """A copy of a screen (or of the second process's, which may be
        None) as the scope compares it: the parts of later milestones
        dropped, every text cut at its first U+0000."""
        if screen is None:
            return None
        screen = _cut(screen)
        if "exit" in screen:
            return screen
        for path in self.drop:
            holders = [screen]
            for key in path[:-1]:
                # A path through "day" is also one through each of "next_days" (10.2).
                if key == "day" and isinstance(screen.get("next_days"), list):
                    holders = [screen.get("day")] + screen["next_days"]
                    continue
                holders = [h.get(key) if isinstance(h, dict) else None for h in holders]
            for holder in holders:
                if isinstance(holder, dict):
                    holder.pop(path[-1], None)
        for card in _cards(screen):
            # A card that is not a card (None, from a plant or a core) is
            # compared as it is: it is not the scope's to hide.
            if isinstance(card, dict):
                for key in self.card_drop:
                    card.pop(key, None)
                if self.card_notes and isinstance(card.get("texts"), list):
                    card["texts"] = [t for t in card["texts"] if not _a_note(t)]
        return screen

    def observe(self, observation):
        """(screen, second, files) of World.observe, projected."""
        screen, second, files = observation
        return self.project(screen), self.project(second), files


def _cut(value):
    """Every text of plain data up to its first U+0000."""
    if isinstance(value, str):
        return value.split("\x00", 1)[0]
    if isinstance(value, dict):
        return {k: _cut(v) for k, v in value.items()}
    if isinstance(value, list):
        return [_cut(v) for v in value]
    if isinstance(value, tuple):
        return tuple(_cut(v) for v in value)
    return value


def _a_note(text):
    """A text of 10.7 that is the note of 8.4: "guess" in grey or a tappable
    "usually N".  No other text of a card is tappable, and the other texts
    are plain or (on the running card) amber."""
    return isinstance(text, dict) and (text.get("tappable") is True or (
        text.get("colour") == "grey" and text.get("text") == "guess"))


def _cards(screen):
    days = [screen.get("day") or {}] + list(screen.get("next_days") or [])
    for day in days:
        for part in (day.get("parts") if isinstance(day, dict) else None) or []:
            yield from part["cards"]
    for group in (screen.get("todo") or {}).get("groups") or []:
        yield from group["cards"]
    if screen.get("task") and screen["task"]["card"] is not None:
        yield screen["task"]["card"]
    glance = screen.get("glance")
    if isinstance(glance, dict):
        for day in glance.get("days") or []:
            for each in (day.get("cards") if isinstance(day, dict) else None) or []:
                if isinstance(each, dict):
                    yield each.get("card")
        if glance.get("running") is not None:
            yield glance["running"]


@functools.lru_cache(maxsize=None)
def _m3_app(new_app):
    class WithoutLaterFeatures(new_app):
        """The features of M4 to M6 off (D-M3-13)."""
        def note(self, task):
            return None

        def took_text(self, task):
            return None

        def running_card(self):
            return None

        def timer_control(self, task):
            return None

        def timer_display(self, task):
            return None

        def offers(self, day):
            return []

        def question(self):
            return False

        # D-M3-10: no timer rule in M3.  No M3 press starts a timer, but a
        # line from another device (remote, golden) can hold this install's
        # `run` record; the reference must not end it (3.4, 3.5, 6.2).
        def _timer_rule(self, task, now):
            return []

        def end_after_read_pass(self, now):
            return None

        def own_run(self):              # no timer: no question time in next_change
            return None
    WithoutLaterFeatures.__name__ = new_app.__name__
    return WithoutLaterFeatures


# The steps of the glance and the next task (docs/PLAN.md D-E-10): their
# presses are of M3 (tick) and M5 (Start, Stop), but they press controls of
# the glance, which the M3 and M4 scopes project away; left out of those two
# vocabularies, so that their corpora (and hints) stay what they were.
GLANCE_STEPS = ("glance_tick", "start_next")

M3 = Scope(
    "m3",
    presses=("move_to_next_day", "start_timer", "stop_timer", "still_working", "stop_now",
             "save_minutes_spent", "undo", "use_usual", "keep_length", "open_panel",
             "close_panel", "open_note", "close_note", "add_suggestion",
             "take_back_suggestion", "show_other_suggestions"),
    fields=("minutes_spent",),
    steps=("minutes", "open_panel", "close_panel", "open_note", "close_note", "move",
           "start", "stop", "still", "stop_now", "save", "undo", "use", "keep")
    + GLANCE_STEPS,
    app_off=_m3_app,
    drop=(("day", "line"), ("day", "moved"), ("todo", "moved"), ("todo", "suggested"),
          ("deleted",), ("panel",), ("panel_day",), ("note",), ("question",),
          ("glance",), ("day", "next")),
    card_drop=("timer", "timer_display", "len_undo", "len_undo_stamp"),
    # 0.7, 2.1-2.6, 3.1-3.9, 4.1-4.4, 10.2: the rules of M3 (docs/PLAN.md, gate after wave 5)
    # and 2.7, 3.13 (repeating tasks, docs/PLAN.md D-R-14)
    rules=["0.7", "10.2"] + ["2.%d" % i for i in range(1, 8)]
    + ["3.%d" % i for i in range(1, 10)] + ["3.13"] + ["4.%d" % i for i in range(1, 5)],
    plant_files=("test_fields", "test_views", "test_screen", "test_lists", "test_steps",
                 "test_tasks", "test_values", "test_hand_order", "test_card_steps",
                 "test_step_icons", "test_repeat", "test_usual_length"),
    card_notes=True,
)


@functools.lru_cache(maxsize=None)
def _m4_app(new_app):
    class WithoutLaterFeatures(new_app):
        """The features of M5 and M6 off (docs/PLAN.md H13c): the timer,
        the note and the question.  The offers of 5.3 stay, and with them
        this install's run (2.4, D-M4-2): the core reads it in M4 so that
        the task of a run that a line from another device gave this
        install is not offered; nowhere else does M4 ask for it."""
        _offering = False

        def note(self, task):
            return None

        def took_text(self, task):
            return None

        def running_card(self):
            return None

        def timer_control(self, task):
            return None

        def timer_display(self, task):
            return None

        def question(self):
            return False

        def _timer_rule(self, task, now):
            return []

        def end_after_read_pass(self, now):
            return None

        def own_run(self):              # no timer: no question time in next_change
            return super().own_run() if self._offering else None

        def offers(self, day):
            self._offering = True
            try:
                return super().offers(day)
            finally:
                self._offering = False
    WithoutLaterFeatures.__name__ = new_app.__name__
    return WithoutLaterFeatures


# The operations M4 adds to M3: Move (5.6) and its panel, and Undo (7.3).
_M4_PRESSES = ("move_to_next_day", "undo", "open_panel", "close_panel")
_M4_STEPS = ("open_panel", "close_panel", "move", "undo")

M4 = Scope(
    "m4",
    presses=tuple(p for p in M3.presses if p not in _M4_PRESSES),
    fields=("minutes_spent",),
    steps=tuple(k for k in M3.left_out if k not in _M4_STEPS),
    app_off=_m4_app,
    drop=(("note",), ("question",), ("todo", "suggested"), ("glance",), ("day", "next")),
    card_drop=("timer", "timer_display"),
    # The rules of M3, and 5.1-5.6, 7.1-7.5, 9.1 (docs/PLAN.md "M4 decomposition")
    rules=sorted(M3.rules) + ["5.%d" % i for i in range(1, 7)]
    + ["7.%d" % i for i in range(1, 6)] + ["9.1"],
    plant_files=M3.plant_files,
    card_notes=True,
)


@functools.lru_cache(maxsize=None)
def _m5_app(new_app):
    class WithoutLaterFeatures(new_app):
        """The note of M6 off (docs/PLAN.md H13d).  The timer, its rule in
        a tick and a delete, 6.3 after a read pass, the question and "took"
        are the reference's own."""
        def note(self, task):
            return None
    WithoutLaterFeatures.__name__ = new_app.__name__
    return WithoutLaterFeatures


# The operations M5 adds to M4: the timer (6.1, 6.2) and the question (6.5).
_M5_PRESSES = ("start_timer", "stop_timer", "still_working", "stop_now", "save_minutes_spent")
_M5_STEPS = ("minutes", "start", "stop", "still", "stop_now", "save") + GLANCE_STEPS

M5 = Scope(
    "m5",
    presses=tuple(p for p in M4.presses if p not in _M5_PRESSES),
    fields=(),
    steps=tuple(k for k in M4.left_out if k not in _M5_STEPS),
    app_off=_m5_app,
    drop=(("note",), ("todo", "suggested")),
    card_drop=(),
    # The rules of M4, and 6.1-6.5, 10.3-10.5 (docs/PLAN.md "M5 decomposition"), and
    # the glance and the next task, 10.8 and 10.10 (docs/PLAN.md D-E-10)
    rules=sorted(M4.rules) + ["6.%d" % i for i in range(1, 6)]
    + ["10.3", "10.4", "10.5", "10.8", "10.10"],
    plant_files=tuple(M4.plant_files) + ("test_timer_on_folder", "test_glance_next"),
    card_notes=True,
)


# Plants on the rules of M3 (`Scope.has_plant`) that the scope's corpus does
# not tell from the reference, and why: each differs only in a part of the
# app that a later milestone owns, which the scope leaves out (D-M3-13).
# test_compare.py holds the list to account: a plant that is not on it must
# be found within measure.BUDGET sequences, one on it must still be missed.
_QUESTION = ("differs only in the question of 6.5 (its text, its field, its Save, Stop now "
             "and Still working, the snooze): the timer is M4, so no timer runs, the "
             "question is projected away and `minutes_spent` has no events")
_UNDO = ("differs only in what an Undo slot holds or in the moved, deleted and "
         "\"Changed from\" lines of 7.5: Undo and the controls that fill a slot are M4, "
         "and the lines are projected away")
_PANEL = ("differs only in the panel of 5.3-5.5, in the day line (5.2) that opens it, or in "
          "Move to next day: M4, left out of the operations and projected away")
_NOTE = ("differs only in a note (8.5, 10.2) or in what it offers (Use, Keep, the usual "
         "length, 'took' texts): M5, the note is projected away and its controls are not pressed")
_TIMER = ("differs only in the timer (6.1-6.2, 10.3, 10.4): M4, no timer runs, and the "
          "control and display of a card are projected away")
_TIMER_RULE = ("differs only in the timer rule of 3.4 and 3.5 (ending the own running timer): "
               "D-M3-10 leaves it out of M3, the scope's reference has no timer rule "
               "(`_timer_rule` gives no writes), and no M3 step starts a timer")
_SUGGESTED = ("differs only in the suggested tasks of 4.5 (which candidates the To-do list "
              "offers): they came after M4, their controls are not pressed and the "
              "suggestions are projected away; the whole comparison finds it")
_GLANCE_TICK = ("reachable, rare (not within the first 1000 sequences of the scope's corpus "
                "since the glance, docs/PLAN.md D-E-4): a step's tick taken on a folded card "
                "of a day after the next, where the glance does not show the step either; "
                "the whole comparison and test_card_steps.py find it")
KNOWN_MISSES = {
    "compare.EnterSavesTheMinutesSpent": _QUESTION,
    "test_fields.EnterInTheMinutesFieldIsNoAction": _QUESTION,
    "test_fields.EnterSavesMinutesSpent": _QUESTION,
    "test_fields.MinutesSpentDroppedWhenTheEditStops": _QUESTION,
    "test_fields.MinutesSpentKeptAfterARefusedSave": _QUESTION,
    "test_fields.MinutesSpentKeptAfterTheQuestion": _QUESTION,
    "test_fields.QuestionShownInFolderUnavailableMode": _QUESTION,
    "test_fields.SaveAcceptsMoreThanElapsed": _QUESTION,
    "test_lists.LenLineInPlainMinutes": _QUESTION,
    "test_lists.LenLineZeroAsMinutes": _QUESTION,
    "test_screen.QuestionInOtherWords": _QUESTION,
    "test_screen.QuestionWithoutItsField": _QUESTION,
    "test_views.NextChangeIgnoresTheSnooze": _QUESTION,
    "test_views.StopNowWithoutTheQuestion": _QUESTION,
    "test_fields.UndoAfterTheCommitWhateverItOffers": _UNDO,
    "test_fields.UndoNeverAfterACommit": _UNDO,
    "test_lists.DeletedLineByTheGreatestId": _UNDO,
    "test_lists.DeletedLineLowercase": _UNDO,
    "test_lists.DeletedLineNotForAnUntitledTask": _UNDO,
    "test_lists.DeletedLineOnlyForAVisibleTask": _UNDO,
    "test_lists.DeletedLineOnlyWhenTheNewestIsOnOffer": _UNDO,
    "test_lists.DeletedLineWhileTheSlotIsFull": _UNDO,
    "test_lists.DeletedLineWithTheRawTitle": _UNDO,
    "test_lists.DeletedLineWithoutUndo": _UNDO,
    "test_lists.LenLineShowsTheNewLength": _UNDO,
    "test_lists.LenLineWhileTheSlotIsFull": _UNDO,
    "test_lists.LenLineWithoutUndo": _UNDO,
    "test_lists.MovedLineByTheGreatestId": _UNDO,
    "test_lists.MovedLineForAHiddenTask": _UNDO,
    "test_lists.MovedLineKeepsTheOldTitle": _UNDO,
    "test_lists.MovedLineNamesTheDayLeft": _UNDO,
    "test_lists.MovedLineNotOnTheTodoList": _UNDO,
    "test_lists.MovedLineOnEveryList": _UNDO,
    "test_lists.MovedLineOnTheNewDay": _UNDO,
    "test_lists.MovedLineShowsTheOldestOffer": _UNDO,
    "test_lists.MovedLineTodoLowercase": _UNDO,
    "test_lists.MovedLineTodoOneWord": _UNDO,
    "test_lists.MovedLineWithoutUndo": _UNDO,
    "test_screen.DeletedLineOnlyInTheDay": _UNDO,
    "test_screen.NoDeletedLine": _UNDO,
    "test_screen.NoMovedLine": _UNDO,
    "test_screen.TaskViewWithoutTheLenUndo": _UNDO,
    "test_views.DeletedLineOnlyInTheDayView": _UNDO,
    "test_views.MovedLineOfTheDayInTheTodoView": _UNDO,
    "test_views.NoMovedLineInTheTodoView": _UNDO,
    "test_views.UndoOfALineThatIsNotShown": _UNDO,
    "compare.OpeningATaskViewKeepsThePanel": _PANEL,
    "test_screen.DayLineNeverAmber": _PANEL,
    "test_screen.EveryOfferPrimary": _PANEL,
    "test_screen.NoOfferPrimary": _PANEL,
    "test_screen.PanelInReverse": _PANEL,
    "test_screen.PanelLinesAllPlain": _PANEL,
    "test_views.AnotherDayKeepsThePanel": _PANEL,
    "test_views.ClosePanelKeepsIt": _PANEL,
    "test_views.DayTotalNeverTappable": _PANEL,
    "test_views.DayTotalTappableWheneverOver": _PANEL,
    "test_views.MoveInFolderUnavailableMode": _PANEL,
    "test_views.MoveOfATaskThatIsNotOffered": _PANEL,
    "test_views.MoveWithoutThePanel": _PANEL,
    "test_views.OpeningANoteKeepsThePanel": _PANEL,
    "test_views.OpeningATaskViewKeepsThePanel": _PANEL,
    "test_views.OpeningThePanelKeepsTheTaskView": _PANEL,
    "test_views.PanelClosesWhenAnOfferChanges": _PANEL,
    "test_views.PanelOpensWheneverTheDayIsOver": _PANEL,
    "test_views.PanelOpensWithoutAnOffer": _PANEL,
    "test_views.PanelStaysOpenOverMidnight": _PANEL,
    "test_views.PanelStaysOpenWithoutAnOffer": _PANEL,
    "test_views.TheDayTotalClosesAnOpenPanel": _PANEL,
    "compare.ANoteTappedOnACardKeepsTheTaskView": _NOTE,
    "test_screen.KeepShowsTheUsualLength": _NOTE,
    "test_screen.NoTookText": _NOTE,
    "test_screen.NoteNotTappable": _NOTE,
    "test_screen.NoteOnTheRunningCard": _NOTE,
    "test_screen.NoteWithItsLeadingDot": _NOTE,
    "test_screen.StepTextBeforeTheNote": _NOTE,
    "test_screen.UseShowsTheLengthOfTheTask": _NOTE,
    "test_views.ANoteInTheTaskViewClosesIt": _NOTE,
    "test_views.ANoteOnTheCardOfTheOpenTaskKeepsItsTaskView": _NOTE,
    "test_views.ANoteStaysWhenTheAppClosesItsTaskView": _NOTE,
    "test_views.AnotherDayKeepsTheNote": _NOTE,
    "test_views.AnotherViewKeepsTheNote": _NOTE,
    "test_views.CloseNoteKeepsIt": _NOTE,
    "test_views.CloseOfAnyNote": _NOTE,
    "test_views.ClosingANoteClosesTheTaskView": _NOTE,
    "test_views.ClosingTheTaskViewKeepsItsNote": _NOTE,
    "test_views.OnlyTheNoteOfTheTaskViewClosesWithTheView": _NOTE,
    "test_views.TheOpenNoteClosesWhenTappedOnTheCard": _NOTE,
    "test_views.UseOfAnyN": _NOTE,
    "compare.DeleteLeavesTheTimerRunning": _TIMER_RULE,
    "compare.TickLeavesTheTimerRunning": _TIMER_RULE,
    "test_screen.NoTextOnARunningCardWithoutLength": _TIMER,
    "test_screen.RunningTextAlwaysAmber": _TIMER,
    "test_screen.RunningTextNeverAmber": _TIMER,
    "test_screen.TimerControlOnADoneCard": _TIMER,
    "test_screen.TimerDisplayOnEveryCard": _TIMER,
    "test_views.NoTimerControlInTheTaskView": _TIMER,
    "test_views.StartOnACardThatIsNotShown": _TIMER,
    "test_views.StopOfAnyRunningCard": _TIMER,
    "test_views.StopWithoutTheRunningCard": _TIMER,
    "test_fields.MinutesSpentTypedWithoutTheQuestion": _QUESTION,
    "test_fields.MinutesSpentIsATextField": _QUESTION,
    "test_fields.MinutesSpentCommittedByOtherActions": _QUESTION,
    "test_screen.QuestionOnlyInTheDayView": _QUESTION,
    "test_views.StillWorkingWithoutTheQuestion": _QUESTION,
    "test_lists.LenLineWithAHyphen": _UNDO,
    "test_lists.LenLineWhileTheValueIsTheSame": _UNDO,
    "test_lists.MovedLineNamesTheDate": _UNDO,
    "test_lists.MovedLineWithQuotes": _UNDO,
    "test_lists.DeletedLineShowsTheOldest": _UNDO,
    "test_lists.MovedLineWhileTheSlotIsFull": _UNDO,
    "test_lists.DeletedLineWithTheTitleAtTheDelete": _UNDO,
    "test_screen.NoLenUndoOnTheCard": _UNDO,
    "test_views.UndoOfAnyStamp": _UNDO,
    "test_views.MovedLineOnEveryDay": _UNDO,
    "test_views.DeletedUndoOnlyInTheDayView": _UNDO,
    "test_views.UndoLinesHiddenInFolderUnavailableMode": _UNDO,
    "test_screen.TextsAsObjects": _PANEL,
    "test_screen.PanelLinesAllAmber": _PANEL,
    "test_screen.PanelWithoutTheLength": _PANEL,
    "test_screen.DayLineNotTappable": _PANEL,
    "test_views.AnotherViewKeepsThePanel": _PANEL,
    "test_views.PanelOpensAgainByItself": _PANEL,
    "test_views.PanelInEveryView": _PANEL,
    "test_views.OffersOnADayInThePast": _PANEL,
    "compare.GoingToAnotherDayKeepsTheNote": _NOTE,
    "test_screen.NoteInPlainColour": _NOTE,
    "test_screen.TookAsASeparateText": _NOTE,
    "test_screen.NoteWithoutItsTask": _NOTE,
    "test_values.KeptWithAFraction": _NOTE,
    "test_views.OpeningATaskViewKeepsTheNote": _NOTE,
    "test_views.TheOpenCardClosesTheNote": _NOTE,
    "test_views.OpeningThePanelKeepsTheNote": _NOTE,
    "test_views.ANoteOnACardKeepsTheTaskView": _NOTE,
    "test_views.TheOpenNoteClosesWhenTappedAgain": _NOTE,
    "test_views.NoteTapOfAnyNote": _NOTE,
    # The design views (docs/PLAN.md D-V-1, D-V-3): the panel of a day
    # among three, Move from it, and the moved lines of each day.
    # The hand order (docs/PLAN.md D-O-5, D-O-7): the moved lines of a drop.
    "test_hand_order.UndoOfPlaceAlsoResetsPos": _UNDO,
    "test_hand_order.PosThenId":
        "reachable, rare (not within the first 1000 sequences of the M3 corpus): two tasks "
        "of one list with the same `pos` (written elsewhere, or kept through 3.3 or 3.7) "
        "whose old key and id order differ; the whole comparison and "
        "test_hand_order.py find it",
    "test_fields.NothingClosesBetweenTheCommitAndTheAction":
        "reachable, rare (not within the first 4000 sequences of the M3 corpus since the "
        "hand order changed it): a commit before Delete that a refresh would have "
        "followed by closing the task view; the whole comparison finds it",
    # Steps on cards (docs/PLAN.md D-S-5) changed the corpus.
    "test_card_steps.FoldForgottenWithoutSteps":
        "reachable, rare (not within the first 1000 sequences of the M3 corpus): an "
        "unfolded card whose last visible step goes and then a new one comes; the whole "
        "comparison and test_card_steps.py find it",
    # Repeating tasks (docs/PLAN.md D-R-14): the `len` offer of a series on each card.
    "test_repeat.LenUndoOnFirstOnly": _UNDO,
    # Three plants the whole comparison now finds (plants.py), so plants of this scope:
    "test_fields.SaveWithoutTheCommitBefore": _QUESTION,
    "test_lists.LenLineForAHiddenTask": _UNDO,
    "test_lists.LenLineForADeletedTaskOnly": _UNDO,
    # The delete control of a To-do card (10.7, #63) with the steps of PR 57:
    # the whole comparison finds this one now (sequence 479), so it is a
    # plant of the scopes too.
    "test_views.DeleteOnAListedTaskNotShown":
        "reachable, rare (not within the first 1000 sequences of the M3 corpus): a delete "
        "pressed for a task of the To-do list while Settings is shown, where the list and "
        "its delete control are not (10.7); the whole comparison and test_views.py find it",
    "test_views.PanelOfTheFirstDayOnly": _PANEL,
    "test_views.PanelOfAnyDay": _PANEL,
    "test_views.MoveFromTheFirstDay": _PANEL,
    "test_views.MovedLineOnlyOnTheFirstDay": _UNDO,
    "test_views.NoMovedLineOfTheTodoListBesideTheDay": _UNDO,
    "test_screen.LengthTextOnTheRunningCard": _TIMER,
    "test_screen.TaskViewWithoutTheTimer": _TIMER,
    # Suggested tasks with repeating tasks (docs/PLAN.md D-R-17): the next step
    # of an occurrence as a candidate.
    "test_repeat.NextStepByTheSeriesSteps": _SUGGESTED,
    # Repeating tasks with the timer (docs/PLAN.md D-R-18): no timer runs
    # before M5.
    "test_repeat.TimerGoesOnOnTheSeries": _TIMER_RULE,
    "test_repeat.TimerOnTheSeries": _TIMER,
    # The glance, the next task and the usual length (docs/PLAN.md D-E-11):
    # two plants the whole comparison finds again count under the scopes, the
    # note of a task with no length is M6, and a step's tick on a folded card
    # is now taken from the glance for a task of today or the next day.
    "test_views.ANoteOfAnyTaskInTheTaskView": _NOTE,
    "test_usual_length.NoNoteWithoutALength": _NOTE,
    "test_usual_length.GuessWithoutALength": _NOTE,
    "test_usual_length.KeepZeroMinutes": _NOTE,
    "test_card_steps.TickOnAFoldedCard": _GLANCE_TICK,
}


# Under the M4 scope the panel, Move, Undo and the lines of 7.5 are
# compared, so the misses of M3 for those reasons must be found; the
# timer, the note and the question are still left out.
# Two plants of M3's _QUESTION list differ in the "Changed from" line of
# 7.5 as well, and are found under M4.
_M4_FOUND = ("test_lists.LenLineInPlainMinutes", "test_lists.LenLineZeroAsMinutes")
_PLAIN = ("differs only in the Python type of a part of the screen (a dict subclass "
          "equal to the plain dict): every scope's projection copies the screen into "
          "plain data, as screen_from_c gives the core's; the whole comparison finds it")
M4_KNOWN_MISSES = dict(
    {name: why for name, why in KNOWN_MISSES.items()
     if why in (_QUESTION, _NOTE, _TIMER, _TIMER_RULE, _SUGGESTED) and name not in _M4_FOUND},
    **{
        "test_views.OpeningANoteKeepsThePanel": _NOTE,
        "test_screen.TextsAsObjects": _PLAIN,
        "test_hand_order.PosThenId":
            "reachable, rare (not within the first 1000 sequences of the M4 corpus since "
            "repeating tasks merged with PR 77 changed it): two tasks of one list with the "
            "same `pos` whose old key and id order differ; the whole comparison and "
            "test_hand_order.py find it",
        # Repeating tasks with the To-do groups (#56) and the notes on the core
        # (#62) in one corpus (docs/PLAN.md "Repeating tasks", Progress): two
        # plants the M4 corpus found (sequences 395 and 106) it no longer finds
        # within 1000.
        "test_fields.InputTestedBeforeCleaning":
            "reachable, rare (not within the first 1000 sequences of the M4 corpus since "
            "repeating tasks changed it): input that differs from the field's content "
            "only by what 0.3 cleans away; the M3 scope, the whole comparison and "
            "test_fields.py find it",
        "test_fields.NothingClosesBetweenTheCommitAndTheAction":
            "reachable, rare (not within the first 1000 sequences of the M4 corpus since "
            "repeating tasks changed it): a commit before Delete that a refresh would have "
            "followed by closing the task view; the whole comparison and test_fields.py "
            "find it",
        # Step icons (docs/PLAN.md D-I-5) changed the corpus: two plants the M4
        # corpus found it no longer finds within 1000 sequences.
        "test_views.MoveFromTheFirstDay":
            "reachable, rare (not within the first 1000 sequences of the M4 corpus since "
            "step icons changed it): Move to next day from the panel of a day shown other "
            "than the first; the whole comparison and test_views.py find it",
        "test_views.DeleteOnTheCard":
            "reachable, rare (not within the first 1000 sequences of the M4 corpus since "
            "step icons changed it): Delete pressed for a card of the view whose task view "
            "is not open (a press that waited while its task view closed); the whole "
            "comparison and test_views.py find it",
        "test_views.DeleteOnlyInTheTaskView":
            "reachable, rare (not within the first 1000 sequences of the M4 corpus; "
            "sequence 1972 finds it): the delete of a To-do card with no task view open "
            "(10.7); the whole comparison and the M3 scope find it, and test_views.py",
        # As under M3: found by the whole comparison since the steps of PR 57
        # (sequence 479), so a plant of the scope, which its corpus does not find.
        "test_views.DeleteOnAListedTaskNotShown":
            "reachable, rare (not within the first 1000 sequences of the M4 corpus): a delete "
            "pressed for a task of the To-do list while Settings is shown, where the list and "
            "its delete control are not (10.7); the whole comparison and test_views.py find it",
        "test_card_steps.TickOnAFoldedCard": _GLANCE_TICK,
    })


# Under the M5 scope the timer, its rule, the question and "took" are
# compared: every miss of M4 for those reasons is found (measure.py --scope
# m5), and so are compare.TheRunningTaskIsOffered and
# test_views.DeleteOnlyInTheTaskView.  What stays is the note (M6) and
# plants the M5 corpus reaches only after its first 1000 sequences.
_M5_NOTE = ("differs only in a note (8.4-8.6, 10.2) or in what it offers (Use, Keep, the "
            "usual length): M6; the scope's reference has no note, the note is projected "
            "away and its controls are not pressed")
_M5_NOTE_PLANTS = (
    "compare.ANoteTappedOnACardKeepsTheTaskView", "compare.GoingToAnotherDayKeepsTheNote",
    "compare.NoteShownOnTheRunningCard",
    "test_screen.KeepShowsTheUsualLength", "test_screen.NoteInPlainColour",
    "test_screen.NoteNotTappable", "test_screen.NoteOnTheRunningCard",
    "test_screen.NoteWithItsLeadingDot", "test_screen.NoteWithoutItsTask",
    "test_screen.StepTextBeforeTheNote", "test_screen.UseShowsTheLengthOfTheTask",
    "test_values.KeptWithAFraction",
    "test_views.ANoteInTheTaskViewClosesIt", "test_views.ANoteOnACardKeepsTheTaskView",
    "test_views.ANoteOnTheCardOfTheOpenTaskKeepsItsTaskView",
    "test_views.ANoteStaysWhenTheAppClosesItsTaskView", "test_views.AnotherDayKeepsTheNote",
    "test_views.AnotherViewKeepsTheNote", "test_views.CloseNoteKeepsIt",
    "test_views.CloseOfAnyNote", "test_views.ClosingANoteClosesTheTaskView",
    "test_views.ClosingTheTaskViewKeepsItsNote", "test_views.NoteTapOfAnyNote",
    "test_views.OnlyTheNoteOfTheTaskViewClosesWithTheView",
    "test_views.OpeningANoteKeepsThePanel", "test_views.OpeningATaskViewKeepsTheNote",
    "test_views.OpeningThePanelKeepsTheNote", "test_views.TheOpenCardClosesTheNote",
    "test_views.TheOpenNoteClosesWhenTappedAgain",
    "test_views.TheOpenNoteClosesWhenTappedOnTheCard", "test_views.UseOfAnyN",
    "test_views.ANoteOfAnyTaskInTheTaskView", "test_usual_length.NoNoteWithoutALength",
    "test_usual_length.GuessWithoutALength", "test_usual_length.KeepZeroMinutes")
M5_KNOWN_MISSES = dict(
    {name: _M5_NOTE for name in _M5_NOTE_PLANTS},
    **{
        "test_screen.TextsAsObjects": _PLAIN,
        "test_fields.NothingClosesBetweenTheCommitAndTheAction":
            "reachable, rare (not within the first 1000 sequences of the M5 corpus; "
            "sequence 1573 finds it): a dirty field that stays open between its commit "
            "and the action (0.7); the whole comparison and the M4 scope find it, and "
            "test_fields.py",
        # test_hand_order.PosOrdersTasksWithAStart was here; the whole comparison
        # misses it too (plants.KNOWN_MISSES), so it is no plant of the scope.
        # The glance steps (docs/PLAN.md D-E-11) changed the M5 corpus.
        "test_card_steps.TickOnAFoldedCard": _GLANCE_TICK,
        "test_fields.SaveWithoutTheCommitBefore":
            "reachable, rare (not within the first 1000 sequences of the M5 corpus): Save "
            "of the question of 6.5 while a field of the task view is dirty; the whole "
            "comparison (sequence 717) and test_fields.py find it",
        "test_hand_order.PosThenId":
            "reachable, rare (not within the first 1000 sequences of the M5 corpus since "
            "the glance steps changed it): two tasks of one list with the same `pos` whose "
            "old key and id order differ; the whole comparison and test_hand_order.py find it",
        "test_views.DeleteOnTheCard":
            "reachable, rare (not within the first 1000 sequences of the M5 corpus since "
            "the glance steps changed it): Delete pressed for a card of the view whose "
            "task view is not open; the whole comparison and test_views.py find it",
        "test_views.DeleteOnlyInTheTaskView":
            "reachable, rare (not within the first 1000 sequences of the M5 corpus since "
            "the glance steps changed it): the delete of a To-do card with no task view "
            "open (10.7); the whole comparison and the M3 scope find it",
        # Repeating tasks merged with PR 77 (docs/PLAN.md D-R-18) changed the
        # M5 corpus.
        "test_repeat.NextStepByTheSeriesSteps": _SUGGESTED,
        "test_card_steps.FoldForgottenWithoutSteps":
            "reachable, rare (not within the first 1000 sequences of the M5 corpus since "
            "repeating tasks changed it; sequence 751 before): the fold of a card whose "
            "task has no visible step, kept across days; the whole comparison (sequence 44), "
            "the M4 scope and test_card_steps.py find it",
        "test_lists.DeletedLineOnlyWhenTheNewestIsOnOffer":
            "reachable, rare (not within the first 1000 sequences of the M5 corpus since "
            "repeating tasks changed it; sequence 17 before): the deleted line of 7.5 when "
            "an older delete is the one on offer; the whole comparison (sequence 9), the M4 "
            "scope and test_lists.py find it",
        "test_views.StartOnACardThatIsNotShown":
            "reachable, rare (not within the first 1000 sequences of the M5 corpus since "
            "repeating tasks changed it; sequence 764 before): the timer control pressed for "
            "a card the view does not show; the whole comparison (sequence 202) and "
            "test_views.py find it",
        "test_views.DeleteOnAListedTaskNotShown":
            "reachable, rare (not within the first 1000 sequences of the M5 corpus): a delete "
            "pressed for a task of the To-do list while Settings is shown, where the list and "
            "its delete control are not (10.7); the whole comparison and test_views.py find it",
    })


def misses(scope):
    """The plants on the rules of `scope` that its corpus does not find."""
    return {"m3": KNOWN_MISSES, "m4": M4_KNOWN_MISSES, "m5": M5_KNOWN_MISSES}[scope.name]
