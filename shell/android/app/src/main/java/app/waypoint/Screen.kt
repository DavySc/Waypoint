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
    const val MONTH = 3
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
    const val SEGMENT = 3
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
    const val ADD_TITLE = 8
    const val ADD_LENGTH = 9
    const val ADD_STEP = 10
    /** 6.6: "How long did it take?" of the open task view. */
    const val TYPED_MINUTES = 11
}

/** The four parts of a day (WP_PART_*). */
const val PART_COUNT = 4

/** The most days the Day view shows at once (WP_DAYS_MAX). */
const val DAYS_MAX = 3

/** wp_field: which field an input or Enter is for. */
data class Field(val kind: Int, val item: String = "", val index: Int = 0)

/** A suggested task (4.5): its control is a check when [added], else a "+". */
data class Suggestion(val title: String, val icon: String, val reason: String, val added: Boolean)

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
    /** 10.7: Fold.NONE (no visible step), FOLDED or UNFOLDED. */
    val fold: Int = Fold.NONE,
    /** The visible steps while unfolded, else empty. */
    val steps: List<CardStep> = emptyList(),
    /** 7.5: "Saved N · Undo" of a typed segment (6.6); its `task` is the segment. */
    val typedUndo: UndoOffer = UndoOffer(null, "", UndoField.SEGMENT, Stamp(0, 0, "")),
)

/** A To-do group (SPEC 4.1): prio 3..0, or -1 for "Done", which has no input. */
data class Group(val heading: String, val cards: List<Card>, val prio: Int, val create: Input)

data class Part(val heading: String, val cards: List<Card>, val create: Input)

/** wp_shown_day: a day of the Day view (10.2). */
data class ShownDay(
    val day: String,
    val weekday: String?,
    val date: String?,
    val dayLine: WpText,
    val parts: List<Part>,
    /** 7.5, the top of the day. */
    val moveUndo: UndoOffer,
    /** 10.9, on today only: the next task's id and the line "Next: <title>", or null. */
    val next: String? = null,
    val nextText: String? = null,
)

data class Step(val step: String, val title: Input, val ticked: Boolean, val icon: String)

/** A step on an unfolded card (10.7): only its tick is a control there. */
data class CardStep(val step: String, val title: String, val ticked: Boolean, val icon: String)

/** A task on a place of the month (10.9). */
data class Chip(val task: String, val icon: String, val title: String, val ticked: Boolean, val part: Int)

/** A place of the month grid; `day` null for an empty place. */
data class MonthDay(
    val day: String?,
    val number: String,
    val inMonth: Boolean,
    val today: Boolean,
    val chips: List<Chip>,
)

data class AddStep(val key: Int, val title: String)

/** The add sheet (3.12): a draft the core holds until Save. */
data class AddSheet(
    val title: Input,
    val icon: String,
    /** 0..3 */
    val prio: Int,
    val onDay: Boolean,
    /** The draft's day when [onDay], else null. */
    val day: String?,
    /** "8 December 2026", or null on the To-do list. */
    val date: String?,
    /** WP_PART_*, or -1 on the To-do list. */
    val part: Int,
    /** Minutes after midnight, or -1. */
    val start: Int,
    val length: Input,
    val steps: List<AddStep>,
    val createStep: Input,
    val canSave: Boolean,
)

/** wp_fold. */
object Fold {
    const val NONE = 0
    const val FOLDED = 1
    const val UNFOLDED = 2
}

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
    /** 6.6: "How long did it take?" while the task is untimed today, else null. */
    val typedLabel: String? = null,
    val typedMinutes: Input = Input("", false),
    /** The task's done (ms) the screen showed; Save passes it back (0.1). */
    val typedDone: Long = 0,
    val steps: List<Step>,
)

data class Screen(
    val view: Int,
    val banner: String?,
    val canEdit: Boolean,
    /** Day view: the days shown, first the view's day; empty in the other views. */
    val days: List<ShownDay>,
    // The To-do list: its view, and beside the days in the Day view
    val groups: List<Group>,
    /** 7.5, the top of the To-do list. */
    val moveUndo: UndoOffer,
    /** 4.5: the page of suggested tasks shown under the To-do list; empty hides it. */
    val suggestions: List<Suggestion>,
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
    /** The day whose offers the panel lists; "" when closed. */
    val panelDay: String,
    val offers: List<Offer>,
    /** "Use N", or null when no note is open (8.5). */
    val noteUse: String?,
    val noteKeep: String?,
    val noteTask: String,
    val noteMinutes: Int,
    /** 8.6: "Last three times: ...", then "<weekday> would ..."; drawn above Use/Keep. */
    val noteLines: List<WpText>,
    /** 6.5, or null. */
    val question: String?,
    val minutesSpent: Input,
    val nextChange: Long,
    /** 10.9: the month shown ("2026-12"), or null outside the Month view. */
    val month: String? = null,
    /** "December 2026". */
    val monthTitle: String? = null,
    /** Monday first, whole weeks (28 to 42 places). */
    val monthDays: List<MonthDay> = emptyList(),
    /** 3.12: the add sheet, or null when closed. */
    val add: AddSheet? = null,
    /** 10.8: today and tomorrow, in every view (the widget and the reminders). */
    val glance: Glance = Glance.EMPTY,
    /** 1.15, Settings: "This device: <name>", or null outside Settings. */
    val thisDevice: String? = null,
    /** 1.15: "<name> · last change ...", one per other device. */
    val devices: List<String> = emptyList(),
    /** 1.15: "N conflict copies in the folder", or null. */
    val conflictCopies: String? = null,
) {
    /* The phone shows one day (wp_set_day_count is never called, so the
       core shows 1): these read the first. */
    private val first: ShownDay? get() = days.firstOrNull()
    val day: String get() = first?.day ?: ""
    val weekday: String? get() = first?.weekday
    val date: String? get() = first?.date
    val dayLine: WpText get() = first?.dayLine ?: WpText("", Colour.PLAIN, false)
    val parts: List<Part> get() = first?.parts ?: emptyList()
    val dayMoveUndo: UndoOffer get() = first?.moveUndo ?: UndoOffer(null, "", 0, Stamp(0, 0, ""))
}

/**
 * One screen from the core thread.  `seq` is the number of the last
 * action applied before it.  When `status` is not OK the app must end
 * (after showing `exitMessage` when it is not null) and `screen` is null.
 */
data class Snapshot(val seq: Long, val status: Int, val exitMessage: String?, val screen: Screen?)
