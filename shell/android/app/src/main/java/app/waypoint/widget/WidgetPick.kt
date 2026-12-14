package app.waypoint.widget

import app.waypoint.Glance
import app.waypoint.GlanceTask
import app.waypoint.Timer

/*
 * What the Today widget shows, from the glance (pure; WidgetPickTest).
 * The top card: the running task (10.3) when a timer runs, else "Next":
 * the core's next task (10.10), or before the core gives one the first open
 * task of today, in Day-view order, that is not in a part already over
 * (Anytime is never over).  Under it: the other open tasks
 * of today under their part headings, as many rows as fit.
 */
object WidgetPick {
    val PARTS = listOf("Anytime", "Morning", "Afternoon", "Evening")

    sealed interface Row {
        data class Part(val part: Int) : Row
        data class Task(val task: GlanceTask) : Row
        data class More(val count: Int) : Row
    }

    data class Pick(val top: GlanceTask?, val running: Boolean, val rows: List<Row>)

    /** partOf (2.1) of a time of day. */
    fun partOf(minute: Int) = when {
        minute < 720 -> 1
        minute < 1080 -> 2
        else -> 3
    }

    /**
     * [minute] is the time of day now; [rowSpace] how many row units fit
     * below the top card (a task is 2 units, a heading 1, "more" 1).
     */
    fun pick(g: Glance, minute: Int, rowSpace: Int): Pick {
        val open = g.today?.tasks?.filter { !it.ticked }.orEmpty()
        val run = g.running?.takeIf { it.timer == Timer.STOP }
        val now = partOf(minute)
        val top = run
            ?: g.next?.let { id -> open.firstOrNull { it.task == id } }
            ?: open.firstOrNull { it.part == 0 || it.part >= now }
            ?: open.firstOrNull()
        val rest = open.filter { it.task != top?.task }
        val rows = ArrayList<Row>()
        var used = 0
        var part = -1
        for ((i, t) in rest.withIndex()) {
            val heading = t.part != part
            val need = 2 + (if (heading) 1 else 0)
            val left = rest.size - i
            // Keep a unit for "+ N more" unless this is the last task.
            if (used + need + (if (left > 1) 1 else 0) > rowSpace) {
                if (used + 1 <= rowSpace) rows += Row.More(left)
                break
            }
            if (heading) {
                rows += Row.Part(t.part)
                part = t.part
            }
            rows += Row.Task(t)
            used += need
        }
        return Pick(top, run != null, rows)
    }
}
