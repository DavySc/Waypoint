"""The reference for the timer (SPEC.md section 6, 10.3-10.5) on examples."""

import re

from harness.fakes.interfaces import FakeClock, FakePrivateStorage, FakeRandom
from harness.reference.install import Install
from harness.reference.line import parse_line, write_line
from harness.reference.timer import minutes_seconds, union_ms

M = 60_000                              # one minute
T0 = 20_000 * 86_400_000                # the clock at the start of a test
ME = "00000000000000aa"
B = "00000000000000bb"
C = "00000000000000cc"
RUN = "r" + ME


def install():
    return Install(ME, FakeClock(now_ms=T0), FakeRandom(5), FakePrivateStorage())


def lines(a):
    """The edits of the own log as lists of (item, field, value)."""
    return [[(w.item, w.field, w.value) for w in parse_line(raw).writes]
            for raw in bytes(a.log).splitlines(keepends=True)]


def remote(a, l, writes, d=B, c=0):
    """A line of another install reaches `a`; no read pass ends yet."""
    assert a.apply_line(write_line(l, c, d, writes))


def read_pass(a):
    a.after_read_pass(a.now())


def running(minutes=0, length=0):
    """An install whose timer has run on a task for so many minutes."""
    a = install()
    task = a.create_task("x")
    if length:
        a.set_length(task, length)
    a.start_timer(task)
    a.clock.advance(minutes * M)
    return a, task


def test_start():
    # covers: 6.1, 2.4
    a = install()
    task = a.create_task("x")
    assert a.own_run() is None
    a.clock.advance(7)
    a.start_timer(task)
    assert a.own_run() == {"task": task, "start": T0 + 7}
    assert lines(a)[-1] == [(RUN, "run", {"task": task, "start": T0 + 7})]
    size = len(a.log)
    a.clock.advance(M)
    a.start_timer(task)                         # already on it
    assert len(a.log) == size


def test_start_needs_a_visible_task_that_is_not_done():
    # covers: 6.1
    a = install()
    done, deleted, untitled = a.create_task("a"), a.create_task("b"), a.create_task("c")
    a.tick(done)
    a.delete(deleted)
    a.edit(a.now(), [(untitled, "title", " not allowed")])
    size = len(a.log)
    for task in (done, deleted, untitled, "t" + "0" * 16, "nothing"):
        a.start_timer(task)
    assert len(a.log) == size and a.own_run() is None
    a.untick(done)
    a.start_timer(done)
    assert a.own_run()["task"] == done


def test_stop_writes_the_segment_then_run():
    # covers: 6.2, 1.12, 2.3
    a, task = running(3)
    a.clock.advance(59_999)
    a.stop_timer()
    (seg_id, field, seg), run = lines(a)[-1]
    assert re.fullmatch("g[0-9a-f]{16}", seg_id) and field == "seg"
    assert seg == {"task": task, "by": ME, "start": T0, "end": T0 + 3 * M + 59_999}
    assert list(seg) == ["task", "by", "start", "end"]
    assert run == (RUN, "run", None)
    assert a.own_run() is None
    size = len(a.log)
    a.stop_timer()                              # no timer: nothing
    assert len(a.log) == size


def test_a_timer_ended_at_its_start_writes_no_segment():
    # covers: 6.2, T2
    a, task = running(0)
    a.stop_timer()
    assert lines(a)[-1] == [(RUN, "run", None)]
    assert a.segments() == []


def test_switch_is_one_edit_with_one_run_write():
    # covers: 6.1, 6.2, 1.12
    a, first = running(0)
    second = a.create_task("y")
    count = len(lines(a))
    a.clock.advance(5 * M)
    a.start_timer(second)
    assert len(lines(a)) == count + 1
    (seg_id, _, seg), run = lines(a)[-1]
    assert seg == {"task": first, "by": ME, "start": T0, "end": T0 + 5 * M}
    assert run == (RUN, "run", {"task": second, "start": T0 + 5 * M})
    a.start_timer(first)                        # at the same moment: no segment
    assert lines(a)[-1] == [(RUN, "run", {"task": first, "start": T0 + 5 * M})]


def test_a_new_run_never_starts_before_the_end_of_an_own_segment():
    # covers: 6.1, T3
    a, task = running(10)
    a.stop_timer()                              # segment T0 .. T0 + 10 min
    a.clock.jump_to(T0 + 4 * M)                 # the clock goes back
    a.start_timer(task)
    assert a.own_run() == {"task": task, "start": T0 + 10 * M}
    # Stopped before its start on the clock: no segment, no time.
    a.clock.advance(M)
    a.stop_timer()
    assert lines(a)[-1] == [(RUN, "run", None)]
    # Only this install's segments count for E.
    remote(a, T0, [("g" + "1" * 16, "seg",
                    {"task": task, "by": B, "start": T0, "end": T0 + 99 * M})])
    a.start_timer(task)
    assert a.own_run()["start"] == T0 + 10 * M


def test_switch_after_the_clock_went_back():
    # covers: 6.1, 6.2, T3
    a, first = running(5)
    second = a.create_task("y")
    a.stop_timer()                              # segment ends at T0 + 5 min
    a.clock.jump_to(T0 + 10 * M)
    a.start_timer(first)                        # runs from T0 + 10 min
    a.clock.jump_to(T0 + 7 * M)
    a.start_timer(second)
    # The old timer ends at max(start, now) = its start: no segment.  E is
    # still T0 + 5 min, so the new run starts at now.
    assert lines(a)[-1] == [(RUN, "run", {"task": second, "start": T0 + 7 * M})]
    a.clock.jump_to(T0 + 9 * M)
    a.start_timer(first)
    # This edit's own segment ends at T0 + 9 min and counts for E.
    assert lines(a)[-1][0][2] == {"task": second, "by": ME,
                                  "start": T0 + 7 * M, "end": T0 + 9 * M}
    assert lines(a)[-1][1] == (RUN, "run", {"task": first, "start": T0 + 9 * M})
    assert a.last_end() == T0 + 9 * M


def test_tick_and_delete_end_the_timer_in_the_same_edit():
    # covers: 3.4, 3.5, 6.2, 1.12, T1
    a, task = running(2)
    count = len(lines(a))
    a.tick(task)
    assert len(lines(a)) == count + 1
    done, (_, _, seg), run = lines(a)[-1]
    assert done == (task, "done", T0 + 2 * M)
    assert seg == {"task": task, "by": ME, "start": T0, "end": T0 + 2 * M}
    assert run == (RUN, "run", None)

    a, task = running(2)
    a.delete(task)
    deleted, (_, _, seg), run = lines(a)[-1]
    assert deleted == (task, "deleted", True)
    assert seg["end"] == T0 + 2 * M and run == (RUN, "run", None)
    assert a.undo_offered(task, "deleted")
    a.undo(task, "deleted")                     # the timer does not come back
    assert a.own_run() is None and len(a.segments()) == 1


def test_tick_and_delete_of_another_task_leave_the_timer():
    # covers: 3.4, 3.5, 6.2
    a, task = running(2)
    other = a.create_task("y")
    a.tick(other)
    a.untick(other)
    a.delete(other)
    a.untick(task)
    assert a.own_run() == {"task": task, "start": T0} and a.segments() == []


def test_a_tick_dated_before_the_start_of_the_timer():
    # covers: 3.4, 6.2, T2
    a, task = running(0)
    a.clock.jump_to(T0 - 5 * M)
    a.tick(task)
    assert lines(a)[-1] == [(task, "done", T0 - 5 * M), (RUN, "run", None)]


def test_rule_1_ends_at_the_done_time():
    # covers: 6.3, 6.2, T1, T2b
    a, task = running(10)
    remote(a, T0 + 20 * M, [(task, "done", T0 + 4 * M)])
    assert a.own_run() is not None              # until the read pass ends
    read_pass(a)
    (_, _, seg), run = lines(a)[-1]
    assert seg == {"task": task, "by": ME, "start": T0, "end": T0 + 4 * M}
    assert run == (RUN, "run", None)
    assert not a.undo_offered(task, "deleted")  # not a user action: no slot

    a, task = running(10)                       # done before the start: nothing kept
    remote(a, T0 + 20 * M, [(task, "done", T0 - 1)])
    read_pass(a)
    assert lines(a)[-1] == [(RUN, "run", None)]

    a, task = running(10)                       # done after now: ends at now
    remote(a, T0 + 20 * M, [(task, "done", T0 + 15 * M)])
    read_pass(a)
    assert lines(a)[-1][0][2]["end"] == T0 + 10 * M


def test_rule_1_needs_the_task_done_in_the_cache():
    # covers: 6.3, T2b
    a, task = running(10)
    remote(a, T0 + 1, [(task, "done", T0 + 4 * M)])        # ticked there ...
    remote(a, T0 + 2, [(task, "done", None)])              # ... and un-ticked
    size = len(a.log)
    read_pass(a)
    assert len(a.log) == size and a.own_run() is not None
    # Two ticks: the one that wins the field decides, not the later time.
    remote(a, T0 + 30 * M, [(task, "done", T0 + 3 * M)])
    remote(a, T0 + 20 * M, [(task, "done", T0 + 8 * M)], d=C)
    read_pass(a)
    assert lines(a)[-1][0][2]["end"] == T0 + 3 * M


def test_rule_1_also_for_a_task_that_is_not_visible():
    # covers: 6.3, 2.6
    a, task = running(10)
    remote(a, T0 + 20 * M, [(task, "done", T0 + 4 * M), (task, "deleted", True)])
    read_pass(a)
    assert lines(a)[-1][0][2]["end"] == T0 + 4 * M         # rule 1, not rule 2


def test_rule_2_a_deleted_task_and_a_title_that_is_not_allowed():
    # covers: 6.3, 2.6, 1.6
    a, task = running(10)
    remote(a, T0 + 20 * M, [(task, "deleted", True)])
    read_pass(a)
    (_, _, seg), run = lines(a)[-1]
    assert seg["end"] == T0 + 10 * M and run == (RUN, "run", None)

    a, task = running(10)
    remote(a, T0 + 20 * M, [(task, "title", "x" * 201)])
    assert not a.visible(task)
    read_pass(a)
    assert lines(a)[-1][0][2]["end"] == T0 + 10 * M


def test_rule_3_a_run_with_a_greater_stamp():
    # covers: 6.3, T2b, T6
    a, task = running(10)
    other = "t" + "7" * 16
    remote(a, T0 + 20 * M, [("r" + B, "run", {"task": other, "start": T0 + 6 * M})])
    read_pass(a)
    (_, _, seg), run = lines(a)[-1]
    assert seg == {"task": task, "by": ME, "start": T0, "end": T0 + 6 * M}
    assert run == (RUN, "run", None)


def test_rule_3_not_for_a_smaller_stamp_a_run_that_is_off_or_not_allowed():
    # covers: 6.3, T2b, 1.6
    a, task = running(10)
    own = a.entry(RUN, "run")
    # Same l and c, smaller install id: a smaller stamp.
    remote(a, own[0], [("r" + "0" * 16, "run", {"task": task, "start": T0})],
           d="0" * 16, c=own[1])
    remote(a, T0 + 20 * M, [("r" + B, "run", None)])
    remote(a, T0 + 21 * M, [("r" + C, "run", {"task": task, "start": -1})], d=C)
    remote(a, T0 + 22 * M, [("x" + B, "run", {"task": task, "start": T0})])
    size = len(a.log)
    read_pass(a)
    assert len(a.log) == size and a.own_run() is not None
    # Same l and c, greater install id: a greater stamp.
    remote(a, own[0], [("r" + "f" * 16, "run", {"task": task, "start": T0 + M})],
           d="f" * 16, c=own[1])
    read_pass(a)
    assert lines(a)[-1][0][2]["end"] == T0 + M


def test_rule_3_takes_the_run_with_the_greatest_stamp():
    # covers: 6.3
    a, task = running(10)
    remote(a, T0 + 30 * M, [("r" + B, "run", {"task": task, "start": T0 + 2 * M})])
    remote(a, T0 + 20 * M, [("r" + C, "run", {"task": task, "start": T0 + 8 * M})], d=C)
    read_pass(a)
    assert lines(a)[-1][0][2]["end"] == T0 + 2 * M


def test_the_three_tests_are_made_in_order():
    # covers: 6.3
    a, task = running(10)                       # rules 1 and 3 hold: rule 1
    remote(a, T0 + 20 * M, [(task, "done", T0 + 4 * M)])
    remote(a, T0 + 30 * M, [("r" + B, "run", {"task": task, "start": T0 + 7 * M})])
    read_pass(a)
    assert lines(a)[-1][0][2]["end"] == T0 + 4 * M

    a, task = running(10)                       # rules 2 and 3 hold: rule 2
    remote(a, T0 + 20 * M, [(task, "deleted", True)])
    remote(a, T0 + 30 * M, [("r" + B, "run", {"task": task, "start": T0 + 7 * M})])
    read_pass(a)
    assert lines(a)[-1][0][2]["end"] == T0 + 10 * M
    size = len(a.log)
    read_pass(a)                                # no timer left: nothing
    assert len(a.log) == size


def test_a_run_on_something_that_is_not_a_task():
    # covers: 6.3
    a, task = running(0)
    remote(a, T0 + M, [(RUN, "run", {"task": "nothing", "start": T0})], d=ME)
    a.clock.advance(3 * M)
    assert a.running_card() is None and not a.question_shown()
    read_pass(a)                                # rule 2: not a visible task
    assert lines(a)[-1][0][2] == {"task": "nothing", "by": ME,
                                  "start": T0, "end": T0 + 3 * M}


def test_measured_minutes():
    # covers: 6.4, 2.3, T7
    assert union_ms([]) == 0
    assert union_ms([(0, 10), (10, 20), (5, 12), (30, 31), (0, 3)]) == 21
    a = install()
    task = a.create_task("x")

    def seg(n, by, start, end, of=task):
        remote(a, T0 + n, [("g%016x" % n, "seg",
                            {"task": of, "by": by, "start": start, "end": end})])
    seg(1, B, T0, T0 + 90_000)
    assert a.measured_minutes(task) == 1                    # rounded down
    seg(2, C, T0 + 60_000, T0 + 119_999)                    # overlaps: counted once
    assert a.measured_minutes(task) == 1
    seg(3, ME, T0 + 119_999, T0 + 120_000)
    assert a.measured_minutes(task) == 2
    seg(4, B, T0, T0 + 50 * M, of="t" + "9" * 16)           # another task
    seg(5, B, T0 + 9 * M, T0 + 9 * M)                       # not a segment (2.3)
    assert a.measured_minutes(task) == 2
    assert len(a.segments()) == 4


def test_elapsed_minutes_and_threshold():
    # covers: 6.5
    a, task = running(0)
    assert a.elapsed_minutes() == 0
    a.clock.advance(M - 1)
    assert a.elapsed_minutes() == 0
    a.clock.advance(1)
    assert a.elapsed_minutes() == 1
    a.clock.jump_to(T0 - 10 * M)
    assert a.elapsed_minutes() == 0
    assert a.threshold(task) == 120
    for length, want in ((1, 31), (29, 59), (30, 60), (31, 62), (1440, 2880)):
        a.set_length(task, length)
        assert a.threshold(task) == want
    a.stop_timer()
    assert a.elapsed_minutes() is None


def test_the_question_shows_from_the_threshold():
    # covers: 6.5
    a, task = running(119)
    assert not a.question_shown()
    a.clock.advance(M)
    assert a.question_shown()
    a.set_length(task, 100)                     # T is computed each time: now 200
    assert not a.question_shown()
    a.set_length(task, 60)
    assert a.question_shown()
    a.stop_timer()
    assert not a.question_shown()


def test_still_working_snoozes_the_question():
    # covers: 6.5, 1.2
    a, task = running(119, length=0)
    a.still_working()                           # the question is not shown: nothing
    assert a.snooze() is None and a.private.values == {}
    a.clock.advance(6 * M)
    a.still_working()
    assert a.snooze() == (T0, 125 + 120)
    assert list(a.private.values) == ["snooze"]
    assert not a.question_shown()
    a.clock.advance(119 * M)
    assert not a.question_shown()
    a.clock.advance(M)
    assert a.question_shown()                   # elapsed 245 = the snooze's minutes
    a.set_length(task, 10)
    a.still_working()
    assert a.snooze() == (T0, 245 + 40)


def test_the_snooze_counts_only_for_the_run_it_was_made_for():
    # covers: 6.5
    a, task = running(120)
    a.still_working()
    assert a.snooze() == (T0, 240)
    a.stop_timer()
    assert a.snooze() is None
    a.start_timer(task)                         # a new run, with another start
    assert a.snooze() is None
    a.clock.advance(119 * M)
    assert not a.question_shown()
    a.clock.advance(M)
    assert a.question_shown()                   # at T again, not at 240


def test_a_snooze_counts_for_a_new_run_with_the_same_start():
    # covers: 6.5
    # 6.5: "also when that is a later timer with the same `start`".
    a, task = running(120)
    a.still_working()
    a.clock.jump_to(T0)                         # the clock goes back to the start
    a.stop_timer()                              # no segment
    a.start_timer(task)
    assert a.own_run()["start"] == T0 and a.snooze() == (T0, 240)


def test_stop_now():
    # covers: 6.5, 6.2
    a, task = running(119)
    a.stop_now()                                # not shown: nothing
    assert a.own_run() is not None
    a.clock.advance(M)
    a.stop_now()
    assert lines(a)[-1][0][2] == {"task": task, "by": ME, "start": T0, "end": T0 + 120 * M}
    assert a.own_run() is None and not a.question_shown()


def test_save_takes_minutes_from_0_to_elapsed():
    # covers: 6.5, 6.2, 0.7, T2b
    a, task = running(120)
    a.clock.advance(M - 1)                      # elapsed minutes: still 120
    size = len(a.log)
    for m in (None, -1, 121, 9999):
        a.save_minutes(m)
        assert len(a.log) == size and a.question_shown()
    b = a.clone()
    b.save_minutes(120)
    assert lines(b)[-1][0][2] == {"task": task, "by": ME, "start": T0, "end": T0 + 120 * M}
    assert lines(b)[-1][1] == (RUN, "run", None)
    b = a.clone()
    b.save_minutes(45)
    assert lines(b)[-1][0][2]["end"] == T0 + 45 * M
    a.save_minutes(0)                           # nothing spent: no segment
    assert lines(a)[-1] == [(RUN, "run", None)]
    assert not a.question_shown()

    a, task = running(119)                      # the question is not shown
    size = len(a.log)
    a.save_minutes(5)
    assert len(a.log) == size


def test_the_question_is_dismissed_when_the_timer_ends_another_way():
    # covers: 6.5, 6.3
    a, task = running(200)
    assert a.question_shown()
    remote(a, T0 + 300 * M, [(task, "done", T0 + 30 * M)])
    read_pass(a)
    assert not a.question_shown() and a.own_run() is None


def test_snooze_without_storage_and_clone():
    # covers: 6.5
    a = Install(ME, FakeClock(now_ms=T0), FakeRandom(5))
    task = a.create_task("x")
    a.start_timer(task)
    a.clock.advance(120 * M)
    b = a.clone()
    a.still_working()
    assert a.snooze() == (T0, 240) and b.snooze() is None
    c, task = running(120)
    d = c.clone()
    c.still_working()
    assert c.snooze() == (T0, 240) and d.snooze() is None and d.question_shown()
    d.stop_timer()
    assert c.own_run() is not None and c.clone().snooze() == (T0, 240)


def test_timer_control_and_running_card():
    # covers: 10.3
    a, task = running(1)
    other, done, gone = a.create_task("y"), a.create_task("z"), a.create_task("w")
    a.tick(done)
    a.delete(gone)
    assert a.running_card() == task
    assert [a.timer_control(t) for t in (task, other, done, gone)] == \
        ["stop", "start", None, None]
    # Ticked on another device, the read pass has not ended: the run is
    # still on the task, and its card shows no timer state.
    remote(a, T0 + 20 * M, [(task, "done", T0 + M)])
    assert a.own_run() is not None
    assert a.running_card() is None and a.timer_control(task) is None
    assert a.running_text() is None and a.timer_display(task) is None
    assert a.timer_control(other) == "start"


def test_text_on_the_running_card():
    # covers: 10.4, 0.4
    a, task = running(0)
    assert a.running_text() == ("Now · 0 min", False)
    a.clock.advance(75 * M)
    assert a.running_text() == ("Now · 1 h 15", False)
    a.set_length(task, 90)
    assert a.running_text() == ("Now · 15 min left", False)
    a.clock.advance(15 * M - 1)
    assert a.running_text() == ("Now · 1 min left", False)
    a.clock.advance(1)
    assert a.running_text() == ("Now · time is up", False)
    a.clock.advance(M)
    assert a.running_text() == ("Now · 1 min over", True)
    a.clock.advance(119 * M)
    assert a.running_text() == ("Now · 2 h over", True)
    a.clock.jump_to(T0 - M)
    assert a.running_text() == ("Now · 1 h 30 left", False)


def test_large_timer_display():
    # covers: 10.4
    assert minutes_seconds(0) == "0:00" and minutes_seconds(59_999) == "0:59"
    assert minutes_seconds(125 * M + 7_999) == "125:07"
    a, task = running(0)
    other = a.create_task("y")
    assert a.timer_display(task) == "0:00" and a.timer_display(other) is None
    a.clock.advance(61_500)
    assert a.timer_display(task) == "1:01"                  # counts up
    a.set_length(task, 2)
    assert a.timer_display(task) == "0:58"                  # counts down
    a.clock.advance(58_499)
    assert a.timer_display(task) == "0:00"                  # 1 ms left
    a.clock.advance(1)
    assert a.timer_display(task) == "2:00"                  # no longer positive: up
    a.clock.advance(200 * M)
    assert a.timer_display(task) == "202:00"
    a.clock.jump_to(T0 - 30_000)
    assert a.timer_display(task) == "2:30"                  # 2 min − (−30 s)
    a.set_length(task, 0)
    assert a.timer_display(task) == "0:00"                  # max(0, now − start)


def test_measured_time_on_a_done_card():
    # covers: 10.5, 0.4
    a, task = running(61)
    assert a.took_text(task) is None            # not done
    a.tick(task)
    assert a.took_text(task) == "took 1 h 1"
    a.set_length(task, 45)
    assert a.took_text(task) == "45 min · took 1 h 1"
    a.delete(task)
    assert a.took_text(task) is None            # not visible
    quick = a.create_task("y")
    a.start_timer(quick)
    a.clock.advance(M - 1)
    a.tick(quick)
    assert a.took_text(quick) is None           # under one minute
