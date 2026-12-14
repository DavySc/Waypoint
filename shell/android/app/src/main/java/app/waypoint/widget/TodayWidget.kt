package app.waypoint.widget

import android.app.PendingIntent
import android.appwidget.AppWidgetManager
import android.appwidget.AppWidgetProvider
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import android.os.SystemClock
import android.view.View
import android.widget.RemoteViews
import app.waypoint.Act
import app.waypoint.Action
import app.waypoint.Colour
import app.waypoint.CoreBridge
import app.waypoint.Glance
import app.waypoint.GlanceTask
import app.waypoint.R
import app.waypoint.Reminding
import app.waypoint.Timer
import app.waypoint.WpText
import app.waypoint.ui.Colours
import app.waypoint.ui.DarkColours
import app.waypoint.ui.LightColours
import app.waypoint.ui.iconFamilyOf
import java.time.LocalTime

/*
 * The Today widget on the home screen (README.md "Widget and reminders").
 * It draws the glance (10.8) of the newest screen, in the app's palette
 * and its light or dark choice, with RemoteViews: what WidgetPick chose,
 * tick controls for tasks and steps, Start or Stop on the top card, and
 * taps that open the app on today or on a task.  Its controls post the
 * same actions as the app's; every new screen redraws it.
 */
class TodayWidget : AppWidgetProvider() {
    override fun onUpdate(context: Context, manager: AppWidgetManager, ids: IntArray) {
        val pending = goAsync()
        Reminding.whenReady(8_000) {
            drawAll(context.applicationContext)
            pending.finish()
        }
    }

    override fun onAppWidgetOptionsChanged(context: Context, manager: AppWidgetManager, id: Int, options: Bundle) {
        draw(context, manager, id, last)
    }

    override fun onReceive(context: Context, intent: Intent) {
        if (intent.action != ACTION_DO) {
            super.onReceive(context, intent)
            return
        }
        val act = intent.getIntExtra(EXTRA_ACT, -1)
        val id = intent.getStringExtra(EXTRA_ID) ?: return
        if (act !in ACTS) return
        // Keep the process until the core has carried it out; the new screen redraws.
        val pending = goAsync()
        Reminding.whenReady(8_000) {
            CoreBridge.post(Action(act, id = id))
            Reminding.whenApplied(8_000) { pending.finish() }
        }
    }

    companion object {
        private const val ACTION_DO = "app.waypoint.action.WIDGET_DO"
        private const val EXTRA_ACT = "act"
        private const val EXTRA_ID = "id"
        private val ACTS = setOf(Act.TICK, Act.TICK_STEP, Act.UNTICK_STEP, Act.START_TIMER, Act.STOP_TIMER)

        /** The glance drawn last. */
        private var last: Glance = Glance.EMPTY

        /** A new screen: redraw when its glance changed. */
        fun onGlance(context: Context, g: Glance) {
            if (g == last) return
            last = g
            drawAll(context)
        }

        private fun drawAll(context: Context) {
            val manager = AppWidgetManager.getInstance(context)
            for (id in manager.getAppWidgetIds(ComponentName(context, TodayWidget::class.java))) {
                draw(context, manager, id, last)
            }
        }

        private fun draw(context: Context, manager: AppWidgetManager, id: Int, g: Glance) {
            val opts = manager.getAppWidgetOptions(id)
            val height = opts.getInt(AppWidgetManager.OPTION_APPWIDGET_MAX_HEIGHT, 220)
            manager.updateAppWidget(id, views(context, g, height, dark(context), LocalTime.now(), System.currentTimeMillis()))
        }

        /** The app's light or dark choice (ui/Theme.kt ThemeChoice). */
        private fun dark(context: Context) =
            context.getSharedPreferences("shell", Context.MODE_PRIVATE).getBoolean("dark", false)

        /** The whole widget for a glance, [heightDp] high. Public for the smoke test's pictures. */
        fun views(context: Context, g: Glance, heightDp: Int, dark: Boolean, time: LocalTime, nowMs: Long): RemoteViews {
            val c = if (dark) DarkColours else LightColours
            val v = RemoteViews(context.packageName, R.layout.widget_today)
            tint(v, R.id.bg, c.bg)
            val today = g.today
            v.setTextViewText(R.id.weekday, today?.weekday ?: "Waypoint")
            v.setTextColor(R.id.weekday, c.text)
            val date = today?.date?.substringBeforeLast(' ') ?: ""
            v.setTextViewText(R.id.date, listOf(date, today?.dayLine?.text ?: "").filter { it.isNotEmpty() }.joinToString(" · "))
            v.setTextColor(R.id.date, if (today?.dayLine?.colour == Colour.AMBER) c.warn else c.muted)
            v.setOnClickPendingIntent(R.id.header, Reminding.openApp(context, null, "w:day"))
            tint(v, R.id.add_bg, c.well)
            tint(v, R.id.add_icon, c.text)
            v.setOnClickPendingIntent(R.id.add, openAdd(context))

            // Header ~56, top card ~64 (+30 a step), padding 28; a row unit is 22 dp.
            val stepsShown = if (heightDp >= 300) 3 else if (heightDp >= 240) 2 else 0
            val pick = WidgetPick.pick(g, time.hour * 60 + time.minute, 0)
            val top = pick.top
            val steps = top?.steps?.take(stepsShown).orEmpty()
            val space = (heightDp - 56 - 28 - (if (top != null) 74 + steps.size * 30 else 0)) / 22
            val rows = WidgetPick.pick(g, time.hour * 60 + time.minute, maxOf(space, 0)).rows

            if (top == null) {
                v.setViewVisibility(R.id.now, View.GONE)
                v.setViewVisibility(R.id.empty, View.VISIBLE)
                v.setTextViewText(R.id.empty, if (today == null) "Open Waypoint to see your day" else "Nothing left for today")
                v.setTextColor(R.id.empty, c.muted)
                v.setOnClickPendingIntent(R.id.empty, Reminding.openApp(context, null, "w:empty"))
            } else {
                drawTop(context, v, c, top, pick.running, g.runStart, nowMs, steps)
            }
            v.removeAllViews(R.id.rows)
            for (r in rows) v.addView(R.id.rows, row(context, c, r))
            return v
        }

        private fun drawTop(
            context: Context, v: RemoteViews, c: Colours, t: GlanceTask, running: Boolean, runStart: Long, nowMs: Long,
            steps: List<app.waypoint.GlanceStep>,
        ) {
            v.setViewVisibility(R.id.now, View.VISIBLE)
            v.setViewVisibility(R.id.empty, View.GONE)
            tint(v, R.id.now_bg, if (running) c.raised else c.card)
            icon(v, R.id.now_dot, R.id.now_icon, t.icon, c)
            v.setTextViewText(R.id.now_label, if (running) "NOW" else "NEXT")
            v.setTextColor(R.id.now_label, if (running) c.accent else c.muted)
            v.setTextViewText(R.id.now_title, t.title)
            v.setTextColor(R.id.now_title, c.text)
            v.setTextViewText(R.id.now_line, t.line)
            v.setTextColor(R.id.now_line, colourOf(t.texts.firstOrNull { it.colour == Colour.AMBER }, c))
            v.setOnClickPendingIntent(R.id.now, Reminding.openApp(context, t.task, "w:task:${t.task}"))
            if (running && runStart > 0) {
                // 10.4: counts down while the length is not used up, else up.
                val left = runStart + t.len * 60_000L - nowMs
                val down = t.len > 0 && left > 0
                val base = SystemClock.elapsedRealtime() + (if (down) left else runStart - nowMs)
                v.setChronometer(R.id.now_timer, base, null, true)
                v.setChronometerCountDown(R.id.now_timer, down)
                v.setTextColor(R.id.now_timer, if (t.len > 0 && !down) c.warn else c.text)
                v.setViewVisibility(R.id.now_timer, View.VISIBLE)
            } else {
                v.setViewVisibility(R.id.now_timer, View.GONE)
            }
            if (t.timer == Timer.NONE) {
                v.setViewVisibility(R.id.now_button, View.GONE)
            } else {
                v.setViewVisibility(R.id.now_button, View.VISIBLE)
                val stop = t.timer == Timer.STOP
                tint(v, R.id.now_button_bg, c.accent)
                v.setImageViewResource(R.id.now_button_icon, if (stop) R.drawable.w_icon_stop else R.drawable.w_icon_play)
                tint(v, R.id.now_button_icon, c.onAccent)
                v.setContentDescription(R.id.now_button, if (stop) "Stop" else "Start")
                v.setOnClickPendingIntent(R.id.now_button, act(context, if (stop) Act.STOP_TIMER else Act.START_TIMER, t.task))
            }
            // Done (3.4): on the running card it also ends the timer.
            tint(v, R.id.now_tick_icon, c.text)
            v.setContentDescription(R.id.now_tick, "Done")
            v.setOnClickPendingIntent(R.id.now_tick, act(context, Act.TICK, t.task))
            v.removeAllViews(R.id.now_steps)
            for (s in steps) {
                val r = RemoteViews(context.packageName, R.layout.widget_step)
                r.setImageViewResource(R.id.icon, iconRes(s.icon))
                tint(r, R.id.icon, c.muted)
                r.setTextViewText(R.id.title, s.title)
                r.setTextColor(R.id.title, if (s.ticked) c.muted else c.text)
                r.setImageViewResource(R.id.tick_icon, if (s.ticked) R.drawable.w_ticked else R.drawable.w_ring)
                tint(r, R.id.tick_icon, if (s.ticked) c.muted else c.text)
                r.setContentDescription(R.id.tick, if (s.ticked) "Untick ${s.title}" else "Tick ${s.title}")
                r.setOnClickPendingIntent(R.id.tick, act(context, if (s.ticked) Act.UNTICK_STEP else Act.TICK_STEP, s.step))
                v.addView(R.id.now_steps, r)
            }
        }

        private fun row(context: Context, c: Colours, r: WidgetPick.Row): RemoteViews = when (r) {
            is WidgetPick.Row.Part -> RemoteViews(context.packageName, R.layout.widget_part).also {
                tint(it, R.id.pill, c.parts[r.part])
                it.setTextViewText(R.id.heading, WidgetPick.PARTS[r.part].uppercase())
                it.setTextColor(R.id.heading, c.text)
            }
            is WidgetPick.Row.More -> RemoteViews(context.packageName, R.layout.widget_more).also {
                it.setTextViewText(R.id.more, "+ ${r.count} more")
                it.setTextColor(R.id.more, c.muted)
                it.setOnClickPendingIntent(R.id.more, Reminding.openApp(context, null, "w:more"))
            }
            is WidgetPick.Row.Task -> RemoteViews(context.packageName, R.layout.widget_row).also {
                val t = r.task
                icon(it, R.id.dot, R.id.icon, t.icon, c)
                it.setTextViewText(R.id.title, t.title)
                it.setTextColor(R.id.title, c.text)
                it.setTextViewText(R.id.line, t.line)
                it.setViewVisibility(R.id.line, if (t.line.isEmpty()) View.GONE else View.VISIBLE)
                it.setTextColor(R.id.line, colourOf(t.texts.firstOrNull { x -> x.colour == Colour.AMBER }, c))
                tint(it, R.id.tick_icon, c.text)
                it.setContentDescription(R.id.tick, "Tick ${t.title}")
                it.setOnClickPendingIntent(R.id.tick, act(context, Act.TICK, t.task))
                it.setOnClickPendingIntent(R.id.row, Reminding.openApp(context, t.task, "w:task:${t.task}"))
            }
        }

        private fun colourOf(amber: WpText?, c: Colours) = if (amber != null) c.warn else c.muted

        private fun icon(v: RemoteViews, dot: Int, icon: Int, name: String, c: Colours) {
            val f = iconFamilyOf(name)
            tint(v, dot, c.tintBg[f])
            v.setImageViewResource(icon, iconRes(name))
            tint(v, icon, c.tintFg[f])
        }

        private fun tint(v: RemoteViews, id: Int, argb: Int) = v.setInt(id, "setColorFilter", argb)

        private fun iconRes(name: String) = when (name) {
            "code" -> R.drawable.w_icon_code
            "cards" -> R.drawable.w_icon_cards
            "ask" -> R.drawable.w_icon_ask
            "run" -> R.drawable.w_icon_run
            "home" -> R.drawable.w_icon_home
            "mail" -> R.drawable.w_icon_mail
            "phone" -> R.drawable.w_icon_phone
            "shop" -> R.drawable.w_icon_shop
            "book" -> R.drawable.w_icon_book
            "health" -> R.drawable.w_icon_health
            "people" -> R.drawable.w_icon_people
            else -> R.drawable.w_icon_task
        }

        private fun act(context: Context, act: Int, id: String): PendingIntent {
            val i = Intent(context, TodayWidget::class.java).setAction(ACTION_DO)
                .setData(Uri.parse("waypoint://widget/$act/" + Uri.encode(id)))
                .putExtra(EXTRA_ACT, act).putExtra(EXTRA_ID, id)
            return PendingIntent.getBroadcast(context, 0, i, PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT)
        }

        private fun openAdd(context: Context): PendingIntent {
            val i = Intent(context, app.waypoint.MainActivity::class.java).setAction(app.waypoint.MainActivity.ACTION_ADD)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_SINGLE_TOP)
            return PendingIntent.getActivity(context, 1, i, PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT)
        }
    }
}
