package app.waypoint

import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * Decodes the golden files that shell/android/tests/test_codec.c checks
 * the C encoder against, so both sides agree on the format.  The values
 * are those of `build` in test_codec.c.
 */
class ScreenCodecTest {
    private fun golden(name: String): ByteArray {
        // Gradle runs unit tests in the module directory (shell/android/app).
        val f = listOf(File("../tests/golden/$name"), File("shell/android/tests/golden/$name"))
            .first { it.exists() }
        return f.readBytes()
    }

    @Test
    fun screen() {
        val snap = ScreenCodec.decode(golden("screen.bin"))
        assertEquals(42L, snap.seq)
        assertEquals(Status.OK, snap.status)
        assertNull(snap.exitMessage)
        val s = snap.screen!!
        assertEquals(View.DAY, s.view)
        assertNull(s.banner)
        assertTrue(s.canEdit)
        assertEquals(3, s.days.size)
        assertEquals(listOf("2026-12-07", "2026-12-08", "2026-12-09"), s.days.map { it.day })
        assertEquals(listOf("Monday", "Tuesday", "Wednesday"), s.days.map { it.weekday })
        assertEquals(WpText("5 h 30 min free", Colour.PLAIN, false), s.days[2].dayLine)
        assertEquals("Day job", s.days[2].parts[3].cards.single().title)
        assertNull(s.dayMoveUndo.text)
        assertEquals("Moved Day job to Tuesday · Undo", s.days[1].moveUndo.text)
        assertEquals(Stamp(7, 1, "00112233445566ff"), s.days[1].moveUndo.stamp)
        assertEquals("2026-12-07", s.day)
        assertEquals("Monday", s.weekday)
        assertEquals("7 December 2026", s.date)
        assertEquals(WpText("40 min over", Colour.AMBER, true), s.dayLine)
        assertEquals(listOf("Anytime", "Morning", "Afternoon", "Evening"), s.parts.map { it.heading })
        assertEquals(Input("Ru", true), s.parts[1].create)

        val run = s.parts[1].cards[0]
        assertEquals("t00000000000000a1", run.task)
        assertEquals("run", run.icon)
        assertEquals("Run 🏃 café", run.title)
        assertTrue(run.ticked)
        assertEquals("High", run.priority)
        assertEquals(Fold.UNFOLDED, run.fold)
        assertEquals(
            listOf(
                CardStep("s00000000000000c1", "Warm up", true, "run"),
                CardStep("s00000000000000c2", "Intervals", false, "task"),
            ),
            run.steps,
        )
        assertEquals(
            listOf(
                WpText("09:00", Colour.PLAIN, false),
                WpText("45 min", Colour.PLAIN, false),
                WpText("usually 50", Colour.AMBER, true),
            ),
            run.texts,
        )
        assertEquals(Timer.STOP, run.timer)
        assertEquals("12:05", run.timerDisplay)
        assertEquals("Changed from 30 min · Undo", run.lengthUndo.text)
        assertEquals(UndoField.LENGTH, run.lengthUndo.field)
        assertEquals(Stamp(1765100000000L, 3, "0123456789abcdef"), run.lengthUndo.stamp)
        assertEquals("Saved 25 · Undo", run.typedUndo.text)
        assertEquals("g00000000000000b7", run.typedUndo.task)
        assertEquals(UndoField.SEGMENT, run.typedUndo.field)
        val job = s.parts[1].cards[1]
        assertNull(job.priority)
        assertEquals(Timer.START, job.timer)
        assertNull(job.lengthUndo.text)

        assertEquals(1, s.groups.size)
        assertEquals("No priority", s.groups[0].heading)
        assertEquals("Renew the domain", s.groups[0].cards[0].title)
        assertEquals(0, s.groups[0].prio)
        assertEquals(Input("x", false), s.groups[0].create)
        assertEquals(Stamp(-5, 0, "fedcba9876543210"), s.moveUndo.stamp)
        assertEquals(UndoField.PLACE, s.moveUndo.field)
        assertEquals(
            listOf(
                Suggestion("Run the frame tests", "code", "Next step of Frames", false),
                Suggestion("Long run", "run", "Usual on Sundays", true),
            ),
            s.suggestions,
        )

        assertEquals(7, s.budgets.size)
        assertEquals("480", s.budgets[0].content)
        assertEquals("", s.budgets[6].content)
        assertEquals("/storage/emulated/0/Waypoint", s.folder)
        assertEquals("2 damaged lines", s.damagedLines)
        assertNull(s.clockWarning)
        assertEquals("Cannot use this folder", s.folderError)
        assertNull(s.deleteUndo.text)

        val t = s.task!!
        assertEquals(run, t.card)
        assertEquals(Input("Run", true), t.title)
        assertEquals(Input("45", true), t.length)
        assertTrue(t.hasStartControl)
        assertEquals(540, t.start)
        assertEquals("How long did it take?", t.typedLabel)
        assertEquals("25", t.typedMinutes.content)
        assertEquals(1765100000000L, t.typedDone)
        assertEquals(
            listOf(
                Step("s00000000000000c1", Input("Warm up", true), true, "run"),
                Step("s00000000000000c2", Input("Intervals", true), false, "task"),
            ),
            t.steps,
        )

        assertTrue(s.panelOpen)
        assertEquals("2026-12-07", s.panelDay)
        assertEquals(1, s.offers.size)
        assertEquals("3 h", s.offers[0].length)
        assertEquals(listOf(WpText("Fits on Tuesday", Colour.PLAIN, false)), s.offers[0].lines)
        assertTrue(s.offers[0].primary)

        assertEquals("Use 50", s.noteUse)
        assertEquals("Keep 45'", s.noteKeep)
        assertEquals("t00000000000000a1", s.noteTask)
        assertEquals(50, s.noteMinutes)
        assertEquals(
            listOf(
                WpText("Last three times: 40 \u00b7 50 \u00b7 45", Colour.GREY, false),
                WpText("Tuesday would be 20 over", Colour.AMBER, false),
            ),
            s.noteLines,
        )
        assertEquals("Did you forget this timer?", s.question)
        assertEquals(Input("12", true), s.minutesSpent)
        assertEquals(Long.MAX_VALUE, s.nextChange)

        assertEquals("2026-12-01", s.month)
        assertEquals("December 2026", s.monthTitle)
        assertEquals(14, s.monthDays.size)
        assertEquals(
            MonthDay(
                "2026-12-07", "7", true, true,
                listOf(
                    Chip("t00000000000000a1", "run", "Run \uD83C\uDFC3", true, 1),
                    Chip("t00000000000000a2", "task", "Day job", false, 3),
                ),
            ),
            s.monthDays[0],
        )
        assertEquals(MonthDay("2026-12-19", "19", true, false, emptyList()), s.monthDays[12])
        assertEquals(MonthDay(null, "", false, false, emptyList()), s.monthDays[13])
        assertEquals(
            AddSheet(
                title = Input("Plan the trip", true),
                icon = "book",
                prio = 2,
                onDay = true,
                day = "2026-12-08",
                date = "8 December 2026",
                part = 2,
                start = 780,
                length = Input("45", true),
                steps = listOf(AddStep(3, "Book \u00e9")),
                createStep = Input("", true),
                canSave = true,
            ),
            s.add,
        )

        // 10.9 and 10.8.
        assertEquals("t00000000000000a2", s.days[0].next)
        assertEquals("Next: Day job", s.days[0].nextText)
        assertNull(s.days[1].next)
        val g = s.glance
        assertEquals(listOf("2026-12-07", "2026-12-08"), g.days.map { it.day })
        assertEquals("Monday", g.today?.weekday)
        assertEquals("7 December 2026", g.today?.date)
        assertEquals(WpText("40 min over", Colour.AMBER, false), g.today?.dayLine)
        assertEquals(WpText("8 h free", Colour.PLAIN, false), g.days[1].dayLine)
        assertTrue(g.days[1].tasks.isEmpty())
        val first = g.today!!.tasks[0]
        assertEquals("t00000000000000a1", first.task)
        assertEquals("Run 🏃 café", first.title)
        assertEquals(1, first.part)
        assertEquals(540, first.start)
        assertEquals(45, first.len)
        assertEquals(Timer.STOP, first.timer)
        assertEquals("09:00 · 45 min · usually 50", first.line)
        assertEquals(
            listOf(
                GlanceStep("s00000000000000c1", "Warm up", "run", true),
                GlanceStep("s00000000000000c2", "Intervals", "task", false),
            ),
            first.steps,
        )
        val second = g.today!!.tasks[1]
        assertEquals(-1, second.start)
        assertEquals(180, second.len)
        assertTrue(second.steps.isEmpty())
        assertEquals("t00000000000000a1", g.running?.task)
        assertEquals(45, g.running?.len)
        assertEquals(1765090000000L, g.runStart)
        assertEquals("t00000000000000a2", g.next)
        // 1.15 (v10)
        assertEquals("This device: Office PC", s.thisDevice)
        assertEquals(
            listOf("Pixel 8 \u00b7 last change today", "\ud83d\ude00 laptop \u00b7 last change 3 days ago"),
            s.devices,
        )
        assertEquals("1 conflict copy in the folder", s.conflictCopies)
    }

    @Test
    fun exit() {
        val snap = ScreenCodec.decode(golden("exit.bin"))
        assertEquals(7L, snap.seq)
        assertEquals(Status.EXIT_NO_LOCAL_DATA, snap.status)
        assertEquals("Cannot open local data", snap.exitMessage)
        assertNull(snap.screen)
    }

    @Test(expected = ScreenCodec.FormatException::class)
    fun truncated() {
        val bytes = golden("screen.bin")
        ScreenCodec.decode(bytes.copyOf(bytes.size - 3))
    }

    @Test
    fun wrongVersion() {
        val bytes = golden("exit.bin")
        bytes[0] = 99
        val thrown = runCatching { ScreenCodec.decode(bytes) }.exceptionOrNull()
        assertFalse(thrown == null)
    }
}
