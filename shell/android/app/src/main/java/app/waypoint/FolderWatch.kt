package app.waypoint

import android.os.Build
import android.os.FileObserver
import android.os.Handler
import android.os.Looper
import androidx.annotation.RequiresApi
import java.io.File

/**
 * Watches the shared folder (spec 1.8: a read pass runs whenever a file in
 * the folder changes), so that lines a sync tool brings in show at once
 * rather than at the next 30-second pass.  The folder is the one the core
 * last listed (jni.c, `nativeWatchFolder`); [follow] runs on the main
 * thread after every screen and re-arms the watch when the folder changes.
 * Events come on the observer's own thread and are passed to the main
 * thread as one FOLDER_CHANGED; more events before it is posted add none.
 */
internal object FolderWatch {
    private const val EVENTS = FileObserver.CLOSE_WRITE or FileObserver.MOVED_TO or
        FileObserver.MOVED_FROM or FileObserver.CREATE or FileObserver.DELETE

    private val main = Handler(Looper.getMainLooper())
    private var folder: String? = null
    private var observer: FileObserver? = null
    @Volatile private var pending = false

    fun follow(path: String?) {
        if (path == folder) return
        observer?.stopWatching()
        observer = null
        folder = path
        if (path == null) return
        observer = (if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) NewObserver(path) else OldObserver(path))
            .also { it.startWatching() }
    }

    private fun changed(name: String?) {
        // Logs only (1.1): a sync tool's temporary files come and go
        // before the rename that gives the log its name (MOVED_TO).
        if (name == null || !name.endsWith(".log") || pending) return
        pending = true
        main.post {
            pending = false
            CoreBridge.post(Act.FOLDER_CHANGED)
        }
    }

    @RequiresApi(Build.VERSION_CODES.Q)
    private class NewObserver(path: String) : FileObserver(File(path), EVENTS) {
        override fun onEvent(event: Int, path: String?) = changed(path)
    }

    /** Before Android 10 only the path constructor exists. */
    @Suppress("DEPRECATION")
    private class OldObserver(path: String) : FileObserver(path, EVENTS) {
        override fun onEvent(event: Int, path: String?) = changed(path)
    }
}
