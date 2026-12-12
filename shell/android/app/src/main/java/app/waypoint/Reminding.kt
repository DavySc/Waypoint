package app.waypoint

import android.Manifest
import android.app.AlarmManager
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.SharedPreferences
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.os.Handler
import android.os.Looper
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import java.time.LocalDate
import java.time.ZoneId

/*
 * Reminder notifications (README.md "Widget and reminders").  The rules
 * are ReminderPlan's; this file keeps the user's choices, posts what is
 * due and sets one alarm for the next reminder or the next local
 * midnight, whichever comes first.  Every new glance reschedules.  The
 * alarm (and a restart of the phone) starts the process, which starts
 * the core: the alarm then tells the core that time passed, waits for
 * the screen and posts what fell due since the last check.  Runs on the
 * main thread only.
 */
object Reminding {
    const val CHANNEL = "reminders"
    const val ACTION_ALARM = "app.waypoint.action.REMIND"
    const val ACTION_DO = "app.waypoint.action.REMIND_DO"
    const val EXTRA_ACT = "act"
    const val EXTRA_TASK = "task"
    const val EXTRA_NOTIFICATION = "notification"

    private val main = Handler(Looper.getMainLooper())
    private var store: SharedPreferences? = null

    /** The choices of Settings > Reminders. */
    var prefs by mutableStateOf(ReminderPrefs())
        private set

    /** The newest glance, null before the first screen. */
    private var glance: Glance? = null

    /** Alarms waiting for the first screen of a fresh process. */
    private val waiting = ArrayList<() -> Unit>()

    fun init(context: Context) {
        val s = context.getSharedPreferences("reminders", Context.MODE_PRIVATE)
        store = s
        val d = ReminderPrefs()
        prefs = ReminderPrefs(
            before = s.getBoolean("before", d.before),
            beforeMinutes = s.getInt("beforeMinutes", d.beforeMinutes),
            atStart = s.getBoolean("atStart", d.atStart),
            timeUp = s.getBoolean("timeUp", d.timeUp),
            parts = List(3) { s.getBoolean("part$it", d.parts[it]) },
            partTimes = List(3) { s.getInt("partTime$it", d.partTimes[it]) },
        )
        // A first start delivers nothing from before it.
        if (!s.contains("delivered")) s.edit().putLong("delivered", System.currentTimeMillis()).apply()
        val nm = context.getSystemService(NotificationManager::class.java)
        nm.createNotificationChannel(
            NotificationChannel(CHANNEL, "Reminders", NotificationManager.IMPORTANCE_HIGH).apply {
                description = "Before and when tasks start, when a timer's time is up, and each part of the day"
            },
        )
    }

    fun set(context: Context, p: ReminderPrefs) {
        prefs = p
        store?.edit()?.apply {
            putBoolean("before", p.before)
            putInt("beforeMinutes", p.beforeMinutes)
            putBoolean("atStart", p.atStart)
            putBoolean("timeUp", p.timeUp)
            for (i in 0..2) {
                putBoolean("part$i", p.parts[i])
                putInt("partTime$i", p.partTimes[i])
            }
            apply()
        }
        reschedule(context)
    }

    /** A new screen came: plan again when its glance changed. */
    fun onGlance(context: Context, g: Glance) {
        val changed = g != glance
        glance = g
        if (changed) reschedule(context)
        if (waiting.isNotEmpty()) {
            val w = ArrayList(waiting)
            waiting.clear()
            w.forEach { it() }
        }
    }

    /** Runs [then] once a glance is known (at once, or after the first screen, or after [timeoutMs]). */
    fun whenReady(timeoutMs: Long, then: () -> Unit) {
        if (glance != null) {
            then()
            return
        }
        var done = false
        val once = { if (!done) { done = true; then() } }
        waiting += once
        main.postDelayed({ waiting.remove(once); once() }, timeoutMs)
    }

    /** Runs [then] once the core has sent the screen after the last action posted, or after [timeoutMs]. */
    fun whenApplied(timeoutMs: Long, then: () -> Unit) {
        val until = System.currentTimeMillis() + timeoutMs
        fun check() {
            if (!CoreBridge.waiting || System.currentTimeMillis() >= until) then() else main.postDelayed(::check, 100)
        }
        check()
    }

    /** Posts what fell due since the last check, then sets the alarm for the next one. */
    fun reschedule(context: Context) {
        val g = glance ?: return
        val s = store ?: return
        val now = System.currentTimeMillis()
        val all = ReminderPlan.plan(g, prefs, ZoneId.systemDefault())
        val delivered = s.getLong("delivered", now)
        for (r in ReminderPlan.due(all, minOf(delivered, now), now)) post(context, r)
        s.edit().putLong("delivered", now).apply()
        val midnight = LocalDate.now().plusDays(1).atStartOfDay(ZoneId.systemDefault()).toInstant().toEpochMilli()
        val next = minOf(ReminderPlan.next(all, now) ?: Long.MAX_VALUE, midnight)
        setAlarm(context, next)
    }

    private fun setAlarm(context: Context, at: Long) {
        val am = context.getSystemService(AlarmManager::class.java)
        val pi = PendingIntent.getBroadcast(
            context, 0, Intent(context, ReminderReceiver::class.java).setAction(ACTION_ALARM),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT,
        )
        val exact = Build.VERSION.SDK_INT < Build.VERSION_CODES.S || am.canScheduleExactAlarms()
        if (exact) am.setExactAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, at, pi)
        else am.setAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, at, pi)
    }

    fun canNotify(context: Context): Boolean =
        Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU ||
            context.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED

    private fun post(context: Context, r: Reminder) {
        if (!canNotify(context)) return
        val id = r.key.hashCode()
        val b = Notification.Builder(context, CHANNEL)
            .setSmallIcon(R.drawable.ic_notify)
            .setContentTitle(r.title)
            .setContentText(r.text)
            .setStyle(Notification.BigTextStyle().bigText(r.text))
            .setWhen(r.at)
            .setShowWhen(true)
            .setAutoCancel(true)
            .setCategory(Notification.CATEGORY_REMINDER)
            .setContentIntent(openApp(context, r.task, "n:${r.key}"))
        val task = r.task
        if (task != null) {
            if (r.kind == ReminderKind.TIME_UP) b.addAction(action(context, "Stop", Act.STOP_TIMER, task, id))
            else b.addAction(action(context, "Start", Act.START_TIMER, task, id))
            b.addAction(action(context, "Done", Act.TICK, task, id))
            // Done, then the next task's timer: one tap from one task to the next.
            r.next?.let { b.addAction(action(context, "Start next", Act.START_TIMER, it, id)) }
        }
        context.getSystemService(NotificationManager::class.java).notify(id, b.build())
    }

    private fun action(context: Context, label: String, act: Int, task: String, id: Int): Notification.Action {
        val intent = Intent(context, ReminderReceiver::class.java).setAction(ACTION_DO)
            .setData(Uri.parse("waypoint://remind/$act/$task/$id"))
            .putExtra(EXTRA_ACT, act).putExtra(EXTRA_TASK, task).putExtra(EXTRA_NOTIFICATION, id)
        val pi = PendingIntent.getBroadcast(context, 0, intent, PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT)
        return Notification.Action.Builder(null, label, pi).build()
    }

    /** Opens the app on today, with [task]'s task view open when not null. [tag] keeps the intents apart. */
    fun openApp(context: Context, task: String?, tag: String): PendingIntent {
        val intent = Intent(context, MainActivity::class.java).setAction(MainActivity.ACTION_OPEN)
            .setData(Uri.parse("waypoint://open/" + Uri.encode(tag)))
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_SINGLE_TOP)
        if (task != null) intent.putExtra(EXTRA_TASK, task)
        return PendingIntent.getActivity(context, 0, intent, PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT)
    }
}

/**
 * The reminder alarm, the phone's restart and an app update (each starts
 * the process and with it the core), and the buttons of a notification.
 */
class ReminderReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        when (intent.action) {
            Reminding.ACTION_DO -> {
                val act = intent.getIntExtra(Reminding.EXTRA_ACT, -1)
                val task = intent.getStringExtra(Reminding.EXTRA_TASK) ?: return
                context.getSystemService(NotificationManager::class.java)
                    .cancel(intent.getIntExtra(Reminding.EXTRA_NOTIFICATION, 0))
                if (act != Act.START_TIMER && act != Act.STOP_TIMER && act != Act.TICK) return
                // Keep the process until the core has carried the action out (and written it).
                val pending = goAsync()
                Reminding.whenReady(8_000) {
                    CoreBridge.post(Action(act, id = task))
                    Reminding.whenApplied(8_000) { pending.finish() }
                }
            }
            else -> {
                // The date may have changed while no process ran (9.1).
                CoreBridge.post(Act.TIME_PASSED)
                val pending = goAsync()
                Reminding.whenReady(8_000) {
                    Reminding.reschedule(context.applicationContext)
                    pending.finish()
                }
            }
        }
    }
}
