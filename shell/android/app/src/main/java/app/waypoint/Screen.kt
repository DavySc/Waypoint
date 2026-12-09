package app.waypoint

/*
 * The screen the core returns (core/include/waypoint.h, section "What is
 * shown"), as immutable Kotlin values.  The UI draws exactly this; every
 * text in it comes from the core (spec/STACK.md).  Decoded from the bytes
 * of the native side by ScreenCodec.
 */

/** wp_view */
object View {
    const val DAY = 0
    const val TODO = 1
    const val SETTINGS = 2
}

/** wp_status */
object Status {
    const val OK = 0
    const val EXIT_ALREADY_RUNNING = 1
    const val EXIT_NO_LOCAL_DATA = 2
    const val RESTART = 3
    const val NO_MEMORY = 4
    const val INVALID_ARGUMENT = 5
}

/** wp_colour */
object Colour {
    const val PLAIN = 0
    const val AMBER = 1
    const val GREY = 2
}

/** wp_timer_control */
object Timer {
    const val NONE = 0
    const val START = 1
    const val STOP = 2
}

/** wp_undo_field */
object UndoField {
    const val PLACE = 0
    const val LENGTH = 1
    const val DELETED = 2
}

/** wp_field_kind */
object FieldKind {
    const val TITLE = 0
    const val LENGTH = 1
    const val STEP_TITLE = 2
    const val BUDGET = 3
    const val CREATE_TASK = 4
    const val CREATE_TODO = 5
    const val CREATE_STEP = 6
    const val MINUTES_SPENT = 7
}

/** The four parts of a day (WP_PART_*). */
const val PART_COUNT = 4

/** wp_field: which field an input or Enter is for. */
data class Field(val kind: Int, val item: String = "", val index: Int = 0)

data class WpText(val text: String, val colour: Int, val tappable: Boolean)

data class Input(val content: String, val enabled: Boolean)

/** wp_stamp */
data class Stamp(val l: Long, val c: Long, val d: String)

/** wp_undo_offer; `text` null: no offer. */
data class UndoOffer(val text: String?, val task: String, val field: Int, val stamp: Stamp)

data class Card(
    val task: String,
    val icon: String,
    val title: String,
    val ticked: Boolean,
    val priority: String?,
    val texts: List<WpText>,
    val timer: Int,
    val timerDisplay: String?,
    val lengthUndo: UndoOffer,
)

data class Group(val heading: String, val cards: List<Card>)

data class Part(val heading: String, val cards: List<Card>, val create: Input)

data class Step(val step: String, val title: Input, val ticked: Boolean)

data class Offer(
    val task: String,
    val title: String,
    val length: String,
    val lines: List<WpText>,
    val primary: Boolean,
)

/** The open task view (10.7). */
data class TaskView(
    val card: Card,
    val title: Input,
    val length: Input,
    val createStep: Input,
    val hasStartControl: Boolean,
    /** Time of day in minutes, or -1. */
    val start: Int,
    val steps: List<Step>,
)

data class Screen(
    val view: Int,
    val banner: String?,
    val canEdit: Boolean,
    // Day view
    val day: String,
    val weekday: String?,
    val date: String?,
    val dayLine: WpText,
    val parts: List<Part>,
    // To-do view
    val groups: List<Group>,
    val createTodo: Input,
    val moveUndo: UndoOffer,
    // Settings
    val budgets: List<Input>,
    val folder: String?,
    val damagedLines: String?,
    val clockWarning: String?,
    val folderError: String?,
    val deleteUndo: UndoOffer,
    /** Null when closed. */
    val task: TaskView?,
    val panelOpen: Boolean,
    val offers: List<Offer>,
    /** "Use N", or null when no note is open (8.5). */
    val noteUse: String?,
    val noteKeep: String?,
    val noteTask: String,
    val noteMinutes: Int,
    /** 6.5, or null. */
    val question: String?,
    val minutesSpent: Input,
    val nextChange: Long,
)

/**
 * One screen from the core thread.  `seq` is the number of the last
 * action applied before it.  When `status` is not OK the app must end
 * (after showing `exitMessage` when it is not null) and `screen` is null.
 */
data class Snapshot(val seq: Long, val status: Int, val exitMessage: String?, val screen: Screen?)
