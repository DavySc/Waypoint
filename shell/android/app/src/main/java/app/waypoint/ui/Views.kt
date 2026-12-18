package app.waypoint.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.unit.IntOffset
import androidx.compose.foundation.layout.offset
import androidx.compose.runtime.remember
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextDecoration
import androidx.compose.ui.unit.dp
import app.waypoint.Act
import app.waypoint.Action
import app.waypoint.Card
import app.waypoint.CoreBridge
import app.waypoint.Field
import app.waypoint.FieldKind
import app.waypoint.Screen
import app.waypoint.TaskView
import java.time.LocalDate
import kotlin.math.roundToInt

private val PART_ICONS = listOf("clock", "sunrise", "sun", "moon")
private val WEEK = listOf("MON", "TUE", "WED", "THU", "FRI", "SAT", "SUN")

/** DragFrom.prio of a card on a day: no To-do group takes it. */
private const val NO_GROUP = -99

fun dayOf(s: Screen): LocalDate = runCatching { LocalDate.parse(s.day) }.getOrNull() ?: LocalDate.now()

/** Moves the Day view `delta` days with the core's previous and next controls (10.2). */
fun stepDays(delta: Long) {
    repeat(kotlin.math.abs(delta).toInt()) {
        CoreBridge.post(if (delta > 0) Act.NEXT_DAY else Act.PREVIOUS_DAY)
    }
}

/** The Day view (10.2), as the canvas's "Phone: Today". */
@OptIn(androidx.compose.foundation.layout.ExperimentalLayoutApi::class)
@Composable
fun DayView(s: Screen) {
    val p = Theme.colours
    val cards = s.parts.flatMap { it.cards }
    Row(verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            T(s.weekday ?: "", Theme.type.title, p.text, Modifier.testTag("weekday"))
            // Wraps, so the day line is never squeezed out on a narrow phone.
            androidx.compose.foundation.layout.FlowRow {
                T(s.date ?: "", Theme.type.body, p.muted)
                if (cards.isNotEmpty()) {
                    T(SEPARATOR + "${cards.count { it.ticked }} of ${cards.size} done", Theme.type.body, p.muted)
                }
                if (s.dayLine.text.isNotEmpty()) {
                    T(SEPARATOR, Theme.type.body, p.muted)
                    val line = s.dayLine
                    T(
                        line.text, Theme.type.bodyBold, colourOf(line.colour),
                        Modifier
                            .testTag("dayline")
                            .let { if (line.tappable) it.clickable { CoreBridge.post(Action(Act.OPEN_PANEL, day = s.day)) } else it },
                        decoration = if (line.tappable) TextDecoration.Underline else null,
                    )
                }
            }
        }
        IconButton("settings", { CoreBridge.post(Action(Act.SHOW_VIEW, n = app.waypoint.View.SETTINGS)) },
            tag = "settings", tint = p.muted)
        // 10.9: the month around the day shown.
        IconButton("month", { CoreBridge.post(Action(Act.SHOW_VIEW, n = app.waypoint.View.MONTH)) },
            tag = "month", tint = p.muted)
        Spacer(Modifier.width(8.dp))
        // 3.12: the add sheet, on the day shown in Anytime.
        IconButton("plus", { CoreBridge.post(Action(Act.OPEN_ADD, flag = true, day = s.day, n = 0)) },
            enabled = s.canEdit, tag = "add", boxed = true)
    }
    Gap(16.dp)
    WeekStrip(s)
    Gap(16.dp)
    // 10.10, on today: "Next: <title>" with one-tap Start (Tiimo's "Start now").
    val today = s.days.firstOrNull()
    if (today?.next != null && today.nextText != null) {
        NextLine(today.nextText, today.next, s.canEdit)
        Gap()
    }
    if (s.panelOpen) {
        Panel(s)
        Gap()
    }
    UndoLine(s.dayMoveUndo, Modifier.padding(horizontal = 2.dp), tag = "undo:move")
    val drag = LocalDrag.current
    s.parts.forEachIndexed { i, part ->
        val zone = Zone.Part(s.day, i)
        val order = part.cards.map { it.task }
        Column(
            Modifier
                .fillMaxWidth()
                .dropZone(drag, zone)
                .clip(RoundedCornerShape(Size.partRadius))
                .background(p.card)
                .border(if (drag.over(zone)) 2.dp else 1.dp, if (drag.over(zone)) p.accent else p.edge,
                    RoundedCornerShape(Size.partRadius))
                .testTag("part:$i"),
        ) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                modifier = Modifier.fillMaxWidth().background(p.parts[i]).padding(horizontal = 12.dp, vertical = 2.dp),
            ) {
                Icon(PART_ICONS[i], p.text, size = 16.dp)
                Spacer(Modifier.width(8.dp))
                T("${part.heading.uppercase()} (${part.cards.size})", Theme.type.caps, p.text, Modifier.weight(1f))
                // 3.12: the add sheet, on this day in this part.
                IconButton(
                    "plus", { CoreBridge.post(Action(Act.OPEN_ADD, flag = true, day = s.day, n = i)) },
                    Modifier.size(28.dp), enabled = s.canEdit, tag = "add:$i",
                )
            }
            for (c in part.cards) {
                Box(Modifier.fillMaxWidth().heightIn(min = 1.dp).background(p.edge).padding(top = 1.dp))
                CardRow(c, s, DragFrom(s.day, i, NO_GROUP), zone, order)
            }
            if (part.cards.isEmpty()) {
                Box(Modifier.fillMaxWidth().background(p.edge).padding(top = 1.dp))
                T(
                    Labels.NOTHING_PLANNED, Theme.type.small, p.muted,
                    Modifier.fillMaxWidth().padding(vertical = 14.dp, horizontal = 12.dp),
                    align = TextAlign.Center,
                )
            }
        }
        Gap()
    }
}

/** The next task's line (10.10) and its Start: one tap starts its timer. */
@Composable
fun NextLine(text: String, task: String, enabled: Boolean) {
    val p = Theme.colours
    Row(
        verticalAlignment = Alignment.CenterVertically,
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(Size.cardRadius))
            .background(p.card)
            .border(1.dp, p.edge, RoundedCornerShape(Size.cardRadius))
            .padding(start = 14.dp, end = 6.dp, top = 6.dp, bottom = 6.dp)
            .testTag("next"),
    ) {
        T(text, Theme.type.bodyBold, p.text, Modifier.weight(1f), maxLines = 1)
        Row(
            verticalAlignment = Alignment.CenterVertically,
            modifier = Modifier
                .heightIn(min = 36.dp)
                .clip(RoundedCornerShape(Size.pillRadius))
                .background(p.well)
                .clickable(enabled = enabled) { CoreBridge.post(Act.START_TIMER, task) }
                .testTag("next:start")
                .padding(horizontal = 14.dp, vertical = 6.dp),
        ) {
            T(Labels.START_TIMER, Theme.type.bodyBold, p.text)
            Spacer(Modifier.width(6.dp))
            Icon("play", p.text, size = 14.dp)
        }
    }
}

/** The week of the day shown; a tap goes to a day, a swipe a week on or back. */
@Composable
private fun WeekStrip(s: Screen) {
    val p = Theme.colours
    val shown = dayOf(s)
    val monday = shown.minusDays((shown.dayOfWeek.value - 1).toLong())
    var swiped = 0f
    Row(
        horizontalArrangement = Arrangement.spacedBy(4.dp),
        modifier = Modifier
            .fillMaxWidth()
            .testTag("week")
            .pointerInput(s.day) {
                detectHorizontalDragGestures(
                    onDragStart = { swiped = 0f },
                    onDragEnd = {
                        if (swiped < -80f) stepDays(7) else if (swiped > 80f) stepDays(-7)
                    },
                ) { change, dx ->
                    // Consumed: the Day view's own swipe (one day) must not also act.
                    change.consume()
                    swiped += dx
                }
            },
    ) {
        val drag = LocalDrag.current
        for (i in 0 until 7) {
            val d = monday.plusDays(i.toLong())
            val zone = Zone.WeekDay(d.toString())
            val hot = drag.over(zone)
            val on = d == shown || hot
            Column(
                horizontalAlignment = Alignment.CenterHorizontally,
                modifier = Modifier
                    .weight(1f)
                    .heightIn(min = 52.dp)
                    .dropZone(drag, zone)
                    .clip(RoundedCornerShape(12.dp))
                    .background(if (on) p.card else Color.Transparent)
                    .border(if (hot) 2.dp else 1.dp, if (hot) p.accent else if (on) p.edge else Color.Transparent,
                        RoundedCornerShape(12.dp))
                    .clickable { stepDays(d.toEpochDay() - shown.toEpochDay()) }
                    .testTag("week:$i")
                    .padding(vertical = 5.dp),
            ) {
                T(WEEK[i], Theme.type.caps.copy(letterSpacing = Theme.type.caps.letterSpacing * 0.75f), if (on) p.text else p.muted)
                T("%02d".format(d.dayOfMonth), Theme.type.heading, p.text)
            }
        }
    }
}

/** The panel (5.3) where the canvas draws it: on top of the day, edged in amber. */
@Composable
private fun Panel(s: Screen) {
    val p = Theme.colours
    val next = Labels.WEEKDAYS[dayOf(s).plusDays(1).dayOfWeek.value - 1]
    Column(
        Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(Size.cardRadius))
            .background(p.card)
            .border(1.dp, p.warn, RoundedCornerShape(Size.cardRadius))
            .testTag("panel")
            .padding(start = 12.dp, end = 12.dp, top = 8.dp, bottom = 12.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                T("${s.weekday ?: ""} is ${s.dayLine.text}", Theme.type.bodyBold, p.text)
                T(Labels.MOVE_HELP, Theme.type.small, p.muted)
            }
            IconButton("x", { CoreBridge.post(Act.CLOSE_PANEL) }, tag = "panel:close", tint = p.muted)
        }
        for (o in s.offers) {
            Gap(8.dp)
            Box(Modifier.fillMaxWidth().background(p.edge).padding(top = 1.dp))
            Gap(8.dp)
            Row(verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    T(o.title, Theme.type.bodyBold, p.text)
                    T(o.length + SEPARATOR + "to $next", Theme.type.small, p.muted)
                    for (l in o.lines) T(l.text, Theme.type.tiny.copy(fontWeight = Theme.type.bodyBold.fontWeight), colourOf(l.colour))
                }
                Spacer(Modifier.width(10.dp))
                Button(Labels.MOVE, { CoreBridge.post(Act.MOVE_TO_NEXT_DAY, o.task) },
                    enabled = s.canEdit, filled = o.primary, tag = "move:${o.task}")
            }
        }
    }
}

private fun groupMark(heading: String): String? = when (heading) {
    "High" -> "▲"
    "Medium" -> "●"
    "Low" -> "▼"
    DONE -> "✓"
    else -> null
}

/** 4.1: the group of the tasks ticked today; shown folded until opened. */
private const val DONE = "Done"

/**
 * The To-do view (4.1), as the canvas's "Phone: To-do" with Davy's To-do
 * look (2026-12-10): every group a pill with its count and a chevron that
 * folds it (kept; "Done" starts folded), its own input over its cards (a
 * soft field, or a dashed one when the group is empty), and each card its
 * "Today" and its tick.  A card swiped left is deleted (3.5; Undo in the
 * toast); a long press lifts it, to order it in its group or to drop it
 * on the Today tab or a day.
 */
@Composable
fun TodoView(s: Screen) {
    val p = Theme.colours
    val n = s.groups.filter { it.heading != DONE }.sumOf { it.cards.size }
    T(Labels.TODO, Theme.type.title, p.text)
    T(if (n == 1) "1 thing without a day" else "$n things without a day", Theme.type.body, p.muted)
    Gap(16.dp)
    UndoLine(s.moveUndo, Modifier.padding(horizontal = 2.dp, vertical = 4.dp), tag = "undo:move")
    Gap(8.dp)
    val drag = LocalDrag.current
    for (g in s.groups) {
        val tint = when (g.heading) {
            "High" -> p.parts[1]
            "Medium" -> p.parts[3]
            "Low" -> p.parts[2]
            else -> p.parts[0]
        }
        val done = g.heading == DONE
        val bit = todoBit(g.heading)
        val folded = bit != 0 && (ThemeChoice.todoFolded and bit) != 0
        Row(
            verticalAlignment = Alignment.CenterVertically,
            modifier = Modifier
                .clip(RoundedCornerShape(12.dp))
                .background(tint)
                .then(if (bit != 0) Modifier.clickable { ThemeChoice.fold(bit) } else Modifier)
                .testTag("fold:${if (done) "done" else g.prio.toString()}")
                .padding(horizontal = 12.dp, vertical = 2.dp),
        ) {
            groupMark(g.heading)?.let { T(it + " ", Theme.type.tiny, p.text) }
            T("${g.heading.uppercase()} (${g.cards.size})", Theme.type.caps, p.text)
            if (bit != 0) {
                Spacer(Modifier.width(4.dp))
                Icon(if (folded) "down" else "up", p.text, size = 14.dp)
            }
        }
        Gap(6.dp)
        if (folded) {
            Gap(6.dp)
            continue
        }
        val zone = Zone.Group(g.prio)
        val order = g.cards.map { it.task }
        Column(Modifier.fillMaxWidth().let { if (done) it else it.dropZone(drag, zone) }) {
            if (g.prio in 0..3) {
                // SPEC 3.2, 4.1: the group's own input; a task made there gets its priority.
                val field = Field(FieldKind.CREATE_TODO, index = g.prio)
                val empty = g.cards.isEmpty()
                CoreField(
                    field, g.create, if (empty) Labels.ADD_TODO_EMPTY[g.prio] else Labels.ADD_TODO,
                    tag = "create:todo:${g.prio}", dashed = empty, soft = !empty, trailing = {
                        if (empty) {
                            Box(
                                contentAlignment = Alignment.Center,
                                modifier = Modifier
                                    .size(30.dp)
                                    .clip(CircleShape)
                                    .background(p.well)
                                    .clickable(enabled = g.create.enabled) { CoreBridge.post(Action(Act.FIELD_ENTER, field)) },
                            ) { Icon("plus", p.muted, size = 16.dp) }
                        }
                    },
                )
                Gap(6.dp)
            }
            for (c in g.cards) {
                TodoRow(c, s, done, DragFrom("", -1, g.prio), zone, order)
                Gap(6.dp)
            }
        }
        Gap(10.dp)
    }
    Suggested(s)
}

/**
 * The suggested tasks under the To-do list (3.11, 4.5; Todo.dc.html): a
 * heading with its line and the refresh, then a row per suggestion with
 * "+" (add to To-do) or, once added, a check (take it back).
 */
@Composable
private fun Suggested(s: Screen) {
    if (s.suggestions.isEmpty()) return
    val p = Theme.colours
    val shape = RoundedCornerShape(Size.cardRadius)
    Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.testTag("suggested")) {
        Column(Modifier.weight(1f)) {
            T(Labels.SUGGESTED_HEADING, Theme.type.bodyBold, p.text)
            T(Labels.SUGGESTED_LINE, Theme.type.small, p.muted)
        }
        // Refresh works also while the folder is unavailable (4.5).
        IconButton("refresh", { CoreBridge.post(Act.SHOW_OTHER_SUGGESTIONS) }, tag = "suggested:other")
    }
    Gap(6.dp)
    s.suggestions.forEachIndexed { i, g ->
        Row(
            verticalAlignment = Alignment.CenterVertically,
            modifier = Modifier
                .fillMaxWidth()
                .clip(shape)
                .background(p.card)
                .border(1.dp, p.edge, shape)
                .padding(start = 8.dp, end = 2.dp, top = 5.dp, bottom = 5.dp),
        ) {
            IconDot(g.icon)
            Spacer(Modifier.width(12.dp))
            Column(Modifier.weight(1f)) {
                T(g.title, Theme.type.bodyBold, p.text, maxLines = 2)
                T(g.reason, Theme.type.small, p.muted)
            }
            IconButton(
                if (g.added) "check" else "plus",
                {
                    val kind = if (g.added) Act.TAKE_BACK_SUGGESTION else Act.ADD_SUGGESTION
                    CoreBridge.post(Action(kind, text = g.title, text2 = g.reason))
                },
                enabled = s.canEdit, tag = "suggestion:$i", tint = p.muted,
            )
        }
        Gap(6.dp)
    }
}

/**
 * A card on the To-do list: its own rounded row, with "Today" (3.6, the
 * phone canvas) and its tick (3.4).  Swiped left past a third of its width
 * it is deleted (3.5).
 */
@Composable
private fun TodoRow(card: Card, s: Screen, done: Boolean, from: DragFrom, zone: Zone, order: List<String>) {
    val p = Theme.colours
    val drag = LocalDrag.current
    val lifted = drag.card?.task == card.task
    val buzz = liftFeedback()
    var swipe by remember(card.task) { mutableStateOf(0f) }
    var rowWidth by remember { mutableStateOf(1f) }
    val shape = RoundedCornerShape(Size.cardRadius)
    Box(
        Modifier
            .fillMaxWidth()
            .onSizeChanged { rowWidth = it.width.toFloat().coerceAtLeast(1f) }
            .clip(shape)
            .background(if (swipe < 0f) p.warn else Color.Transparent),
    ) {
        if (swipe < 0f) {
            Icon("trash", p.onAccent, Modifier.align(Alignment.CenterEnd).padding(end = 20.dp))
        }
        Column(
            Modifier
                .fillMaxWidth()
                .dropCard(drag, zone, card.task, order)
                .pointerInput(card.task, s.canEdit) {
                    if (!s.canEdit) return@pointerInput
                    detectHorizontalDragGestures(
                        onDragEnd = {
                            if (swipe < -rowWidth / 3) CoreBridge.post(Act.DELETE_TASK, card.task)
                            swipe = 0f
                        },
                        onDragCancel = { swipe = 0f },
                    ) { change, dx ->
                        if (drag.active) return@detectHorizontalDragGestures
                        change.consume()
                        swipe = (swipe + dx).coerceIn(-rowWidth, 0f)
                    }
                }
                // Inside the swipe: a lifted card's moves are consumed here
                // first, so the swipe cannot take a drag that drifts sideways.
                .dragCard(drag, card, from, s.canEdit && !done, buzz)
                // After the inputs: the finger's moves are read where the card was.
                .offset { IntOffset(swipe.roundToInt(), 0) }
                .alpha(if (lifted) 0.35f else 1f)
                .clip(shape)
                .background(p.card)
                .border(1.dp, p.edge, shape)
                .clickable { if (!drag.active) CoreBridge.post(Act.OPEN_TASK, card.task) }
                .testTag("card:${card.task}")
                .padding(start = 8.dp, end = 2.dp, top = 5.dp, bottom = 5.dp),
        ) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                IconDot(if (card.ticked) "check" else card.icon, card.icon)
                Spacer(Modifier.width(12.dp))
                Column(Modifier.weight(1f)) {
                    T(
                        card.title, Theme.type.bodyBold, if (card.ticked) p.muted else p.text, maxLines = 2,
                        decoration = if (card.ticked) TextDecoration.LineThrough else null,
                    )
                    CardTexts(card, s, inTaskView = false, plain = p.muted)
                }
                if (!done) {
                    Spacer(Modifier.width(8.dp))
                    Button(Labels.TODAY, { CoreBridge.post(Act.PUT_ON_TODAY, card.task) },
                        enabled = s.canEdit, tag = "today:${card.task}")
                }
                Tick(card, s.canEdit)
            }
            val inset = Modifier.padding(start = 48.dp, top = 4.dp)
            stepsOf(card)?.let { StepsBar(it.first, it.second, inset, card) }
            CardSteps(card, s.canEdit, Modifier.padding(start = 42.dp))
            if (s.noteUse != null && s.noteTask == card.task && s.task == null) NoteButtons(s, inset)
            UndoLine(card.lengthUndo, inset, tag = "undo:${card.task}")
            UndoLine(card.typedUndo, inset, tag = "typed-undo:${card.task}")
        }
    }
}

/* Settings (10.2) is in SettingsPages.kt. */

/**
 * Focus, as the canvas's "Phone: Focus": the running task's view drawn
 * whole-screen, its large timer display (10.4) in a ring, its steps, and
 * Done (3.4) and Stop (6.2).  `t` is null when no timer runs.
 */
@Composable
fun FocusView(s: Screen, t: TaskView?) {
    val p = Theme.colours
    if (t == null) {
        Gap(80.dp)
        T(Labels.NOTHING_RUNNING, Theme.type.heading, p.text, Modifier.fillMaxWidth(), align = TextAlign.Center)
        Gap(8.dp)
        T(Labels.START_ONE, Theme.type.body, p.muted, Modifier.fillMaxWidth(), align = TextAlign.Center)
        val today = s.days.firstOrNull()
        if (today?.next != null && today.nextText != null && s.day == today.day) {
            Gap(24.dp)
            NextLine(today.nextText, today.next, s.canEdit)
        }
        return
    }
    val card = t.card
    // Tiimo's running timer (Mobbin, Tiimo "Focus"): the title and its texts
    // centred, a wide ring around the task's icon, the time large below it,
    // then the controls as pills.
    T(card.title, Theme.type.heading, p.text, Modifier.fillMaxWidth().testTag("focus:title"), align = TextAlign.Center)
    Gap(4.dp)
    Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
        CardTexts(card, s, inTaskView = true, plain = p.muted)
    }
    Gap(12.dp)
    // The ring: the share of the length still left while the display counts down.
    val display = card.timerDisplay ?: ""
    val secs = Regex("""^(\d+):(\d\d)$""").find(display)?.let { it.groupValues[1].toLong() * 60 + it.groupValues[2].toLong() }
    val len = t.length.content.toLongOrNull() ?: 0L
    val down = len > 0 && secs != null && secs <= len * 60 && card.texts.any { it.text.endsWith("left") }
    val frac = if (down) secs!!.toFloat() / (len * 60) else 1f
    val family = iconFamily(card.icon)
    Box(contentAlignment = Alignment.Center, modifier = Modifier.fillMaxWidth().padding(vertical = 8.dp)) {
        Canvas(Modifier.size(250.dp).testTag("focus:ring")) {
            val w = 26.dp.toPx()
            val inset = w / 2
            val arcSize = androidx.compose.ui.geometry.Size(size.width - 2 * inset, size.height - 2 * inset)
            val tl = androidx.compose.ui.geometry.Offset(inset, inset)
            drawArc(p.accent.copy(alpha = 0.16f), 0f, 360f, false, tl, arcSize, style = Stroke(w))
            drawArc(p.accent, -90f, 360f * frac, false, tl, arcSize, style = Stroke(w, cap = StrokeCap.Round))
        }
        Box(
            contentAlignment = Alignment.Center,
            modifier = Modifier.size(150.dp).clip(CircleShape).background(p.tintBg[family]),
        ) { Icon(card.icon, p.tintFg[family], size = 64.dp) }
    }
    Gap(4.dp)
    T(
        display,
        Theme.type.title.copy(fontSize = Theme.type.title.fontSize * 1.8f),
        p.text, Modifier.fillMaxWidth().testTag("focus:time"), align = TextAlign.Center,
    )
    if (down) T(Labels.MINUTES_LEFT, Theme.type.body, p.muted, Modifier.fillMaxWidth(), align = TextAlign.Center)
    Gap(12.dp)
    // Done is the primary control (the tick of 3.4, which ends the run too);
    // Stop is Tiimo's dark pause pill.
    Row(
        horizontalArrangement = Arrangement.spacedBy(12.dp, Alignment.CenterHorizontally),
        verticalAlignment = Alignment.CenterVertically,
        modifier = Modifier.fillMaxWidth(),
    ) {
        Button(Labels.DONE, { CoreBridge.post(Act.TICK, card.task) }, Modifier.width(132.dp),
            enabled = s.canEdit && !card.ticked, filled = true, tag = "focus:done")
        Box(
            contentAlignment = Alignment.Center,
            modifier = Modifier
                .heightIn(min = Size.button)
                .width(88.dp)
                .clip(RoundedCornerShape(Size.pillRadius))
                .background(p.text)
                .clickable(enabled = s.canEdit) { CoreBridge.post(Act.STOP_TIMER, card.task) }
                .semantics { contentDescription = Labels.STOP }
                .testTag("focus:stop"),
        ) { Icon("stop", p.bg, size = 16.dp) }
    }
    Gap(16.dp)
    UndoLine(card.lengthUndo, tag = "undo:${card.task}")
    UndoLine(card.typedUndo, tag = "typed-undo:${card.task}")
    Gap()
    for (step in t.steps) {
        Row(
            verticalAlignment = Alignment.CenterVertically,
            modifier = Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(Size.cardRadius))
                .background(p.card)
                .clickable(enabled = s.canEdit) {
                    CoreBridge.post(if (step.ticked) Act.UNTICK_STEP else Act.TICK_STEP, step.step)
                }
                .padding(start = 16.dp, end = 12.dp, top = 10.dp, bottom = 10.dp),
        ) {
            T(
                step.title.content, Theme.type.body, if (step.ticked) p.muted else p.text, Modifier.weight(1f),
                decoration = if (step.ticked) TextDecoration.LineThrough else null,
            )
            Box(
                Modifier
                    .size(Size.tick)
                    .clip(CircleShape)
                    .background(if (step.ticked) p.muted else Color.Transparent)
                    .border(2.dp, if (step.ticked) p.muted else p.text, CircleShape),
            )
        }
        Gap(8.dp)
    }
}

/** The bar of the phone canvas: To-do, Today, Focus. */
@Composable
fun ViewBar(selected: Int, onPick: (Int) -> Unit, modifier: Modifier = Modifier) {
    val p = Theme.colours
    val names = listOf(Labels.TODO, Labels.TODAY, Labels.FOCUS)
    // Davy (2026-12-12): icons, not names, as Tiimo's bar; the names stay for screen readers.
    val icons = listOf("list", "day", "timer")
    Row(
        modifier = modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(26.dp))
            .background(p.well)
            .padding(4.dp),
        horizontalArrangement = Arrangement.spacedBy(4.dp),
    ) {
        val drag = LocalDrag.current
        names.forEachIndexed { i, name ->
            // A card dropped on To-do goes to the list's end; on Today, to today's Anytime.
            val zone = when (i) {
                0 -> Zone.TodoTab
                1 -> Zone.TodayTab
                else -> null
            }
            val hot = zone != null && drag.over(zone)
            val on = i == selected || hot
            Box(
                contentAlignment = Alignment.Center,
                modifier = Modifier
                    .weight(1f)
                    .let { if (zone != null) it.dropZone(drag, zone) else it }
                    .clip(RoundedCornerShape(Size.pillRadius))
                    .background(if (on) p.card else p.well)
                    .border(2.dp, if (hot) p.accent else Color.Transparent, RoundedCornerShape(Size.pillRadius))
                    .clickable(role = Role.Tab) { onPick(i) }
                    .semantics {
                        contentDescription = name
                        this.selected = i == selected
                    }
                    .testTag("tab:$i")
                    .padding(vertical = 10.dp),
            ) {
                Icon(icons[i], if (on) p.text else p.muted, size = 24.dp)
            }
        }
    }
}
