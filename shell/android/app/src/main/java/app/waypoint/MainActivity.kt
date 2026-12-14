package app.waypoint

import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Environment
import android.provider.DocumentsContract
import android.provider.Settings
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import app.waypoint.ui.App
import app.waypoint.ui.Labels
import app.waypoint.ui.Message
import app.waypoint.ui.WaypointTheme

class MainActivity : ComponentActivity() {
    /** Tests set this to draw the dark theme; null follows the system. */
    companion object {
        var darkOverride by mutableStateOf<Boolean?>(null)

        /** From the widget or a reminder: show today, and the task view of the extra "task" if there is one. */
        const val ACTION_OPEN = "app.waypoint.action.OPEN"
        /** From the widget's "+": show today with the "+" sheet open. */
        const val ACTION_ADD = "app.waypoint.action.ADD"

        /** Count of ACTION_OPEN and ACTION_ADD, for ui/App.kt. */
        var opened by mutableStateOf(0)
            private set
    }

    private val askNotifications = registerForActivityResult(ActivityResultContracts.RequestPermission()) { }

    private val pickFolder = registerForActivityResult(ActivityResultContracts.OpenDocumentTree()) { uri ->
        // A cancelled picker is reported as nothing more (waypoint.h, 3.10).
        val path = uri?.let { treePath(it) } ?: return@registerForActivityResult
        CoreBridge.post(Action(Act.CHANGE_FOLDER, text = path))
    }

    /** Settings "Export…" (12.1): where to save; cancelled is nothing. */
    private val saveExport = registerForActivityResult(ActivityResultContracts.CreateDocument("text/csv")) { uri ->
        Exporter.start(this, uri)
    }

    private fun export() {
        runCatching { saveExport.launch(Exporter.suggestedName()) }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        if (savedInstanceState == null) open(intent)
        askForNotificationsOnce()
        setContent {
            val dark = darkOverride
            val content = @androidx.compose.runtime.Composable {
                val snap = CoreBridge.snapshot
                when {
                    snap == null -> Message(null)
                    snap.status != Status.OK -> {
                        // The app must end: at once, or after showing the text (waypoint.h).
                        if (snap.exitMessage == null) androidx.compose.runtime.LaunchedEffect(snap) { end() } else Message(snap.exitMessage, Labels.CLOSE) { end() }
                    }
                    else -> App(snap.screen!!, ::changeFolder, ::export)
                }
            }
            if (dark != null) WaypointTheme(dark) { content() } else WaypointTheme { content() }
        }
    }

    /** "Change" sent the user to grant all-files access; the picker follows on return. */
    private var askedForAccess = false

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        if (intent.action == Updater.ACTION_STATUS) Updater.onStatus(this, intent)
        open(intent)
    }

    private fun open(intent: Intent?) {
        if (intent == null || (intent.action != ACTION_OPEN && intent.action != ACTION_ADD)) return
        CoreBridge.post(Action(Act.SHOW_VIEW, n = View.DAY))
        CoreBridge.post(Act.TODAY)
        opened++
        // 3.12: the add sheet on today's Anytime.
        if (intent.action == ACTION_ADD) CoreBridge.post(Action(Act.OPEN_ADD, flag = true, day = "", n = 0))
        intent.getStringExtra(Reminding.EXTRA_TASK)?.let { CoreBridge.post(Act.OPEN_TASK, it) }
    }

    /** Reminders are on by default (Reminders.kt): Android 13 and later ask once whether the app may notify. */
    private fun askForNotificationsOnce() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU || Reminding.canNotify(this)) return
        val shell = getSharedPreferences("reminders", MODE_PRIVATE)
        if (shell.getBoolean("askedNotify", false)) return
        shell.edit().putBoolean("askedNotify", true).apply()
        runCatching { askNotifications.launch(android.Manifest.permission.POST_NOTIFICATIONS) }
    }

    override fun onResume() {
        super.onResume()
        // Files may have come in through sync while the app was away.
        CoreBridge.post(Act.FOLDER_CHANGED)
        if (askedForAccess) {
            askedForAccess = false
            if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R || Environment.isExternalStorageManager()) {
                runCatching { pickFolder.launch(null) }
            }
        }
    }

    private fun end() {
        finishAndRemoveTask()
        android.os.Process.killProcess(android.os.Process.myPid())
    }

    /**
     * After "Change" (3.10): the core needs a path it can open, so the app
     * asks for all-files access first (spec/STACK.md open point 1), then
     * shows the system's folder picker.
     */
    private fun changeFolder() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R && !Environment.isExternalStorageManager()) {
            val intent = Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:$packageName"))
            askedForAccess = runCatching { startActivity(intent) }.isSuccess
            return
        }
        runCatching { pickFolder.launch(null) }
    }

    /** The absolute path of a folder the picker chose on local storage, or null. */
    private fun treePath(uri: Uri): String? {
        val doc = runCatching { DocumentsContract.getTreeDocumentId(uri) }.getOrNull() ?: return null
        if (uri.authority != "com.android.externalstorage.documents") return null
        val volume = doc.substringBefore(':')
        val rest = doc.substringAfter(':', "")
        val root = if (volume == "primary") Environment.getExternalStorageDirectory().absolutePath
        else "/storage/$volume"
        return if (rest.isEmpty()) root else "$root/$rest"
    }
}
