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
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.TextRange
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.TextFieldValue
import androidx.compose.ui.text.style.TextDecoration
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import app.waypoint.Act
import app.waypoint.Action
import app.waypoint.Card
import app.waypoint.Colour
import app.waypoint.CoreBridge
import app.waypoint.Field
import app.waypoint.Input
import app.waypoint.Timer
import app.waypoint.UndoOffer
import app.waypoint.WpText

/* Names of controls the screen does not name, the same as the Windows
   shell's (shell/windows/src/ui.c).  Every other text drawn comes from the
   core (spec/STACK.md: "All text comes from the core"). */
object Labels {
    const val TODAY = "Today"
    val VIEWS = listOf("Day", "To-do", "Settings")
    const val ADD_TASK = "Add a task"
    const val ADD_TODO = "Add it to your list"
    const val ADD_STEP = "Add a step"
    const val BUDGETS = "Minutes per day"
    val WEEKDAYS = listOf("Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday")
    const val FOLDER = "Folder"
    const val CHANGE = "Change"
    const val TITLE = "Title"
    const val LENGTH = "Length in minutes"
    const val PRIORITY = "Priority"
    val PRIOS = listOf("No priority", "Low", "Medium", "High")
    const val ICON = "Icon"
    const val START = "Start time"
    const val CLEAR = "Clear"
    const val PUT = "Put it on"
    const val TODO = "To-do"
    val PARTS = listOf("Anytime", "Morning", "Afternoon", "Evening")
    const val STEPS = "Steps"
    const val DELETE = "Delete task"
    const val MOVE = "Move"
    const val STILL_WORKING = "Still working"
    const val STOP_NOW = "Stop now"
    const val SAVE = "Save"
    const val CLOSE = "Close"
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
) {
    BasicText(
        text = text,
        style = style.copy(color = colour, textDecoration = decoration),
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

/** A pill button. `filled` is the accent button (the blue Move of 5.4). */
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
        selected -> p.raised
        else -> p.card
    }
    val fg = if (filled) p.onAccent else if (selected) p.accent else p.text
    Box(
        contentAlignment = Alignment.Center,
        modifier = modifier
            .heightIn(min = 40.dp)
            .clip(RoundedCornerShape(Size.pillRadius))
            .background(bg)
            .border(1.dp, if (filled) p.accent else p.edge, RoundedCornerShape(Size.pillRadius))
            .clickable(enabled = enabled, onClick = onClick)
            .alpha(if (enabled) 1f else 0.4f)
            .padding(horizontal = 16.dp, vertical = 8.dp)
            .let { if (tag != null) it.testTag(tag) else it },
    ) {
        T(label, Theme.type.bodyBold, fg)
    }
}

/** A round icon button. */
@Composable
fun IconButton(
    icon: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    enabled: Boolean = true,
    tag: String? = null,
    tint: Color = Theme.colours.text,
) {
    Box(
        contentAlignment = Alignment.Center,
        modifier = modifier
            .size(Size.button)
            .clip(CircleShape)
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
            Box(
                contentAlignment = Alignment.CenterStart,
                modifier = Modifier
                    .fillMaxWidth()
                    .heightIn(min = Size.field)
                    .clip(RoundedCornerShape(Size.cardRadius))
                    .background(p.card)
                    .border(1.dp, p.edge, RoundedCornerShape(Size.cardRadius))
                    .padding(horizontal = 14.dp, vertical = 10.dp),
            ) {
                if (value.text.isEmpty()) T(placeholder, style, p.line)
                inner()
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
 * word is the control (after the last separator).
 */
@Composable
fun UndoLine(offer: UndoOffer, modifier: Modifier = Modifier, tag: String = "undo") {
    val text = offer.text ?: return
    val p = Theme.colours
    val cut = text.lastIndexOf(SEPARATOR)
    val lead = if (cut >= 0) text.substring(0, cut + SEPARATOR.length) else ""
    val control = if (cut >= 0) text.substring(cut + SEPARATOR.length) else text
    Row(modifier = modifier.padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
        if (lead.isNotEmpty()) T(lead, Theme.type.small, p.muted)
        T(
            control, Theme.type.small.copy(fontWeight = Theme.type.bodyBold.fontWeight), p.accent,
            Modifier
                .testTag(tag)
                .clickable {
                    CoreBridge.post(
                        Action(Act.UNDO, id = offer.task, undoField = offer.field, stamp = offer.stamp),
                    )
                }
                .padding(vertical = 4.dp, horizontal = 2.dp),
        )
    }
}

/** The icon of a card, on its tint. */
@Composable
fun IconDot(name: String, size: androidx.compose.ui.unit.Dp = Size.iconDot) {
    val p = Theme.colours
    val f = iconFamily(name)
    Box(
        contentAlignment = Alignment.Center,
        modifier = Modifier.size(size).clip(CircleShape).background(p.tintBg[f]),
    ) {
        Icon(name, p.tintFg[f])
    }
}

/** The tick control (3.4). */
@Composable
fun Tick(card: Card, enabled: Boolean) {
    val p = Theme.colours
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
            contentAlignment = Alignment.Center,
            modifier = Modifier
                .size(Size.tick)
                .clip(CircleShape)
                .background(if (card.ticked) p.text else Color.Transparent)
                .border(2.dp, p.text, CircleShape),
        ) {
            if (card.ticked) Icon("check", p.card, size = 14.dp)
        }
    }
}

/** The texts of a card (10.7), joined by the separator; a tappable note opens it (8.5). */
@Composable
fun CardTexts(card: Card, inTaskView: Boolean) {
    if (card.texts.isEmpty() && card.priority == null) return
    Row(verticalAlignment = Alignment.CenterVertically) {
        var first = true
        if (card.priority != null) {
            T(card.priority, Theme.type.small, Theme.colours.text)
            first = false
        }
        for (t in card.texts) {
            if (!first) T(SEPARATOR, Theme.type.small, Theme.colours.muted)
            first = false
            NoteText(t, card.task, inTaskView)
        }
    }
}

@Composable
private fun NoteText(t: WpText, task: String, inTaskView: Boolean) {
    val m = if (t.tappable) {
        Modifier
            .testTag("note:$task")
            .clickable { CoreBridge.post(Action(Act.OPEN_NOTE, id = task, flag = inTaskView)) }
    } else Modifier
    T(
        t.text, Theme.type.small, colourOf(t.colour), m,
        decoration = if (t.tappable) TextDecoration.Underline else null, maxLines = 1,
    )
}

/** The timer control of 10.3 and the large timer display of 10.4. */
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
 * A card (10.7).  A tap anywhere but on its controls or a tappable note
 * opens its task view.
 */
@Composable
fun CardRow(card: Card, canEdit: Boolean, modifier: Modifier = Modifier) {
    val p = Theme.colours
    val running = card.timer == Timer.STOP
    Column(
        modifier = modifier
            .fillMaxWidth()
            .background(if (running) p.raised else p.card)
            .clickable { CoreBridge.post(Act.OPEN_TASK, card.task) }
            .testTag("card:${card.task}")
            .padding(start = 12.dp, end = 4.dp, top = 10.dp, bottom = 10.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            IconDot(card.icon)
            Spacer(Modifier.width(12.dp))
            Column(Modifier.weight(1f)) {
                T(
                    card.title, Theme.type.bodyBold, p.text, maxLines = 2,
                    decoration = if (card.ticked) TextDecoration.LineThrough else null,
                )
                CardTexts(card, inTaskView = false)
            }
            TimerControl(card, canEdit)
            Tick(card, canEdit)
        }
        if (card.timerDisplay != null) {
            T(card.timerDisplay, Theme.type.heading, p.accent, Modifier.padding(start = 46.dp, top = 4.dp))
        }
        UndoLine(card.lengthUndo, Modifier.padding(start = 46.dp), tag = "undo:${card.task}")
    }
}

/** A list of cards in one rounded block, with lines between them. */
@Composable
fun CardList(cards: List<Card>, canEdit: Boolean, header: (@Composable () -> Unit)? = null, footer: (@Composable () -> Unit)? = null) {
    val p = Theme.colours
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(Size.partRadius))
            .background(p.card)
            .border(1.dp, p.edge, RoundedCornerShape(Size.partRadius)),
    ) {
        header?.invoke()
        cards.forEachIndexed { i, c ->
            if (i > 0 || header != null) Box(Modifier.fillMaxWidth().height(1.dp).background(p.edge))
            CardRow(c, canEdit)
        }
        footer?.invoke()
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
