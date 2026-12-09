package app.waypoint.ui

import android.app.TimePickerDialog
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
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
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.style.TextDecoration
import androidx.compose.ui.unit.dp
import app.waypoint.Act
import app.waypoint.Action
import app.waypoint.CoreBridge
import app.waypoint.Field
import app.waypoint.FieldKind
import app.waypoint.Screen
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

/** The task view (10.7). */
@Composable
fun TaskSheet(s: Screen, t: TaskView) {
    val p = Theme.colours
    val card = t.card
    val id = card.task
    val edit = s.canEdit
    Sheet("taskview", { CoreBridge.post(Act.CLOSE_TASK, id) }) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            IconDot(card.icon)
            Spacer(Modifier.width(12.dp))
            Column(Modifier.weight(1f)) {
                T(
                    card.title, Theme.type.heading, p.text,
                    decoration = if (card.ticked) TextDecoration.LineThrough else null,
                )
                CardTexts(card, s, inTaskView = true, plain = p.muted)
            }
            TimerControl(card, edit)
            Tick(card, edit)
        }
        stepsOf(card)?.let { StepsBar(it.first, it.second, Modifier.padding(start = 48.dp, top = 4.dp)) }
        if (s.noteUse != null && s.noteTask == id) NoteButtons(s, Modifier.padding(start = 48.dp, top = 8.dp))
        if (card.timerDisplay != null) {
            T(card.timerDisplay, Theme.type.title, p.accent, Modifier.padding(top = 8.dp))
        }
        UndoLine(card.lengthUndo, tag = "undo:${card.task}")

        Label(Labels.TITLE)
        CoreField(Field(FieldKind.TITLE, item = id), t.title, "", tag = "field:title")
        Label(Labels.LENGTH)
        CoreField(Field(FieldKind.LENGTH, item = id), t.length, "", number = true, tag = "field:length")

        Label(Labels.ICON)
        ButtonRow {
            for (name in ICON_NAMES) {
                val on = name == card.icon
                Box(
                    contentAlignment = Alignment.Center,
                    modifier = Modifier
                        .clip(RoundedCornerShape(Size.cardRadius))
                        .background(if (on) p.raised else Color.Transparent)
                        .clickable(enabled = edit) {
                            CoreBridge.post(Action(Act.SET_ICON, id = id, text = name))
                        }
                        .testTag("icon:$name")
                        .padding(4.dp),
                ) { IconDot(name, ring = if (on) p.accent else null) }
            }
        }

        Label(Labels.PRIORITY)
        ButtonRow {
            Labels.PRIOS.forEachIndexed { prio, name ->
                val on = if (card.priority != null) card.priority == name else prio == 0
                Button(name, { CoreBridge.post(Action(Act.SET_PRIORITY, id = id, n = prio)) },
                    enabled = edit, selected = on, tag = "prio:$prio")
            }
        }

        Label(Labels.PUT)
        PutOn(s, id, edit)

        if (t.hasStartControl) {
            Label(Labels.START)
            StartTime(id, t.start, edit)
        }

        Label(Labels.STEPS)
        t.steps.forEachIndexed { i, step ->
            Row(verticalAlignment = Alignment.CenterVertically) {
                Box(
                    contentAlignment = Alignment.Center,
                    modifier = Modifier
                        .clip(RoundedCornerShape(6.dp))
                        .clickable(enabled = edit) {
                            CoreBridge.post(if (step.ticked) Act.UNTICK_STEP else Act.TICK_STEP, step.step)
                        }
                        .testTag("step-tick:${step.step}")
                        .padding(10.dp),
                ) {
                    Box(
                        contentAlignment = Alignment.Center,
                        modifier = Modifier
                            .clip(RoundedCornerShape(4.dp))
                            .background(if (step.ticked) p.text else p.card)
                            .padding(2.dp),
                    ) { Icon("check", if (step.ticked) p.card else p.edge, size = 14.dp) }
                }
                CoreField(
                    Field(FieldKind.STEP_TITLE, item = step.step), step.title, "",
                    Modifier.weight(1f), tag = "step:${step.step}",
                )
                // 3.8: up drops it before the one above; down before the one after the next.
                IconButton("up", {
                    CoreBridge.post(Action(Act.MOVE_STEP, id = step.step, id2 = t.steps[i - 1].step, flag = true))
                }, enabled = edit && i > 0, modifier = Modifier.width(36.dp))
                IconButton("down", {
                    val after = t.steps.getOrNull(i + 2)?.step
                    CoreBridge.post(Action(Act.MOVE_STEP, id = step.step, id2 = after, flag = after != null))
                }, enabled = edit && i + 1 < t.steps.size, modifier = Modifier.width(36.dp))
                IconButton("x", { CoreBridge.post(Act.DELETE_STEP, step.step) }, enabled = edit,
                    modifier = Modifier.width(36.dp))
            }
        }
        Gap(8.dp)
        CoreField(Field(FieldKind.CREATE_STEP, item = id), t.createStep, Labels.ADD_STEP, tag = "field:step")

        Gap(24.dp)
        Button(Labels.DELETE, { CoreBridge.post(Act.DELETE_TASK, id) }, enabled = edit, tag = "delete")
        Gap(24.dp)
    }
}

/** 3.6: the To-do list, or a day the user steps to and one of its parts. */
@Composable
private fun PutOn(s: Screen, id: String, edit: Boolean) {
    val p = Theme.colours
    val start = remember(s.day) { runCatching { LocalDate.parse(s.day) }.getOrNull() ?: LocalDate.now() }
    var target by remember(id) { mutableStateOf(start) }
    Button(Labels.TODO, { CoreBridge.post(Act.PUT_ON_TODO, id) }, enabled = edit, tag = "put:todo")
    Gap(8.dp)
    Row(verticalAlignment = Alignment.CenterVertically) {
        IconButton("left", { target = target.minusDays(1) }, enabled = target.year > 1970 || target.dayOfYear > 1)
        // The shell's own picker of a day: its ISO date, as the core names days (0.1).
        T(target.toString(), Theme.type.body, p.text, Modifier.testTag("put:day"))
        IconButton("right", { target = target.plusDays(1) }, enabled = target.year < 9999 || target.dayOfYear < 365)
    }
    ButtonRow {
        Labels.PARTS.forEachIndexed { part, name ->
            Button(name, {
                CoreBridge.post(Action(Act.PUT_ON_DAY, id = id, day = target.toString(), n = part))
            }, enabled = edit, tag = "put:$part")
        }
    }
}

/** 3.7: the start time, picked with the system's time picker. */
@Composable
private fun StartTime(id: String, start: Int, edit: Boolean) {
    val context = LocalContext.current
    val shown = if (start >= 0) "%02d:%02d".format(start / 60, start % 60) else "--:--"
    ButtonRow {
        Button(shown, {
            val now = if (start >= 0) start else 9 * 60
            TimePickerDialog(context, { _, h, m ->
                CoreBridge.post(Action(Act.SET_START, id = id, n = h * 60 + m))
            }, now / 60, now % 60, true).show()
        }, enabled = edit, tag = "start-time")
        if (start >= 0) {
            Button(Labels.CLEAR, { CoreBridge.post(Act.CLEAR_START, id) }, enabled = edit, tag = "start-clear")
        }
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
@Composable
fun AddSheet(s: Screen, onClose: () -> Unit) {
    var part by remember { mutableStateOf(0) }
    Sheet("addsheet", onClose, tall = false) {
        T(Labels.ADD_TASK, Theme.type.heading, Theme.colours.text)
        Gap()
        ButtonRow {
            s.parts.forEachIndexed { i, pt ->
                Button(pt.heading, { part = i }, selected = part == i, tag = "add:part:$i")
            }
        }
        Gap()
        CoreField(Field(FieldKind.CREATE_TASK, index = part), s.parts[part].create, Labels.ADD_TASK, tag = "add:field")
        Gap(24.dp)
    }
}
