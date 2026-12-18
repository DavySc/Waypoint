package app.waypoint.ui

import android.app.DatePickerDialog
import android.app.TimePickerDialog
import android.content.DialogInterface
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectVerticalDragGestures
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.window.Popup
import androidx.compose.ui.window.PopupProperties
import androidx.compose.ui.zIndex
import kotlin.math.roundToInt
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.unit.dp
import app.waypoint.Act
import app.waypoint.Action
import app.waypoint.CoreBridge
import app.waypoint.Field
import app.waypoint.FieldKind
import app.waypoint.Screen
import app.waypoint.Stamp
import app.waypoint.TaskView
import java.time.LocalDate

/** Something shown on top of a view: a scrim, and a sheet from the bottom. */
@Composable
fun Sheet(tag: String, onClose: (() -> Unit)?, tall: Boolean = true, content: @Composable () -> Unit) {
    val p = Theme.colours
    Box(
        Modifier
            .fillMaxSize()
            .background(Color.Black.copy(alpha = 0.32f))
            .clickable(interactionSource = remember { MutableInteractionSource() }, indication = null, onClick = onClose ?: {}),
    ) {
        Column(
            Modifier
                .align(Alignment.BottomCenter)
                .fillMaxWidth()
                .let { if (tall) it.fillMaxHeight(0.92f) else it }
                .clip(RoundedCornerShape(topStart = Size.sheetRadius, topEnd = Size.sheetRadius))
                .background(p.bg)
                // Taps inside the sheet do not close it.
                .clickable(interactionSource = remember { MutableInteractionSource() }, indication = null) {}
                .testTag(tag)
                .verticalScroll(rememberScrollState())
                .navigationBarsPadding()
                .padding(Size.pad),
        ) {
            if (onClose != null) {
                Row(Modifier.fillMaxWidth()) {
                    Spacer(Modifier.weight(1f))
                    IconButton("x", onClose, tag = "$tag:close")
                }
            }
            content()
        }
    }
}

/** Where the open task is: a day and part of the screen's days, or the To-do list (part -1); null when unknown. */
private fun placeOf(s: Screen, t: TaskView): Pair<String, Int>? {
    for (d in s.days) {
        d.parts.forEachIndexed { i, pt -> if (pt.cards.any { it.task == t.card.task }) return d.day to i }
    }
    // 3.7: only a task on a day has a start time control.
    return if (!t.hasStartControl) "" to -1 else null
}

private val DOW = listOf("Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun")
private val MONTHS = listOf("Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec")

/** "Fri, 11 Dec" (with the year when not this year), as the Windows shell's day_label. */
private fun dayLabel(iso: String): String? {
    val d = runCatching { LocalDate.parse(iso) }.getOrNull() ?: return null
    val base = "${DOW[d.dayOfWeek.value - 1]}, ${d.dayOfMonth} ${MONTHS[d.monthValue - 1]}"
    return if (d.year == LocalDate.now().year) base else "$base ${d.year}"
}

/** A menu under its control, on top of everything; a tap outside closes it. */
@Composable
private fun Menu(open: Boolean, onClose: () -> Unit, tag: String, content: @Composable () -> Unit) {
    if (!open) return
    val p = Theme.colours
    Popup(
        alignment = Alignment.TopEnd,
        offset = IntOffset(0, with(LocalDensity.current) { 44.dp.roundToPx() }),
        onDismissRequest = onClose,
        properties = PopupProperties(focusable = true),
    ) {
        Column(
            Modifier
                .width(IntrinsicSize.Max)
                .shadow(10.dp, RoundedCornerShape(Size.cardRadius))
                .clip(RoundedCornerShape(Size.cardRadius))
                .background(p.card)
                .border(1.dp, p.edge, RoundedCornerShape(Size.cardRadius))
                .testTag(tag)
                .padding(vertical = 6.dp),
        ) { content() }
    }
}

/** 6.6: "How long did it take?", its minutes and Save. */
@Composable
private fun TypedMinutes(t: TaskView, id: String, edit: Boolean) {
    val p = Theme.colours
    Row(
        verticalAlignment = Alignment.CenterVertically,
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(Size.cardRadius))
            .background(p.card)
            .border(1.dp, p.edge, RoundedCornerShape(Size.cardRadius))
            .padding(start = 16.dp, end = 10.dp, top = 8.dp, bottom = 8.dp)
            .testTag("typed"),
    ) {
        T(t.typedLabel ?: "", Theme.type.body, p.text, Modifier.weight(1f))
        CoreField(
            Field(FieldKind.TYPED_MINUTES, item = id), t.typedMinutes, "", Modifier.width(72.dp),
            number = true, soft = true, style = Theme.type.bodyBold, tag = "field:typed",
        )
        Spacer(Modifier.width(8.dp))
        Button(Labels.SAVE, {
            CoreBridge.post(Action(Act.SAVE_TYPED_MINUTES, id = id, stamp = Stamp(t.typedDone, 0, "")))
        }, enabled = edit && t.typedMinutes.content.isNotEmpty(), filled = true, tag = "typed:save")
    }
}

/** An option of a list menu: its name, a check when chosen. */
@Composable
private fun MenuOption(name: String, on: Boolean, tag: String, onPick: () -> Unit) {
    val p = Theme.colours
    Row(
        verticalAlignment = Alignment.CenterVertically,
        modifier = Modifier
            .width(220.dp)
            .clickable(onClick = onPick)
            .testTag(tag)
            .padding(horizontal = 16.dp, vertical = 10.dp),
    ) {
        T(name, if (on) Theme.type.bodyBold else Theme.type.body, p.text, Modifier.weight(1f))
        if (on) Icon("check", p.accent, size = 16.dp)
    }
}

/** A soft pill on the right of a settings row, with a chevron when it opens a menu. */
@Composable
private fun RowPill(label: String, chevron: Boolean, open: Boolean, enabled: Boolean, tag: String, onClick: () -> Unit) {
    val p = Theme.colours
    Row(
        verticalAlignment = Alignment.CenterVertically,
        modifier = Modifier
            .heightIn(min = 36.dp)
            .clip(RoundedCornerShape(18.dp))
            .background(if (open) p.raised else p.well)
            .clickable(enabled = enabled, onClick = onClick)
            .testTag(tag)
            .padding(start = 16.dp, end = if (chevron) 10.dp else 16.dp, top = 7.dp, bottom = 7.dp),
    ) {
        T(label, Theme.type.bodyBold, p.text)
        if (chevron) {
            Spacer(Modifier.width(6.dp))
            Icon("down", p.text, size = 16.dp)
        }
    }
}

/** A row of the settings card: its name on the left, its control on the right. */
@Composable
private fun SettingRow(name: String, first: Boolean = false, control: @Composable () -> Unit) {
    val p = Theme.colours
    if (!first) Box(Modifier.fillMaxWidth().padding(horizontal = 16.dp).height(1.dp).background(p.edge))
    Row(
        verticalAlignment = Alignment.CenterVertically,
        modifier = Modifier.fillMaxWidth().heightIn(min = 58.dp).padding(start = 16.dp, end = 12.dp),
    ) {
        T(name, Theme.type.body, p.text, Modifier.weight(1f))
        Box { control() }
    }
}

/**
 * The task view (10.7), laid out as Davy's reference (2026-12-10) and the
 * Windows shell's task pane: the title with its icon on a card; Done and
 * the card's texts; a card of rows for Time of day, Date, Duration, Start
 * time and Priority, the choices in menus; the steps on a card of their
 * own (a grip orders them, 3.8); Delete.
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun TaskSheet(s: Screen, t: TaskView) {
    val p = Theme.colours
    val card = t.card
    val id = card.task
    val edit = s.canEdit
    val context = LocalContext.current
    var menu by remember(id) { mutableStateOf("") }
    Sheet("taskview", { CoreBridge.post(Act.CLOSE_TASK, id) }) {
        // The title card: the title to edit, and the icon, which opens the icon menu.
        Row(
            verticalAlignment = Alignment.CenterVertically,
            modifier = Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(22.dp))
                .background(p.card)
                .padding(start = 12.dp, end = 8.dp, top = 4.dp, bottom = 4.dp),
        ) {
            CoreField(
                Field(FieldKind.TITLE, item = id), t.title, "", Modifier.weight(1f),
                style = Theme.type.heading, bare = true, tag = "field:title",
            )
            Box {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    modifier = Modifier
                        .clip(RoundedCornerShape(20.dp))
                        .clickable(enabled = edit) { menu = if (menu == "icon") "" else "icon" }
                        .testTag("icon-menu")
                        .padding(4.dp),
                ) {
                    IconDot(card.icon)
                    Icon(if (menu == "icon") "down" else "right", p.text, size = 18.dp)
                }
                Menu(menu == "icon", { menu = "" }, "menu:icon") {
                    FlowRow(maxItemsInEachRow = 6, modifier = Modifier.padding(horizontal = 8.dp)) {
                        for (name in ICON_NAMES) {
                            Box(
                                Modifier
                                    .clip(CircleShape)
                                    .clickable {
                                        menu = ""
                                        CoreBridge.post(Action(Act.SET_ICON, id = id, text = name))
                                    }
                                    .testTag("icon:$name")
                                    .padding(4.dp),
                            ) { IconDot(name, ring = if (name == card.icon) p.accent else null) }
                        }
                    }
                }
            }
        }
        Gap(10.dp)

        // Done (3.4), the timer (10.3) and the card's texts (10.7).
        Row(verticalAlignment = Alignment.CenterVertically) {
            Tick(card, edit)
            T(Labels.DONE, Theme.type.body, p.text)
            Spacer(Modifier.width(10.dp))
            Box(Modifier.weight(1f)) { CardTexts(card, s, inTaskView = true, plain = p.muted) }
            TimerControl(card, edit)
        }
        stepsOf(card)?.let { StepsBar(it.first, it.second, Modifier.padding(start = 12.dp, top = 2.dp)) }
        if (card.timerDisplay != null) {
            T(card.timerDisplay, Theme.type.title, p.accent, Modifier.padding(start = 12.dp, top = 4.dp))
        }
        if (s.noteUse != null && s.noteTask == id) NoteButtons(s, Modifier.padding(start = 12.dp, top = 8.dp))
        UndoLine(card.lengthUndo, Modifier.padding(start = 12.dp), tag = "undo:${card.task}")
        UndoLine(card.typedUndo, Modifier.padding(start = 12.dp), tag = "typed-undo:${card.task}")
        Gap(10.dp)

        // The settings card.
        val place = placeOf(s, t)
        val day = place?.first?.takeIf { it.isNotEmpty() } ?: s.day
        val part = place?.second ?: -1
        Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(20.dp)).background(p.card)) {
            SettingRow(Labels.PART, first = true) {
                val now = if (place == null) Labels.PARTS[0] else if (part < 0) Labels.TODO else Labels.PARTS[part]
                RowPill(now, true, menu == "part", edit, "row:part") { menu = if (menu == "part") "" else "part" }
                Menu(menu == "part", { menu = "" }, "menu:part") {
                    MenuOption(Labels.TODO, place != null && part < 0, "part:todo") {
                        menu = ""
                        CoreBridge.post(Act.PUT_ON_TODO, id)
                    }
                    Labels.PARTS.forEachIndexed { i, name ->
                        MenuOption(name, place != null && part == i, "part:$i") {
                            menu = ""
                            CoreBridge.post(Action(Act.PUT_ON_DAY, id = id, day = day, n = i))
                        }
                    }
                }
            }
            SettingRow(Labels.DATE) {
                val now = if (part >= 0) dayLabel(day) ?: Labels.NO_DATE else Labels.NO_DATE
                RowPill(now, false, false, edit, "row:date") {
                    // 3.6: the system's date picker puts it on the day picked, in
                    // its part (Anytime from the To-do list); "No date" on To-do.
                    val d = runCatching { LocalDate.parse(day) }.getOrNull() ?: LocalDate.now()
                    DatePickerDialog(context, { _, y, m, dd ->
                        val picked = LocalDate.of(y, m + 1, dd).toString()
                        CoreBridge.post(Action(Act.PUT_ON_DAY, id = id, day = picked, n = part.coerceAtLeast(0)))
                        // The day shown may not be the one picked, and the task view
                        // finds its place on the days shown: close it, as a move.
                        CoreBridge.post(Act.CLOSE_TASK, id)
                    }, d.year, d.monthValue - 1, d.dayOfMonth).apply {
                        setButton(DialogInterface.BUTTON_NEUTRAL, Labels.NO_DATE) { _, _ ->
                            CoreBridge.post(Act.PUT_ON_TODO, id)
                        }
                    }.show()
                }
            }
            SettingRow(Labels.LENGTH) {
                CoreField(
                    Field(FieldKind.LENGTH, item = id), t.length, "", Modifier.width(88.dp),
                    number = true, soft = true, style = Theme.type.bodyBold, tag = "field:length",
                )
            }
            if (t.hasStartControl) {
                SettingRow(Labels.START) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        val shown = if (t.start >= 0) "%02d:%02d".format(t.start / 60, t.start % 60) else "--:--"
                        RowPill(shown, false, false, edit, "start-time") {
                            val now = if (t.start >= 0) t.start else 9 * 60
                            TimePickerDialog(context, { _, h, m ->
                                CoreBridge.post(Action(Act.SET_START, id = id, n = h * 60 + m))
                            }, now / 60, now % 60, true).show()
                        }
                        if (t.start >= 0) {
                            IconButton(
                                "x", { CoreBridge.post(Act.CLEAR_START, id) }, Modifier.size(36.dp),
                                enabled = edit, tag = "start-clear", tint = p.muted,
                            )
                        }
                    }
                }
            }
            SettingRow(Labels.PRIORITY) {
                val now = card.priority ?: Labels.PRIOS[0]
                RowPill(now, true, menu == "prio", edit, "row:prio") { menu = if (menu == "prio") "" else "prio" }
                Menu(menu == "prio", { menu = "" }, "menu:prio") {
                    for (prio in 3 downTo 0) {
                        val name = Labels.PRIOS[prio]
                        MenuOption(name, now == name, "prio:$prio") {
                            menu = ""
                            CoreBridge.post(Action(Act.SET_PRIORITY, id = id, n = prio))
                        }
                    }
                }
            }
        }
        Gap(14.dp)

        // 6.6: a task done today with no timer asks how long it took; Save
        // writes it as a segment ("Saved N · Undo" on its card).
        if (t.typedLabel != null) {
            TypedMinutes(t, id, edit)
            Gap(14.dp)
        }

        StepsCard(t, edit)
        Gap(16.dp)

        if (edit) {
            Box(
                contentAlignment = Alignment.Center,
                modifier = Modifier
                    .heightIn(min = Size.button)
                    .clip(RoundedCornerShape(Size.pillRadius))
                    .border(1.dp, p.warn, RoundedCornerShape(Size.pillRadius))
                    .clickable { CoreBridge.post(Act.DELETE_TASK, id) }
                    .testTag("delete")
                    .padding(horizontal = 16.dp, vertical = 8.dp),
            ) { T(Labels.DELETE, Theme.type.bodyBold, p.warn) }
        }
        Gap(24.dp)
    }
}

/**
 * The steps card (4.3, 3.8): each step a row with its tick, its title to
 * edit, a grip when there are two or more (drag it up or down to order),
 * and remove; then the input of a new step.
 */
@Composable
@OptIn(ExperimentalLayoutApi::class)
private fun StepsCard(t: TaskView, edit: Boolean) {
    val p = Theme.colours
    val steps = t.steps
    var moving by remember { mutableStateOf<String?>(null) }
    var iconMenu by remember { mutableStateOf<String?>(null) }
    var dy by remember { mutableStateOf(0f) }
    var rowH by remember { mutableStateOf(1f) }
    val grips = edit && steps.size > 1
    val gapPx = with(LocalDensity.current) { 6.dp.toPx() }
    Column(
        Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(20.dp))
            .background(p.card)
            .padding(start = 12.dp, end = 12.dp, top = 14.dp, bottom = 12.dp),
    ) {
        T(Labels.STEPS, Theme.type.bodyBold, p.text, Modifier.padding(start = 4.dp, bottom = 10.dp))
        steps.forEachIndexed { i, step ->
            val isMoving = moving == step.step
            Row(
                verticalAlignment = Alignment.CenterVertically,
                modifier = Modifier
                    .fillMaxWidth()
                    // A row and the gap under it: the distance one place moves.
                    .onSizeChanged { rowH = it.height.toFloat() + gapPx }
                    // Drawn moved, not laid out moved: the grip's finger is read where the row is.
                    .drawWithContent { translate(top = if (isMoving) dy else 0f) { this@drawWithContent.drawContent() } }
                    .zIndex(if (isMoving) 1f else 0f)
                    .clip(RoundedCornerShape(14.dp))
                    .background(p.card)
                    .border(1.dp, if (isMoving) p.accent else p.edge, RoundedCornerShape(14.dp))
                    .heightIn(min = 44.dp),
            ) {
                Box(
                    contentAlignment = Alignment.Center,
                    modifier = Modifier
                        .size(40.dp)
                        .clip(CircleShape)
                        .clickable(enabled = edit) {
                            CoreBridge.post(if (step.ticked) Act.UNTICK_STEP else Act.TICK_STEP, step.step)
                        }
                        .testTag("step-tick:${step.step}"),
                ) {
                    Box(
                        Modifier
                            .size(18.dp)
                            .clip(CircleShape)
                            .background(if (step.ticked) p.muted else Color.Transparent)
                            .border(2.dp, if (step.ticked) p.muted else p.text, CircleShape),
                    )
                }
                // 3.8, D-I-3: the step's icon control, as the task's.
                Box {
                    Box(
                        contentAlignment = Alignment.Center,
                        modifier = Modifier
                            .size(32.dp)
                            .clip(CircleShape)
                            .clickable(enabled = edit) { iconMenu = if (iconMenu == step.step) null else step.step }
                            .testTag("step-icon:${step.step}"),
                    ) { Icon(step.icon, if (step.ticked) p.muted else p.text, size = 18.dp) }
                    Menu(iconMenu == step.step, { iconMenu = null }, "menu:step-icon") {
                        FlowRow(maxItemsInEachRow = 6, modifier = Modifier.padding(horizontal = 8.dp)) {
                            for (name in ICON_NAMES) {
                                Box(
                                    Modifier
                                        .clip(CircleShape)
                                        .clickable {
                                            iconMenu = null
                                            CoreBridge.post(Action(Act.SET_STEP_ICON, id = step.step, text = name))
                                        }
                                        .testTag("step-icon:${step.step}:$name")
                                        .padding(4.dp),
                                ) { IconDot(name, ring = if (name == step.icon) p.accent else null) }
                            }
                        }
                    }
                }
                CoreField(
                    Field(FieldKind.STEP_TITLE, item = step.step), step.title, "",
                    Modifier.weight(1f), style = Theme.type.bodyBold, bare = true, tag = "step:${step.step}",
                )
                if (grips) {
                    Box(
                        contentAlignment = Alignment.Center,
                        modifier = Modifier
                            .size(width = 30.dp, height = 44.dp)
                            .pointerInput(step.step, steps) {
                                detectVerticalDragGestures(
                                    onDragStart = {
                                        moving = step.step
                                        dy = 0f
                                    },
                                    onDragEnd = {
                                        // The place it is let go at: the rows moved over, rounded.
                                        val to = (i + (dy / rowH).roundToInt()).coerceIn(0, steps.size - 1)
                                        if (to != i) {
                                            val rest = steps.filter { it.step != step.step }
                                            val before = rest.getOrNull(to)?.step
                                            CoreBridge.post(
                                                Action(Act.MOVE_STEP, id = step.step, id2 = before, flag = before != null),
                                            )
                                        }
                                        moving = null
                                        dy = 0f
                                    },
                                    onDragCancel = {
                                        moving = null
                                        dy = 0f
                                    },
                                ) { change, d ->
                                    change.consume()
                                    dy += d
                                }
                            }
                            .testTag("grip:${step.step}"),
                    ) { Icon("grip", p.line, size = 20.dp) }
                }
                if (edit) {
                    Box(
                        contentAlignment = Alignment.Center,
                        modifier = Modifier
                            .size(40.dp)
                            .clip(CircleShape)
                            .clickable { CoreBridge.post(Act.DELETE_STEP, step.step) }
                            .testTag("step-delete:${step.step}"),
                    ) {
                        Box(
                            contentAlignment = Alignment.Center,
                            modifier = Modifier.size(26.dp).clip(CircleShape).background(p.well),
                        ) { Icon("x", p.text, size = 12.dp) }
                    }
                }
            }
            Gap(6.dp)
        }
        CoreField(Field(FieldKind.CREATE_STEP, item = t.card.task), t.createStep, Labels.ADD_STEP, tag = "field:step")
    }
}

/** The question of 6.5. */
@Composable
fun QuestionSheet(s: Screen) {
    val p = Theme.colours
    // It has no close control: one of its three answers ends it.
    Sheet("question", null, tall = false) {
        T(s.question ?: "", Theme.type.heading, p.text)
        Gap()
        CoreField(Field(FieldKind.MINUTES_SPENT), s.minutesSpent, "", number = true, tag = "field:spent")
        Gap()
        ButtonRow {
            Button(Labels.STILL_WORKING, { CoreBridge.post(Act.STILL_WORKING) }, tag = "q:still")
            Button(Labels.STOP_NOW, { CoreBridge.post(Act.STOP_NOW) }, tag = "q:stop")
            Button(Labels.SAVE, { CoreBridge.post(Act.SAVE_MINUTES_SPENT) }, filled = true, tag = "q:save")
        }
        Gap(24.dp)
    }
}


/** "+" of the Day view: the create input of 3.2 for the part the user picks. */
/**
 * The add sheet (3.12), as Tiimo's "new task" sheet: the core holds the
 * draft, so every control here posts and the sheet draws what comes back.
 * The title with its icon on a card; rows for Time of day, Date, Duration
 * (with quick picks), Start time and Priority; the draft's steps; then
 * Add task, which is offered only when the core says it can save.
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun AddSheet(s: Screen, a: app.waypoint.AddSheet) {
    val p = Theme.colours
    val context = LocalContext.current
    var menu by remember { mutableStateOf("") }
    val today = LocalDate.now().toString()
    val day = a.day ?: s.day.ifEmpty { today }
    Sheet("addsheet", { CoreBridge.post(Act.ADD_CANCEL) }) {
        T(Labels.NEW_TASK, Theme.type.heading, p.text, Modifier.padding(start = 4.dp))
        Gap(10.dp)
        // The title card: the title, and the icon, which opens the icon menu.
        Row(
            verticalAlignment = Alignment.CenterVertically,
            modifier = Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(22.dp))
                .background(p.card)
                .padding(start = 12.dp, end = 8.dp, top = 4.dp, bottom = 4.dp),
        ) {
            CoreField(
                Field(FieldKind.ADD_TITLE), a.title, Labels.TITLE_HINT, Modifier.weight(1f),
                style = Theme.type.heading, bare = true, tag = "add:title",
            )
            Box {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    modifier = Modifier
                        .clip(RoundedCornerShape(20.dp))
                        .clickable { menu = if (menu == "icon") "" else "icon" }
                        .testTag("add:icon-menu")
                        .padding(4.dp),
                ) {
                    IconDot(a.icon)
                    Icon(if (menu == "icon") "down" else "right", p.text, size = 18.dp)
                }
                Menu(menu == "icon", { menu = "" }, "add:menu:icon") {
                    FlowRow(maxItemsInEachRow = 6, modifier = Modifier.padding(horizontal = 8.dp)) {
                        for (name in ICON_NAMES) {
                            Box(
                                Modifier
                                    .clip(CircleShape)
                                    .clickable {
                                        menu = ""
                                        CoreBridge.post(Action(Act.ADD_SET_ICON, text = name))
                                    }
                                    .testTag("add:icon:$name")
                                    .padding(4.dp),
                            ) { IconDot(name, ring = if (name == a.icon) p.accent else null) }
                        }
                    }
                }
            }
        }
        Gap(14.dp)

        Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(20.dp)).background(p.card)) {
            SettingRow(Labels.PART, first = true) {
                val now = if (!a.onDay || a.part < 0) Labels.TODO else Labels.PARTS[a.part]
                RowPill(now, true, menu == "part", true, "add:row:part") { menu = if (menu == "part") "" else "part" }
                Menu(menu == "part", { menu = "" }, "add:menu:part") {
                    MenuOption(Labels.TODO, !a.onDay, "add:part:todo") {
                        menu = ""
                        CoreBridge.post(Act.ADD_PUT_ON_TODO)
                    }
                    Labels.PARTS.forEachIndexed { i, name ->
                        MenuOption(name, a.onDay && a.part == i, "add:part:$i") {
                            menu = ""
                            CoreBridge.post(Action(Act.ADD_PUT_ON_DAY, day = day, n = i))
                        }
                    }
                }
            }
            SettingRow(Labels.DATE) {
                val now = if (a.onDay) a.date ?: dayLabel(day) ?: Labels.NO_DATE else Labels.NO_DATE
                RowPill(now, false, false, true, "add:row:date") {
                    val d = runCatching { LocalDate.parse(day) }.getOrNull() ?: LocalDate.now()
                    DatePickerDialog(context, { _, y, m, dd ->
                        val picked = LocalDate.of(y, m + 1, dd).toString()
                        CoreBridge.post(Action(Act.ADD_PUT_ON_DAY, day = picked, n = a.part.coerceAtLeast(0)))
                    }, d.year, d.monthValue - 1, d.dayOfMonth).apply {
                        setButton(DialogInterface.BUTTON_NEUTRAL, Labels.NO_DATE) { _, _ ->
                            CoreBridge.post(Act.ADD_PUT_ON_TODO)
                        }
                    }.show()
                }
            }
            SettingRow(Labels.LENGTH) {
                CoreField(
                    Field(FieldKind.ADD_LENGTH), a.length, "0", Modifier.width(88.dp),
                    number = true, soft = true, style = Theme.type.bodyBold, tag = "add:length",
                )
            }
            // Quick picks type into the duration, as Tiimo's chips.
            Row(
                horizontalArrangement = androidx.compose.foundation.layout.Arrangement.spacedBy(8.dp),
                modifier = Modifier.padding(start = 16.dp, end = 12.dp, bottom = 12.dp),
            ) {
                for (m in QUICK_LENGTHS) {
                    val t = m.toString()
                    Button(
                        t, { CoreBridge.post(Action(Act.FIELD_CHANGED, Field(FieldKind.ADD_LENGTH), text = t)) },
                        enabled = a.length.enabled, selected = a.length.content == t, tag = "add:quick:$t",
                    )
                }
            }
            if (a.onDay) {
                SettingRow(Labels.START) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        val shown = if (a.start >= 0) "%02d:%02d".format(a.start / 60, a.start % 60) else "--:--"
                        RowPill(shown, false, false, true, "add:start") {
                            val now = if (a.start >= 0) a.start else 9 * 60
                            TimePickerDialog(context, { _, h, m ->
                                CoreBridge.post(Action(Act.ADD_SET_START, n = h * 60 + m))
                            }, now / 60, now % 60, true).show()
                        }
                        if (a.start >= 0) {
                            IconButton(
                                "x", { CoreBridge.post(Act.ADD_CLEAR_START) }, Modifier.size(36.dp),
                                tag = "add:start-clear", tint = p.muted,
                            )
                        }
                    }
                }
            }
            SettingRow(Labels.PRIORITY) {
                val now = Labels.PRIOS[a.prio.coerceIn(0, 3)]
                RowPill(now, true, menu == "prio", true, "add:row:prio") { menu = if (menu == "prio") "" else "prio" }
                Menu(menu == "prio", { menu = "" }, "add:menu:prio") {
                    for (prio in 3 downTo 0) {
                        MenuOption(Labels.PRIOS[prio], a.prio == prio, "add:prio:$prio") {
                            menu = ""
                            CoreBridge.post(Action(Act.ADD_SET_PRIORITY, n = prio))
                        }
                    }
                }
            }
        }
        Gap(14.dp)

        // The draft's steps, each with its remove; the input adds one on Enter.
        Column(
            Modifier.fillMaxWidth().clip(RoundedCornerShape(20.dp)).background(p.card).padding(12.dp),
        ) {
            T(Labels.STEPS, Theme.type.bodyBold, p.text, Modifier.padding(start = 4.dp, bottom = 8.dp))
            for (st in a.steps) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(bottom = 6.dp)
                        .clip(RoundedCornerShape(14.dp))
                        .border(1.dp, p.edge, RoundedCornerShape(14.dp))
                        .testTag("add:step:${st.key}")
                        .padding(start = 14.dp, end = 4.dp),
                ) {
                    T(st.title, Theme.type.bodyBold, p.text, Modifier.weight(1f))
                    IconButton(
                        "x", { CoreBridge.post(Action(Act.ADD_DELETE_STEP, n = st.key)) }, Modifier.size(36.dp),
                        tag = "add:step:${st.key}:delete", tint = p.muted,
                    )
                }
            }
            CoreField(Field(FieldKind.ADD_STEP), a.createStep, Labels.ADD_STEP, Modifier.fillMaxWidth(), dashed = true, tag = "add:new-step")
        }
        Gap(18.dp)

        Row(verticalAlignment = Alignment.CenterVertically) {
            Button(Labels.CANCEL, { CoreBridge.post(Act.ADD_CANCEL) }, tag = "add:cancel")
            Spacer(Modifier.weight(1f))
            Button(Labels.SAVE_TASK, { CoreBridge.post(Act.ADD_SAVE) }, enabled = a.canSave, filled = true, tag = "add:save")
        }
        Gap(24.dp)
    }
}

/** The duration's quick picks, in minutes (as the Windows shell's). */
private val QUICK_LENGTHS = listOf(15, 30, 45, 60)
