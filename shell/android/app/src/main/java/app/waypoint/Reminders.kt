package app.waypoint

import java.time.LocalDate
import java.time.LocalTime
import java.time.ZoneId

/*
 * The reminder rules (Davy, 2026-12-12: app-wide rules in Settings, as
 * Tiimo has them; no reminder time per task).  Pure: the glance, the
 * user's choices and a time zone in, the reminders out.  Reminding.kt
 * schedules and posts them; ReminderPlanTest.kt checks the rules.
 */

/** The choices of Settings > Reminders.  Every switch is on by default. */
data class ReminderPrefs(
    /** "Before a task": `beforeMinutes` before a start time. */
    val before: Boolean = true,
    val beforeMinutes: Int = 10,
    /** "When a task starts": at its start time. */
    val atStart: Boolean = true,
    /** "When the time is up": the running timer reaches the task's length. */
    val timeUp: Boolean = true,
    /** Morning, afternoon, evening: a nudge listing that part's open tasks. */
    val parts: List<Boolean> = listOf(true, true, true),
    /** Their times of day in minutes; each inside its part (2.1 partOf). */
    val partTimes: List<Int> = listOf(8 * 60, 13 * 60, 18 * 60),
) {
    companion object {
        /** The choices of the "before" control, in minutes. */
        val BEFORE_CHOICES = listOf(5, 10, 15, 30, 60)
        /** The range each part's nudge may be set in (partOf of 2.1). */
        val PART_RANGES = listOf(0..719, 720..1079, 1080..1439)
        val PART_NAMES = listOf("Morning", "Afternoon", "Evening")
    }
}

enum class ReminderKind { BEFORE, START, TIME_UP, PART }

/**
 * One notification due at [at] (ms since 1970).  [key] names it: the same
 * key is the same reminder, a changed start time or title makes a new one.
 * [task] is the task it is about (null for a part's nudge).
 */
data class Reminder(
    val at: Long,
    val kind: ReminderKind,
    val key: String,
    val task: String?,
    val title: String,
    val text: String,
    /** For TIME_UP: the task "Start next" starts (10.10), or null. */
    val next: String? = null,
)

object ReminderPlan {
    /** N as text (spec 0.4). */
    fun minutes(n: Int): String = when {
        n < 60 -> "$n min"
        n % 60 == 0 -> "${n / 60} h"
        else -> "${n / 60} h ${n % 60}"
    }

    /** The moment a time of day begins on a day, in [zone] (a skipped time moves on, as the clock does). */
    fun instant(day: String, minute: Int, zone: ZoneId): Long? {
        val date = runCatching { LocalDate.parse(day) }.getOrNull() ?: return null
        return date.atTime(LocalTime.of(minute / 60, minute % 60)).atZone(zone).toInstant().toEpochMilli()
    }

    /** Every reminder the glance gives, earliest first (then by key). */
    fun plan(g: Glance, p: ReminderPrefs, zone: ZoneId): List<Reminder> {
        val out = ArrayList<Reminder>()
        val running = g.running?.takeIf { !it.ticked }
        for (d in g.days) {
            for (t in d.tasks) {
                if (t.ticked || t.start < 0) continue
                val at = instant(d.day, t.start, zone) ?: continue
                val isRunning = running?.task == t.task
                if (p.before && p.beforeMinutes > 0 && !isRunning) {
                    out += Reminder(
                        at - p.beforeMinutes * 60_000L, ReminderKind.BEFORE,
                        "before:${t.task}:${d.day}:${t.start}:${p.beforeMinutes}", t.task,
                        "${t.title} in ${minutes(p.beforeMinutes)}", t.line,
                    )
                }
                if (p.atStart && !isRunning) {
                    out += Reminder(
                        at, ReminderKind.START, "start:${t.task}:${d.day}:${t.start}", t.task,
                        t.title, listOf("Starts now", t.line).filter { it.isNotEmpty() }.joinToString(" · "),
                    )
                }
            }
            for (part in 1..3) {
                if (!p.parts[part - 1]) continue
                val open = d.tasks.filter { it.part == part && !it.ticked }
                if (open.isEmpty()) continue
                val minute = p.partTimes[part - 1]
                val at = instant(d.day, minute, zone) ?: continue
                val count = if (open.size == 1) "1 task" else "${open.size} tasks"
                out += Reminder(
                    at, ReminderKind.PART, "part:${d.day}:$part:$minute", null,
                    "${ReminderPrefs.PART_NAMES[part - 1]} · $count", open.joinToString(", ") { it.title },
                )
            }
        }
        if (p.timeUp && running != null && running.len > 0 && g.runStart > 0) {
            out += Reminder(
                g.runStart + running.len * 60_000L, ReminderKind.TIME_UP,
                "up:${running.task}:${g.runStart}:${running.len}", running.task,
                running.title, "Time is up · ${minutes(running.len)}",
                // "Start next": the first open task of today after it (4.2 order, as 10.10).
                g.today?.tasks?.firstOrNull { !it.ticked && it.task != running.task }?.task,
            )
        }
        return out.sortedWith(compareBy({ it.at }, { it.key }))
    }

    /** The reminders due after [after] up to and including [now], none older than [stale] ms. */
    fun due(all: List<Reminder>, after: Long, now: Long, stale: Long = 15 * 60_000L): List<Reminder> =
        all.filter { it.at in (after + 1)..now && it.at > now - stale }

    /** When the next reminder after [now] is due, or null. */
    fun next(all: List<Reminder>, now: Long): Long? = all.firstOrNull { it.at > now }?.at
}
