package app.waypoint

/*
 * The glance (spec 10.8): today and tomorrow as seen from outside the app,
 * carried in every screen whatever view it shows.  The home-screen widget
 * draws it and the reminders are planned from it.  Every text in it comes
 * from the core, like the rest of the screen.
 */

/** A visible step of a glance task (4.3 order), with its tick control. */
data class GlanceStep(val step: String, val title: String, val icon: String, val ticked: Boolean)

/** A card of a glance day (10.7), with what the reminders need. */
data class GlanceTask(
    val task: String,
    val icon: String,
    val title: String,
    val ticked: Boolean,
    /** The card's texts in order (10.7), joined by " · " when drawn. */
    val texts: List<WpText>,
    /** wp_timer_control: START, STOP on the running card, NONE on a done task. */
    val timer: Int,
    /** 0 anytime, 1 morning, 2 afternoon, 3 evening. */
    val part: Int,
    /** Time of day in minutes, or -1. */
    val start: Int,
    /** Planned minutes, 0 = none. */
    val len: Int,
    val steps: List<GlanceStep>,
) {
    val line: String get() = texts.joinToString(" · ") { it.text }
}

data class GlanceDay(
    val day: String,
    val weekday: String,
    val date: String,
    val dayLine: WpText,
    /** In Day-view order: the four parts in order, 4.2 inside each. */
    val tasks: List<GlanceTask>,
)

data class Glance(
    /** Today, then tomorrow (only today on 9999-12-31). */
    val days: List<GlanceDay>,
    /** This install's running card wherever it is (10.3), or null. */
    val running: GlanceTask?,
    /** The running timer's start (ms since 1970), 0 when none. */
    val runStart: Long,
    /** 10.10: the next task of today while no timer runs, or null. */
    val next: String? = null,
) {
    val today: GlanceDay? get() = days.firstOrNull()

    companion object {
        val EMPTY = Glance(emptyList(), null, 0L)
    }
}
