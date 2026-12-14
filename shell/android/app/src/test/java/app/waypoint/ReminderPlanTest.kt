package app.waypoint

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.time.ZoneId

/** The reminder rules (Reminders.kt). */
class ReminderPlanTest {
    private val utc = ZoneId.of("UTC")
    private val ams = ZoneId.of("Europe/Amsterdam")

    private fun task(
        id: String, part: Int, start: Int = -1, len: Int = 0, ticked: Boolean = false, title: String = id,
    ) = GlanceTask(
        id, "task", title, ticked,
        listOfNotNull(
            if (start >= 0) WpText("%02d:%02d".format(start / 60, start % 60), Colour.PLAIN, false) else null,
            if (len > 0) WpText(ReminderPlan.minutes(len), Colour.PLAIN, false) else null,
        ),
        Timer.START, part, start, len, emptyList(),
    )

    private fun day(d: String, vararg t: GlanceTask) =
        GlanceDay(d, "Monday", d, WpText("", Colour.PLAIN, false), t.toList())

    // 2026-12-14 00:00 UTC
    private val dayStart = 1_797_206_400_000L
    private fun at(minute: Int) = dayStart + minute * 60_000L

    @Test
    fun minutesAsText() {
        assertEquals("0 min", ReminderPlan.minutes(0))
        assertEquals("59 min", ReminderPlan.minutes(59))
        assertEquals("1 h", ReminderPlan.minutes(60))
        assertEquals("1 h 5", ReminderPlan.minutes(65))
        assertEquals("2 h 30", ReminderPlan.minutes(150))
    }

    @Test
    fun instantFollowsTheZone() {
        assertEquals(at(570), ReminderPlan.instant("2026-12-14", 570, utc))
        assertEquals(at(570) - 3_600_000L, ReminderPlan.instant("2026-12-14", 570, ams))
        // 2027-03-28 02:30 does not exist in Amsterdam: it moves on to 03:30 CEST = 01:30 UTC.
        assertEquals(ReminderPlan.instant("2027-03-28", 90, utc), ReminderPlan.instant("2027-03-28", 150, ams))
        assertNull(ReminderPlan.instant("not a day", 0, utc))
    }

    @Test
    fun timedTaskGetsBeforeAndStart() {
        val g = Glance(listOf(day("2026-12-14", task("t1", 1, start = 570, len = 30, title = "Run"))), null, 0)
        val r = ReminderPlan.plan(g, ReminderPrefs(parts = listOf(false, false, false)), utc)
        assertEquals(2, r.size)
        assertEquals(ReminderKind.BEFORE, r[0].kind)
        assertEquals(at(560), r[0].at)
        assertEquals("Run in 10 min", r[0].title)
        assertEquals("09:30 · 30 min", r[0].text)
        assertEquals(ReminderKind.START, r[1].kind)
        assertEquals(at(570), r[1].at)
        assertEquals("Starts now · 09:30 · 30 min", r[1].text)
        assertEquals("t1", r[1].task)
    }

    @Test
    fun switchesTurnRulesOff() {
        val g = Glance(listOf(day("2026-12-14", task("t1", 1, start = 570))), null, 0)
        val off = ReminderPrefs(before = false, atStart = false, timeUp = false, parts = listOf(false, false, false))
        assertTrue(ReminderPlan.plan(g, off, utc).isEmpty())
        val only = off.copy(before = true, beforeMinutes = 30)
        assertEquals(listOf(at(540)), ReminderPlan.plan(g, only, utc).map { it.at })
    }

    @Test
    fun doneAndUntimedTasksGetNoTaskReminders() {
        val g = Glance(
            listOf(day("2026-12-14", task("a", 1, start = 600, ticked = true), task("b", 0))),
            null, 0,
        )
        assertTrue(ReminderPlan.plan(g, ReminderPrefs(parts = listOf(false, false, false)), utc).isEmpty())
    }

    @Test
    fun partNudgeListsOpenTasksOnly() {
        val g = Glance(
            listOf(
                day(
                    "2026-12-14",
                    task("a", 1, title = "Run"), task("b", 1, title = "Mail", ticked = true),
                    task("c", 1, title = "Read"), task("d", 3, title = "Anki", ticked = true),
                ),
            ),
            null, 0,
        )
        val r = ReminderPlan.plan(g, ReminderPrefs(), utc)
        assertEquals(1, r.size)
        assertEquals(ReminderKind.PART, r[0].kind)
        assertEquals(at(480), r[0].at)
        assertEquals("Morning · 2 tasks", r[0].title)
        assertEquals("Run, Read", r[0].text)
        assertNull(r[0].task)
    }

    @Test
    fun runningTaskGetsTimeUpAndNoStartReminders() {
        val run = task("t1", 2, start = 780, len = 45, title = "Write")
        val g = Glance(listOf(day("2026-12-14", run)), run.copy(timer = Timer.STOP), at(775))
        val r = ReminderPlan.plan(g, ReminderPrefs(parts = listOf(false, false, false)), utc)
        assertEquals(1, r.size)
        assertEquals(ReminderKind.TIME_UP, r[0].kind)
        assertEquals(at(820), r[0].at)
        assertEquals("Time is up · 45 min", r[0].text)
        // No length: nothing is up.
        val open = Glance(listOf(day("2026-12-14")), run.copy(len = 0), at(775))
        assertTrue(ReminderPlan.plan(open, ReminderPrefs(), utc).isEmpty())
    }

    @Test
    fun keysChangeWithStartTime() {
        val a = ReminderPlan.plan(Glance(listOf(day("2026-12-14", task("t", 1, start = 600))), null, 0), ReminderPrefs(), utc)
        val b = ReminderPlan.plan(Glance(listOf(day("2026-12-14", task("t", 1, start = 610))), null, 0), ReminderPrefs(), utc)
        assertTrue(a.map { it.key }.intersect(b.map { it.key }.toSet()).none { it.startsWith("start") })
    }

    @Test
    fun dueAndNext() {
        val g = Glance(
            listOf(day("2026-12-14", task("a", 1, start = 600)), day("2026-12-15", task("b", 1, start = 600))),
            null, 0,
        )
        val all = ReminderPlan.plan(g, ReminderPrefs(parts = listOf(false, false, false)), utc)
        assertEquals(4, all.size)
        assertEquals(at(590), ReminderPlan.next(all, at(0)))
        assertEquals(at(600), ReminderPlan.next(all, at(590)))
        assertEquals(listOf(ReminderKind.BEFORE), ReminderPlan.due(all, at(589), at(595)).map { it.kind })
        // Already delivered up to 590: only the start is new.
        assertEquals(listOf(ReminderKind.START), ReminderPlan.due(all, at(590), at(600)).map { it.kind })
        // Older than 15 minutes: dropped (the phone was off).
        assertTrue(ReminderPlan.due(all, at(0), at(700)).isEmpty())
        assertNull(ReminderPlan.next(all, at(1440 + 600)))
    }
}
