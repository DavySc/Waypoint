package app.waypoint.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicText
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.TextRange
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.TextFieldValue
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextDecoration
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import app.waypoint.Act
import app.waypoint.Action
import app.waypoint.Card
import app.waypoint.Fold
import app.waypoint.Colour
import app.waypoint.CoreBridge
import app.waypoint.Field
import app.waypoint.Input
import app.waypoint.Timer
import app.waypoint.UndoOffer
import app.waypoint.Screen

/* Names of controls the screen does not name, the same as the Windows
   shell's (shell/windows/src/ui.c).  Every other text drawn comes from the
   core (spec/STACK.md: "All text comes from the core"). */
object Labels {
    const val TODAY = "Today"
    /** The bar of the phone canvas. */
    const val FOCUS = "Focus"
    const val SETTINGS = "Settings"
    const val NOTHING_PLANNED = "Nothing planned"
    const val MOVE_HELP = "Moving one of these would help"
    const val NOTHING_RUNNING = "No timer is running"
    const val START_ONE = "Start one from a task"
    const val MINUTES_LEFT = "minutes left"
    const val THEME = "Theme"
    val THEMES = listOf("Light", "Dark")
    const val ADD_TASK = "Add a task"
    /** A To-do group's input (SPEC 4.1): over its cards, and in an empty group by priority 0..3. */
    const val ADD_TODO = "Add to-do"
    const val UPDATE_READY = "A new version of Waypoint is ready"
    const val INSTALL = "Install"
    const val LATER = "Later"
    const val SUGGESTED_HEADING = "Suggested tasks" // WP_SUGGESTED_HEADING (4.5)
    const val SUGGESTED_LINE = "From your own history" // WP_SUGGESTED_LINE
    val ADD_TODO_EMPTY = listOf("Add it to your list", "No rush", "Not urgent", "Add to-do")
    const val ADD_STEP = "Add a step"
    const val BUDGETS = "Minutes per day"
    val WEEKDAYS = listOf("Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday")
    const val FOLDER = "Folder"
    const val CHANGE = "Change"
    /** The task view's rows (Davy's reference, as the Windows shell's). */
    const val LENGTH = "Duration (min)"
    const val PART = "Time of day"
    const val DATE = "Date"
    const val NO_DATE = "No date"
    const val PRIORITY = "Priority"
    val PRIOS = listOf("No priority", "Low", "Medium", "High")
    const val START = "Start time"
    const val CLEAR = "Clear"
    const val TODO = "To-do"
    val PARTS = listOf("Anytime", "Morning", "Afternoon", "Evening")
    const val STEPS = "Steps"
    const val DELETE = "Delete task"
    const val MOVE = "Move"
    const val DONE = "Done"
    const val STOP = "Stop"
    const val START_TIMER = "Start"
    const val STILL_WORKING = "Still working"
    const val STOP_NOW = "Stop now"
    const val SAVE = "Save"
    const val CLOSE = "Close"
    /** The add sheet (3.12) and the Month view (10.9), as the Windows shell's. */
    const val NEW_TASK = "New task"
    const val SAVE_TASK = "Add task"
    const val CANCEL = "Cancel"
    const val TITLE_HINT = "What do you want to do?"
    const val DAY_VIEW = "Day"
    const val MONTH_VIEW = "Month"
}

/** waypoint.h WP_TEXT_SEPARATOR */
const val SEPARATOR = " · "

@Composable
fun T(
    text: String,
    style: TextStyle,
    colour: Color,
    modifier: Modifier = Modifier,
    decoration: TextDecoration? = null,
    maxLines: Int = Int.MAX_VALUE,
    align: TextAlign? = null,
) {
    BasicText(
        text = text,
        style = style.copy(color = colour, textDecoration = decoration, textAlign = align ?: style.textAlign),
        modifier = modifier,
        maxLines = maxLines,
        overflow = TextOverflow.Ellipsis,
    )
}

/** The colour of a text of the core (wp_colour). */
@Composable
fun colourOf(c: Int, plain: Color = Theme.colours.muted): Color = when (c) {
    Colour.AMBER -> Theme.colours.warn
    Colour.GREY -> Theme.colours.line
    else -> plain
}

/**
 * A pill button, as the canvas draws them: outlined in `line` on no fill,
 * or `filled` with the accent (the blue Move of 5.4, "Use N").
 */
@Composable
fun Button(
    label: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    enabled: Boolean = true,
    filled: Boolean = false,
    selected: Boolean = false,
    tag: String? = null,
) {
    val p = Theme.colours
    val bg = when {
        filled -> p.accent
        selected -> p.card
        else -> Color.Transparent
    }
    val fg = if (filled) p.onAccent else p.text
    val edge = when {
        filled -> p.accent
        selected -> p.text
        else -> p.line
    }
    Box(
        contentAlignment = Alignment.Center,
        modifier = modifier
            .heightIn(min = Size.button)
            .clip(RoundedCornerShape(Size.pillRadius))
            .background(bg)
            .border(1.dp, edge, RoundedCornerShape(Size.pillRadius))
            .clickable(enabled = enabled, onClick = onClick)
            .alpha(if (enabled) 1f else 0.4f)
            .padding(horizontal = 14.dp, vertical = 8.dp)
            .let { if (tag != null) it.testTag(tag) else it },
    ) {
        T(label, if (filled) Theme.type.bodyBold else Theme.type.body, fg)
    }
}

/** A round icon button; `boxed` draws it as the canvas's header button. */
@Composable
fun IconButton(
    icon: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    enabled: Boolean = true,
    tag: String? = null,
    tint: Color = Theme.colours.text,
    boxed: Boolean = false,
) {
    val p = Theme.colours
    Box(
        contentAlignment = Alignment.Center,
        modifier = modifier
            .size(Size.button)
            .clip(CircleShape)
            .let { if (boxed) it.background(p.card).border(1.dp, p.edge, CircleShape) else it }
            .clickable(enabled = enabled, onClick = onClick)
            .alpha(if (enabled) 1f else 0.4f)
            .let { if (tag != null) it.testTag(tag) else it },
    ) {
        Icon(icon, tint)
    }
}

/**
 * A field of the core (0.7).  Each change of its text is reported as
 * input, with the text it had before when an action is still waiting
 * (waypoint.h, wp_field_changed); Enter is reported too.  The core owns
 * the content: the field takes the screen's content whenever nothing the
 * user did is still waiting (a number field's is filtered by the core).
 */
@Composable
fun CoreField(
    field: Field,
    input: Input,
    placeholder: String,
    modifier: Modifier = Modifier,
    number: Boolean = false,
    style: TextStyle = Theme.type.body,
    tag: String? = null,
    dashed: Boolean = false,
    soft: Boolean = false,
    bare: Boolean = false,
    trailing: (@Composable () -> Unit)? = null,
) {
    val p = Theme.colours
    var value by remember(field) {
        mutableStateOf(TextFieldValue(input.content, TextRange(input.content.length)))
    }
    val waiting = CoreBridge.snapshot.let { CoreBridge.waiting }
    LaunchedEffect(input.content, waiting) {
        if (!CoreBridge.waiting && value.text != input.content) {
            value = TextFieldValue(input.content, TextRange(input.content.length))
        }
    }
    BasicTextField(
        value = value,
        onValueChange = { next ->
            if (next.text != value.text) {
                val before = if (CoreBridge.waiting) value.text else null
                CoreBridge.post(Action(Act.FIELD_CHANGED, field, text = next.text, text2 = before))
            }
            value = next
        },
        enabled = input.enabled,
        singleLine = true,
        textStyle = style.copy(color = p.text),
        cursorBrush = SolidColor(p.accent),
        keyboardOptions = KeyboardOptions(
            keyboardType = if (number) KeyboardType.Number else KeyboardType.Text,
            imeAction = ImeAction.Done,
        ),
        keyboardActions = KeyboardActions(onDone = { CoreBridge.post(Action(Act.FIELD_ENTER, field)) }),
        modifier = modifier
            .let { if (tag != null) it.testTag(tag) else it }
            .alpha(if (input.enabled) 1f else 0.5f),
        decorationBox = { inner ->
            val shape = RoundedCornerShape(if (dashed) Size.pillRadius else Size.cardRadius)
            Row(
                verticalAlignment = Alignment.CenterVertically,
                modifier = Modifier
                    .fillMaxWidth()
                    .heightIn(min = if (dashed) 48.dp else Size.field)
                    .clip(shape)
                    .let {
                        if (dashed) it.drawBehind {
                            val w = 1.5.dp.toPx()
                            drawRoundRect(
                                color = p.line,
                                topLeft = Offset(w / 2, w / 2),
                                size = androidx.compose.ui.geometry.Size(size.width - w, size.height - w),
                                cornerRadius = CornerRadius(size.height / 2),
                                style = Stroke(width = w, pathEffect = PathEffect.dashPathEffect(floatArrayOf(6f, 5f))),
                            )
                        } else if (bare) it
                        else if (soft) it.background(p.well)
                        else it.background(p.card).border(1.dp, p.edge, shape)
                    }
                    .padding(
                        start = if (dashed) 18.dp else if (bare) 4.dp else 14.dp,
                        end = if (dashed) 8.dp else if (bare) 4.dp else 14.dp, top = 10.dp, bottom = 10.dp,
                    ),
            ) {
                Box(Modifier.weight(1f), contentAlignment = Alignment.CenterStart) {
                    if (value.text.isEmpty()) T(placeholder, style, if (dashed || soft) p.muted else p.line)
                    inner()
                }
                trailing?.invoke()
            }
        },
    )
}

/** A label above a control. */
@Composable
fun Label(text: String) {
    T(text.uppercase(), Theme.type.caps, Theme.colours.muted, Modifier.padding(top = 16.dp, bottom = 6.dp))
}

/**
 * An undo offer of 7.5: the whole line as the core writes it, whose last
 * word is the control (after the last separator), underlined as on the
 * canvas.
 */
@Composable
fun UndoLine(offer: UndoOffer, modifier: Modifier = Modifier, tag: String = "undo") {
    val text = offer.text ?: return
    val p = Theme.colours
    val cut = text.lastIndexOf(SEPARATOR)
    val lead = if (cut >= 0) text.substring(0, cut + SEPARATOR.length) else ""
    val control = if (cut >= 0) text.substring(cut + SEPARATOR.length) else text
    Row(modifier = modifier, verticalAlignment = Alignment.CenterVertically) {
        if (lead.isNotEmpty()) T(lead, Theme.type.tiny, p.muted)
        T(
            control, Theme.type.tiny, p.text,
            Modifier
                .testTag(tag)
                .clickable {
                    CoreBridge.post(
                        Action(Act.UNDO, id = offer.task, undoField = offer.field, stamp = offer.stamp),
                    )
                }
                .padding(vertical = 4.dp, horizontal = 2.dp),
            decoration = TextDecoration.Underline,
        )
    }
}

/**
 * An undo offer of 7.5 as a toast (the delete of 3.5, as the Windows
 * shell's): a card with the line's head and its control as a button.  It
 * goes when the core's offer goes (10 s).
 */
@Composable
fun Toast(offer: UndoOffer, modifier: Modifier = Modifier, tag: String = "undo") {
    val text = offer.text ?: return
    val p = Theme.colours
    val cut = text.lastIndexOf(SEPARATOR)
    val head = if (cut >= 0) text.substring(0, cut) else text
    val control = if (cut >= 0) text.substring(cut + SEPARATOR.length) else null
    Row(
        verticalAlignment = Alignment.CenterVertically,
        modifier = modifier
            .padding(top = 6.dp)
            .shadow(6.dp, RoundedCornerShape(Size.cardRadius))
            .clip(RoundedCornerShape(Size.cardRadius))
            .background(p.card)
            .border(1.dp, p.edge, RoundedCornerShape(Size.cardRadius))
            .testTag("toast")
            .padding(start = 16.dp, end = 8.dp, top = 8.dp, bottom = 8.dp),
    ) {
        T(head, Theme.type.body, p.text, Modifier.weight(1f, fill = false), maxLines = 2)
        if (control != null) {
            Spacer(Modifier.width(10.dp))
            Button(control, {
                CoreBridge.post(Action(Act.UNDO, id = offer.task, undoField = offer.field, stamp = offer.stamp))
            }, enabled = CoreBridge.snapshot?.screen?.canEdit != false, tag = tag)
        }
    }
}

/** The icon of a card on its tint, with the canvas's 2 dp ring (`ring` null: the tint). */
@Composable
fun IconDot(name: String, family: String = name, ring: Color? = null) {
    val p = Theme.colours
    val f = iconFamily(family)
    Box(
        contentAlignment = Alignment.Center,
        modifier = Modifier
            .size(Size.iconDot)
            .clip(CircleShape)
            .background(p.tintBg[f])
            .border(2.dp, ring ?: p.tintBg[f], CircleShape),
    ) {
        Icon(name, p.tintFg[f])
    }
}

/**
 * A card's timer control (10.3), one tap: a soft round play while it can
 * start, a dark round stop on the running card (Tiimo's pause pill); none
 * on a done task.
 */
@Composable
fun CardTimer(card: Card, enabled: Boolean) {
    val p = Theme.colours
    val run = card.timer == Timer.STOP
    if (card.timer != Timer.START && !run) return
    Box(
        contentAlignment = Alignment.Center,
        modifier = Modifier
            .size(Size.button)
            .clip(CircleShape)
            .clickable(enabled = enabled) {
                CoreBridge.post(if (run) Act.STOP_TIMER else Act.START_TIMER, card.task)
            }
            .semantics { contentDescription = if (run) Labels.STOP else Labels.START_TIMER }
            .testTag(if (run) "stop:${card.task}" else "start:${card.task}"),
    ) {
        Box(
            contentAlignment = Alignment.Center,
            modifier = Modifier
                .size(30.dp)
                .clip(CircleShape)
                .background(if (run) p.text else p.card)
                .let { if (run) it else it.border(1.dp, p.edge, CircleShape) },
        ) { Icon(if (run) "stop" else "play", if (run) p.bg else p.text, size = 14.dp) }
    }
}

/** The running card's tick (3.4) as the primary "Done": it ends the run too. */
@Composable
fun DonePill(card: Card, enabled: Boolean) {
    val p = Theme.colours
    Box(
        contentAlignment = Alignment.Center,
        modifier = Modifier
            .padding(end = 8.dp)
            .heightIn(min = 32.dp)
            .clip(RoundedCornerShape(Size.pillRadius))
            .background(p.accent)
            .clickable(enabled = enabled) { CoreBridge.post(Act.TICK, card.task) }
            .testTag("done:${card.task}")
            .padding(horizontal = 14.dp, vertical = 6.dp),
    ) { T(Labels.DONE, Theme.type.bodyBold, p.onAccent) }
}

/** The tick control (3.4): a ring, filled when ticked. */
@Composable
fun Tick(card: Card, enabled: Boolean) {
    val p = Theme.colours
    val fg = if (card.ticked) p.muted else p.text
    Box(
        contentAlignment = Alignment.Center,
        modifier = Modifier
            .size(Size.button)
            .clip(CircleShape)
            .clickable(enabled = enabled) {
                CoreBridge.post(if (card.ticked) Act.UNTICK else Act.TICK, card.task)
            }
            .testTag("tick:${card.task}"),
    ) {
        Box(
            Modifier
                .size(Size.tick)
                .clip(CircleShape)
                .background(if (card.ticked) fg else Color.Transparent)
                .border(2.dp, fg, CircleShape),
        )
    }
}

/** The step text of 10.7 ("k/n"), drawn as the canvas's bar; null when the card has none. */
fun stepsOf(card: Card): Pair<Int, Int>? {
    val t = card.texts.lastOrNull()?.text ?: return null
    val m = Regex("""^(\d+)/(\d+)$""").find(t) ?: return null
    val n = m.groupValues[2].toInt()
    return if (n > 0) m.groupValues[1].toInt() to n else null
}

/**
 * The texts of a card (10.7) on one line, joined by the separator, the
 * priority first; the step text is the bar below instead.  A tappable
 * note (8.4) opens its note, or closes it when it is the open one.
 */
@Composable
fun CardTexts(card: Card, s: Screen, inTaskView: Boolean, plain: Color) {
    val texts = if (stepsOf(card) != null) card.texts.dropLast(1) else card.texts
    if (texts.isEmpty() && card.priority == null) return
    Row(verticalAlignment = Alignment.CenterVertically) {
        var first = true
        if (card.priority != null) {
            T(card.priority, Theme.type.small, plain)
            first = false
        }
        for (t in texts) {
            if (!first) T(SEPARATOR, Theme.type.small, plain)
            first = false
            val open = s.noteUse != null && s.noteTask == card.task
            val m = if (t.tappable) {
                Modifier
                    .testTag("note:${card.task}")
                    .clickable {
                        CoreBridge.post(
                            if (open) Action(Act.CLOSE_NOTE, id = card.task)
                            else Action(Act.OPEN_NOTE, id = card.task, flag = inTaskView),
                        )
                    }
                    .padding(vertical = 4.dp)
            } else Modifier
            T(
                t.text, Theme.type.small, colourOf(t.colour, plain), m,
                decoration = if (t.tappable) TextDecoration.Underline else null, maxLines = 1,
            )
        }
    }
}

/** The bar of a card's steps: "k / n steps". */
@Composable
fun StepsBar(k: Int, n: Int, modifier: Modifier = Modifier, card: Card? = null) {
    val p = Theme.colours
    Row(verticalAlignment = Alignment.CenterVertically, modifier = modifier) {
        if (card != null && card.fold != Fold.NONE) {
            // 10.7: the card's fold control; a tap on the bar does the same.
            val open = card.fold == Fold.UNFOLDED
            Row(
                verticalAlignment = Alignment.CenterVertically,
                modifier = Modifier
                    .clip(RoundedCornerShape(12.dp))
                    .clickable { CoreBridge.post(if (open) Act.FOLD_STEPS else Act.UNFOLD_STEPS, card.task) }
                    .testTag("fold:${card.task}")
                    .padding(end = 6.dp, top = 4.dp, bottom = 4.dp),
            ) {
                StepsBarBody(k, n)
                Spacer(Modifier.width(4.dp))
                Icon(if (open) "up" else "down", p.muted, size = 14.dp)
            }
            return@Row
        }
        StepsBarBody(k, n)
    }
}

@Composable
private fun StepsBarBody(k: Int, n: Int) {
    val p = Theme.colours
    Row(verticalAlignment = Alignment.CenterVertically) {
        Box(Modifier.width(56.dp).height(6.dp).clip(RoundedCornerShape(3.dp)).background(p.well)) {
            Box(
                Modifier
                    .fillMaxWidth(k.coerceIn(0, n).toFloat() / n)
                    .height(6.dp)
                    .clip(RoundedCornerShape(3.dp))
                    .background(p.accent),
            )
        }
        Spacer(Modifier.width(8.dp))
        T("$k / $n ${Labels.STEPS.lowercase()}", Theme.type.tiny, p.muted)
    }
}

/**
 * The steps of an unfolded card (10.7): each with its icon, its title and
 * its tick, the only step control a card has (D-S-2).
 */
@Composable
fun CardSteps(card: Card, enabled: Boolean, modifier: Modifier = Modifier) {
    if (card.fold != Fold.UNFOLDED || card.steps.isEmpty()) return
    val p = Theme.colours
    Column(modifier = modifier) {
        for (st in card.steps) {
            Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.testTag("card-step:${st.step}")) {
                Box(Modifier.size(28.dp), contentAlignment = Alignment.Center) {
                    Icon(st.icon, if (st.ticked) p.muted else p.text, size = 16.dp)
                }
                Spacer(Modifier.width(6.dp))
                T(
                    st.title, Theme.type.body, if (st.ticked) p.muted else p.text, Modifier.weight(1f), maxLines = 2,
                    decoration = if (st.ticked) TextDecoration.LineThrough else null,
                )
                Box(
                    contentAlignment = Alignment.Center,
                    modifier = Modifier
                        .size(40.dp)
                        .clip(CircleShape)
                        .clickable(enabled = enabled) {
                            CoreBridge.post(if (st.ticked) Act.UNTICK_STEP else Act.TICK_STEP, st.step)
                        }
                        .testTag("card-step-tick:${st.step}"),
                ) {
                    Box(
                        Modifier
                            .size(16.dp)
                            .clip(CircleShape)
                            .background(if (st.ticked) p.muted else Color.Transparent)
                            .border(2.dp, if (st.ticked) p.muted else p.text, CircleShape),
                    )
                }
            }
        }
    }
}

/** An opened note (8.5) under its card: "Use N" and "Keep N'". */
@Composable
fun NoteButtons(s: Screen, modifier: Modifier = Modifier) {
    Column(modifier = modifier) {
        // 8.6: the note's history lines, above its buttons; not tappable.
        s.noteLines.forEachIndexed { i, line ->
            T(line.text, Theme.type.small, colourOf(line.colour), Modifier.testTag("note:line$i"))
        }
        if (s.noteLines.isNotEmpty()) Spacer(Modifier.height(6.dp))
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Button(s.noteUse ?: "", {
                CoreBridge.post(Action(Act.USE_USUAL, id = s.noteTask, n = s.noteMinutes))
            }, enabled = s.canEdit, filled = true, tag = "note:use")
            Button(s.noteKeep ?: "", { CoreBridge.post(Act.KEEP_LENGTH, s.noteTask) },
                enabled = s.canEdit, tag = "note:keep")
        }
    }
}

/** The timer control of 10.3, in the task view. */
@Composable
fun TimerControl(card: Card, enabled: Boolean) {
    when (card.timer) {
        Timer.START -> IconButton(
            "play", { CoreBridge.post(Act.START_TIMER, card.task) }, enabled = enabled,
            tag = "start:${card.task}", tint = Theme.colours.muted,
        )
        Timer.STOP -> IconButton(
            "stop", { CoreBridge.post(Act.STOP_TIMER, card.task) }, enabled = enabled,
            tag = "stop:${card.task}", tint = Theme.colours.accent,
        )
    }
}

/**
 * A card of the Day view (10.7), as the canvas's phone row.  A tap
 * anywhere but on its tick, its note or its Undo opens its task view.
 * The running card is raised, with its texts in the accent.  A long press
 * lifts it, to drop elsewhere (Drag.kt).
 */
@Composable
fun CardRow(card: Card, s: Screen, from: DragFrom, zone: Zone, order: List<String>) {
    val p = Theme.colours
    val running = card.timer == Timer.STOP
    val steps = stepsOf(card)
    val drag = LocalDrag.current
    val lifted = drag.card?.task == card.task
    val buzz = liftFeedback()
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .dropCard(drag, zone, card.task, order)
            .dragCard(drag, card, from, s.canEdit, buzz)
            .alpha(if (lifted) 0.35f else 1f)
            .background(if (running) p.raised else Color.Transparent)
            .clickable { if (!drag.active) CoreBridge.post(Act.OPEN_TASK, card.task) }
            .testTag("card:${card.task}"),
    ) {
        Row(
            verticalAlignment = Alignment.CenterVertically,
            modifier = Modifier.padding(start = 12.dp, end = 2.dp, top = 6.dp, bottom = 6.dp),
        ) {
            IconDot(if (card.ticked) "check" else card.icon, card.icon, if (running) p.accent else null)
            Spacer(Modifier.width(12.dp))
            Column(Modifier.weight(1f)) {
                T(
                    card.title, Theme.type.bodyBold, if (card.ticked) p.muted else p.text, maxLines = 2,
                    decoration = if (card.ticked) TextDecoration.LineThrough else null,
                )
                CardTexts(card, s, inTaskView = false, plain = if (running) p.accent else p.muted)
            }
            // One tap starts or stops the timer (10.3); the running card's
            // tick is a primary "Done", which also ends its run (3.4).
            CardTimer(card, s.canEdit)
            if (running) DonePill(card, s.canEdit) else Tick(card, s.canEdit)
        }
        val inset = Modifier.padding(start = 60.dp, end = 12.dp, bottom = 8.dp)
        if (steps != null) StepsBar(steps.first, steps.second, inset, card)
        CardSteps(card, s.canEdit, Modifier.padding(start = 54.dp, end = 2.dp, bottom = 4.dp))
        if (s.noteUse != null && s.noteTask == card.task && s.task == null) NoteButtons(s, inset)
        UndoLine(card.lengthUndo, inset, tag = "undo:${card.task}")
        UndoLine(card.typedUndo, inset, tag = "typed-undo:${card.task}")
    }
}

@Composable
fun Gap(h: androidx.compose.ui.unit.Dp = Size.gap) = Spacer(Modifier.height(h))

/** Rows of buttons that wrap. */
@OptIn(androidx.compose.foundation.layout.ExperimentalLayoutApi::class)
@Composable
fun ButtonRow(content: @Composable () -> Unit) {
    androidx.compose.foundation.layout.FlowRow(
        horizontalArrangement = Arrangement.spacedBy(8.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) { content() }
}
