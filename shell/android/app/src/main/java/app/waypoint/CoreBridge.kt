package app.waypoint

import android.os.Handler
import android.os.Looper
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue

/** The action codes of jni.c's KINDS table, in its order. */
object Act {
    const val FIELD_CHANGED = 0
    const val FIELD_ENTER = 1
    const val SHOW_VIEW = 2
    const val PREVIOUS_DAY = 3
    const val NEXT_DAY = 4
    const val TODAY = 5
    const val OPEN_TASK = 6
    const val CLOSE_TASK = 7
    const val OPEN_PANEL = 8
    const val CLOSE_PANEL = 9
    const val OPEN_NOTE = 10
    const val CLOSE_NOTE = 11
    const val SET_ICON = 12
    const val SET_PRIORITY = 13
    const val TICK = 14
    const val UNTICK = 15
    const val DELETE_TASK = 16
    const val PUT_ON_TODO = 17
    const val PUT_ON_DAY = 18
    const val SET_START = 19
    const val CLEAR_START = 20
    const val TICK_STEP = 21
    const val UNTICK_STEP = 22
    const val DELETE_STEP = 23
    const val MOVE_STEP = 24
    const val CHANGE_FOLDER_TAPPED = 25
    const val CHANGE_FOLDER = 26
    const val MOVE_TO_NEXT_DAY = 27
    const val START_TIMER = 28
    const val STOP_TIMER = 29
    const val STILL_WORKING = 30
    const val STOP_NOW = 31
    const val SAVE_MINUTES_SPENT = 32
    const val UNDO = 33
    const val USE_USUAL = 34
    const val KEEP_LENGTH = 35
    const val FOLDER_CHANGED = 36
    const val TIME_PASSED = 37
    /** id: today's Anytime, today as the core thread's clock reads it (3.6). */
    const val PUT_ON_TODAY = 38
    /** id, id2 = before, flag = has before (3.6, a drag). */
    const val DROP_ON_TODO = 39
    /** id, day, n = part, id2 = before, flag = has before (3.6, a drag). */
    const val DROP_ON_DAY = 40
    /** text = title, text2 = reason (3.11, 4.5). */
    const val ADD_SUGGESTION = 41
    const val TAKE_BACK_SUGGESTION = 42
    const val SHOW_OTHER_SUGGESTIONS = 43
    /** id: the card's fold controls (10.7). */
    const val FOLD_STEPS = 44
    const val UNFOLD_STEPS = 45
    /** id = step, text = icon (3.8). */
    const val SET_STEP_ICON = 46
    /** text = the file to write the export text to (12.1, Exporter). */
    const val EXPORT = 47
    /** The Month view (10.9). */
    const val PREVIOUS_MONTH = 48
    const val NEXT_MONTH = 49
    const val THIS_MONTH = 50
    /** day: a day of the month shown, in the Day view. */
    const val SHOW_DAY = 51
    /** flag = on a day: day ("" = today), n = part; else the To-do list (3.12). */
    const val OPEN_ADD = 52
    /** text = icon. */
    const val ADD_SET_ICON = 53
    /** n = prio. */
    const val ADD_SET_PRIORITY = 54
    const val ADD_PUT_ON_TODO = 55
    /** day, n = part. */
    const val ADD_PUT_ON_DAY = 56
    /** n = minutes after midnight. */
    const val ADD_SET_START = 57
    const val ADD_CLEAR_START = 58
    /** n = the draft step's key. */
    const val ADD_DELETE_STEP = 59
    const val ADD_SAVE = 60
    const val ADD_CANCEL = 61

    /** 6.6: Save of "How long did it take?": id = task, stamp.l = typed_done. */
    const val SAVE_TYPED_MINUTES = 62
}

/**
 * One user action or host event (shell/windows/src/action.h): what the
 * user used, as the screen showed it.  Only the fields its kind names are
 * read.
 */
data class Action(
    val kind: Int,
    val field: Field = Field(0),
    val id: String? = null,
    val id2: String? = null,
    val day: String? = null,
    val n: Int = 0,
    val flag: Boolean = false,
    val undoField: Int = 0,
    val stamp: Stamp = Stamp(0, 0, ""),
    val text: String? = null,
    val text2: String? = null,
)

/**
 * The UI thread's side of the core thread (STYLE.md CONV-12; README.md).
 * The core runs on a native thread of its own for the life of the
 * process; this object posts actions to it and holds the newest screen
 * it sent back.  Every function here runs on the main thread; the core
 * thread's only call is [onWake], which posts to the main looper.
 */
object CoreBridge {
    private val main = Handler(Looper.getMainLooper())
    private var started = false

    /** The newest screen; null before the first. */
    var snapshot by mutableStateOf<Snapshot?>(null)
        private set

    /** Number of the last action posted. */
    var lastSent = 0L
        private set

    /** True when an action the user did is not yet in the screen shown. */
    val waiting: Boolean get() = (snapshot?.seq ?: 0L) < lastSent

    /** Loads the library and starts the core thread, once per process; the
     *  core thread gives `deviceName` to the core after each open (1.15). */
    fun start(dir: String, defaultFolder: String?, deviceName: String? = null): Boolean {
        if (started) return true
        System.loadLibrary("waypoint")
        started = nativeStart(dir, defaultFolder, deviceName)
        return started
    }

    fun post(a: Action) {
        if (!started) return
        val seq = nativePost(
            a.kind, a.field.kind, a.field.item, a.field.index, a.id, a.id2, a.day, a.n, a.flag,
            a.undoField, a.stamp.l, a.stamp.c, a.stamp.d, a.text, a.text2,
        )
        if (seq != 0L) lastSent = seq
    }

    fun post(kind: Int, id: String? = null) = post(Action(kind, id = id))

    /** Called on the main thread with each new screen (WaypointApp: the widget and the reminders). */
    var onScreen: ((Snapshot) -> Unit)? = null

    /** Takes the newest screen from the bridge, if one came. */
    private fun pull() {
        val bytes = nativeTakeScreen() ?: return
        val snap = ScreenCodec.decode(bytes)
        snapshot = snap
        FolderWatch.follow(nativeWatchFolder())
        onScreen?.invoke(snap)
        Exporter.onResult(nativeExportResult())
    }

    /** Called on the core thread after it put a screen. */
    @JvmStatic
    fun onWake() {
        main.post { pull() }
    }

    @JvmStatic private external fun nativeStart(
        dir: String, defaultFolder: String?, deviceName: String?,
    ): Boolean

    @JvmStatic private external fun nativePost(
        kind: Int, fieldKind: Int, fieldItem: String?, fieldIndex: Int, id: String?, id2: String?,
        day: String?, n: Int, flag: Boolean, undoField: Int, stampL: Long, stampC: Long,
        stampD: String?, text: String?, text2: String?,
    ): Long

    @JvmStatic private external fun nativeTakeScreen(): ByteArray?

    /** The last export (12.1) as of the last screen taken: its action's number when written, minus it when not, 0 none. */
    @JvmStatic private external fun nativeExportResult(): Long

    /** The folder of the last screen taken, to watch (1.8); null when none. */
    @JvmStatic private external fun nativeWatchFolder(): String?
}
