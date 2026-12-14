package app.waypoint

import android.app.Application
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.Build
import android.provider.Settings

/**
 * The process: starts the core thread once (it lives as long as the app,
 * STYLE.md CONV-12), and tells the core when the date, the time zone or
 * the clock changes (waypoint.h, wp_time_passed).
 */
class WaypointApp : Application() {
    /** 1.15: the name the user gave the phone, else its model. */
    private fun deviceName(): String? =
        runCatching { Settings.Global.getString(contentResolver, Settings.Global.DEVICE_NAME) }
            .getOrNull()?.takeIf { it.isNotBlank() } ?: Build.MODEL

    override fun onCreate() {
        super.onCreate()
        app.waypoint.ui.ThemeChoice.init(this)
        // App-private storage (1.2) and the default folder `logs` (1.1) are
        // in the app's own files directory.
        Reminding.init(this)
        CoreBridge.onScreen = { snap ->
            val g = snap.screen?.glance
            if (g != null) {
                Reminding.onGlance(this, g)
                app.waypoint.widget.TodayWidget.onGlance(this, g)
            }
        }
        CoreBridge.start(filesDir.absolutePath, null, deviceName())
        Updater.start(this)
        val filter = IntentFilter().apply {
            addAction(Intent.ACTION_TIME_CHANGED)
            addAction(Intent.ACTION_TIMEZONE_CHANGED)
            addAction(Intent.ACTION_DATE_CHANGED)
        }
        // System broadcasts; delivered on the main thread.
        registerReceiver(object : BroadcastReceiver() {
            override fun onReceive(context: Context, intent: Intent) {
                CoreBridge.post(Act.TIME_PASSED)
            }
        }, filter)
    }
}
