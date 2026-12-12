package app.waypoint

import app.waypoint.widget.WidgetPick
import app.waypoint.widget.WidgetPick.Row
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** What the Today widget shows (widget/WidgetPick.kt). */
class WidgetPickTest {
    private fun t(id: String, part: Int, ticked: Boolean = false, timer: Int = Timer.START) =
        GlanceTask(id, "task", id, ticked, emptyList(), timer, part, -1, 0, emptyList())

    private fun glance(vararg tasks: GlanceTask, running: GlanceTask? = null) = Glance(
        listOf(GlanceDay("2026-12-14", "Monday", "14 December 2026", WpText("", Colour.PLAIN, false), tasks.toList())),
        running, if (running != null) 1L else 0L,
    )

    private fun ids(rows: List<Row>) = rows.map {
        when (it) {
            is Row.Part -> "#${it.part}"
            is Row.Task -> it.task.task
            is Row.More -> "+${it.count}"
        }
    }

    @Test
    fun nextIsFirstOpenTaskNotInAPastPart() {
        val g = glance(t("m1", 1), t("a1", 2, ticked = true), t("a2", 2), t("e1", 3))
        // 14:00 is afternoon: the morning is over, a2 is next.
        val p = WidgetPick.pick(g, 14 * 60, 100)
        assertEquals("a2", p.top?.task)
        assertFalse(p.running)
        assertEquals(listOf("#1", "m1", "#3", "e1"), ids(p.rows))
        // 09:00: m1 is next.
        assertEquals("m1", WidgetPick.pick(g, 9 * 60, 100).top?.task)
        // 22:00 with only a morning task left: it is still shown as next.
        assertEquals("m1", WidgetPick.pick(glance(t("m1", 1)), 22 * 60, 100).top?.task)
    }

    @Test
    fun theCoresNextWins() {
        val g = glance(t("m1", 1), t("a2", 2)).copy(next = "m1")
        assertEquals("m1", WidgetPick.pick(g, 14 * 60, 100).top?.task)
        // A next that is not an open task of today is ignored.
        assertEquals("a2", WidgetPick.pick(g.copy(next = "gone"), 14 * 60, 100).top?.task)
    }

    @Test
    fun anytimeIsNeverOver() {
        assertEquals("x", WidgetPick.pick(glance(t("x", 0), t("e", 3)), 23 * 60, 100).top?.task)
    }

    @Test
    fun runningTaskIsOnTop() {
        val r = t("r", 3, timer = Timer.STOP)
        val p = WidgetPick.pick(glance(t("m", 1), r, running = r), 9 * 60, 100)
        assertEquals("r", p.top?.task)
        assertTrue(p.running)
        assertEquals(listOf("#1", "m"), ids(p.rows))
    }

    @Test
    fun rowsStopWithMore() {
        val g = glance(t("a", 1), t("b", 1), t("c", 1), t("d", 2), t("e", 2))
        // top a; rest b c d e.  Space 7: #1 b c (5) then d needs 3+1: "+2".
        assertEquals(listOf("#1", "b", "c", "+2"), ids(WidgetPick.pick(g, 0, 7).rows))
        // Space 9: #1 b c #2 d is 8, e would make 10: "+1".
        assertEquals(listOf("#1", "b", "c", "#2", "d", "+1"), ids(WidgetPick.pick(g, 0, 9).rows))
        assertEquals(listOf("#1", "b", "c", "#2", "d", "e"), ids(WidgetPick.pick(g, 0, 10).rows))
        assertEquals(listOf("+4"), ids(WidgetPick.pick(g, 0, 1).rows))
        assertTrue(WidgetPick.pick(g, 0, 0).rows.isEmpty())
    }

    @Test
    fun emptyDay() {
        val p = WidgetPick.pick(glance(t("a", 1, ticked = true)), 0, 10)
        assertNull(p.top)
        assertTrue(p.rows.isEmpty())
        assertNull(WidgetPick.pick(Glance.EMPTY, 0, 10).top)
    }
}
