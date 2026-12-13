package app.waypoint

import android.content.Context
import android.net.Uri
import android.os.Handler
import android.os.Looper
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import java.io.File
import java.time.LocalDate

/**
 * Settings "Export…" (spec 12.1).  The user picks where to save (the
 * system's "create document" screen, so any folder or cloud drive the
 * phone offers); the core thread writes the export text into the app's
 * cache folder; then this copies it to the place the user picked, on a
 * thread of its own, and Settings says "Exported" or "Could not export".
 * Every function here runs on the main thread.
 */
object Exporter {
    const val EXPORTED = "Exported"
    const val FAILED = "Could not export"

    /** What Settings says under "Export…"; null when nothing. */
    var note by mutableStateOf<String?>(null)
        private set

    private val main = Handler(Looper.getMainLooper())
    private var waiting = 0L
    private var target: Uri? = null
    private var file: File? = null
    private var app: Context? = null

    /** The name the save screen offers (12.1). */
    fun suggestedName(): String = "Waypoint ${LocalDate.now()}.csv"

    /** The user chose `uri` (null: cancelled, nothing happens). */
    fun start(context: Context, uri: Uri?) {
        if (uri == null) return
        val f = File(context.cacheDir, "export.csv")
        app = context.applicationContext
        target = uri
        file = f
        note = null
        val before = CoreBridge.lastSent
        CoreBridge.post(Action(Act.EXPORT, text = f.absolutePath))
        waiting = if (CoreBridge.lastSent != before) CoreBridge.lastSent else 0L
        if (waiting == 0L) note = FAILED
    }

    /** After each screen: `result` as CoreBridge's nativeExportResult gives it. */
    fun onResult(result: Long) {
        if (waiting == 0L || kotlin.math.abs(result) < waiting) return
        val ok = result == waiting
        waiting = 0L
        val f = file
        val uri = target
        val context = app
        if (!ok || f == null || uri == null || context == null) {
            note = FAILED
            return
        }
        Thread {
            val copied = runCatching {
                val out = context.contentResolver.openOutputStream(uri, "wt") ?: error("no stream")
                out.use { o -> f.inputStream().use { it.copyTo(o) } }
            }.isSuccess
            f.delete()
            main.post { note = if (copied) EXPORTED else FAILED }
        }.start()
    }

    /** Leaving Settings: the note was said. */
    fun forget() {
        if (waiting == 0L) note = null
    }
}
