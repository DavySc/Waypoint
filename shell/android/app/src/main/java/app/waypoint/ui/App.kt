package app.waypoint.ui

import androidx.activity.compose.BackHandler
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import app.waypoint.Updater
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.draw.clip
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.border
import android.app.Activity
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.scrollBy
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.layout.boundsInRoot
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.unit.dp
import app.waypoint.Act
import app.waypoint.Action
import app.waypoint.CoreBridge
import app.waypoint.Screen
import app.waypoint.Timer
import app.waypoint.View
import kotlinx.coroutines.delay

/** The tabs of the phone canvas's bar. */
private const val TAB_TODO = 0
private const val TAB_TODAY = 1
private const val TAB_FOCUS = 2

/**
 * Everything shown: the view of the screen, the bar, and on top the task
 * view, "+" and the question of 6.5, as the screen says.  Draws exactly
 * the screen (waypoint.h); Focus is the running task's task view drawn
 * whole-screen.
 */
@Composable
fun App(s: Screen, onChangeFolder: () -> Unit, onExport: () -> Unit = {}) {
    val p = Theme.colours
    var focus by remember { mutableStateOf(false) }
    // The running card (10.3) of the Day view, for Focus.
    val running = s.parts.flatMap { it.cards }.firstOrNull { it.timer == Timer.STOP }
    if (s.view != View.DAY && focus) focus = false
    // The widget or a reminder opened the app on today (MainActivity.ACTION_OPEN, ACTION_ADD).
    LaunchedEffect(app.waypoint.MainActivity.opened) {
        if (app.waypoint.MainActivity.opened > 0) focus = false
    }
    LaunchedEffect(app.waypoint.MainActivity.addRequested) {
        if (app.waypoint.MainActivity.addRequested > 0) adding = true
    }
    LaunchedEffect(focus, running?.task, s.task?.card?.task) {
        if (focus && running != null && s.task?.card?.task != running.task && !CoreBridge.waiting) {
            CoreBridge.post(Act.OPEN_TASK, running.task)
        }
    }
    val focusTask = s.task?.takeIf { focus && it.card.task == running?.task }
    val drag = remember { DragState() }
    val scroll = rememberScrollState()
    // Scrolls while a lifted card is held at the top or bottom of the view.
    LaunchedEffect(drag.active) {
        while (drag.active) {
            val v = drag.viewport
            val y = drag.finger.y
            val edge = 72f
            if (v.height > 0f && y < v.top + edge) scroll.scrollBy(-14f)
            else if (v.height > 0f && y > v.bottom - edge) scroll.scrollBy(14f)
            delay(16)
        }
    }
    val tab = when {
        focus -> TAB_FOCUS
        s.view == View.TODO -> TAB_TODO
        s.view == View.DAY || s.view == View.MONTH -> TAB_TODAY
        else -> -1
    }
    CompositionLocalProvider(LocalDrag provides drag) {
        // The lifted card is drawn in the root's coordinates, outside the insets.
        Box(Modifier.fillMaxSize()) {
            Box(Modifier.fillMaxSize().background(p.bg).safeDrawingPadding()) {
                Column(Modifier.fillMaxSize()) {
                    if (s.banner != null) {
                        T(
                            s.banner, Theme.type.bodyBold, p.warn,
                            Modifier.fillMaxWidth().background(p.well).padding(horizontal = Size.pad, vertical = 8.dp)
                                .testTag("banner"),
                        )
                    }
                    Column(
                        Modifier
                            .weight(1f)
                            .fillMaxWidth()
                            .onGloballyPositioned { drag.viewport = it.boundsInRoot() }
                            .verticalScroll(scroll, enabled = !drag.active)
                            // Swiped sideways, the Day view goes to the next or the previous day.
                            // Children come first: a lifted card or the week strip consumes
                            // its own moves, so this sees only a swipe of the day itself.
                            .let { if (!focus && s.view == View.DAY && s.task == null) it.daySwipe(s.day) else it }
                            .padding(start = Size.pad, end = Size.pad, top = 28.dp, bottom = 8.dp)
                            .testTag("view"),
                    ) {
                        when {
                            focus -> FocusView(s, focusTask)
                            s.view == View.TODO -> TodoView(s)
                            s.view == View.SETTINGS -> SettingsView(s, onChangeFolder, onExport)
                            s.view == View.MONTH -> MonthView(s)
                            else -> DayView(s)
                        }
                    }
                    Toast(s.deleteUndo, Modifier.padding(horizontal = Size.pad).align(Alignment.CenterHorizontally), tag = "undo:delete")
                    UpdateToast(Modifier.padding(horizontal = Size.pad).align(Alignment.CenterHorizontally))
                    ViewBar(tab, { pick ->
                        val wasFocus = focus
                        focus = pick == TAB_FOCUS
                        if (s.add != null) CoreBridge.post(Act.ADD_CANCEL)
                        if (wasFocus && !focus) s.task?.let { CoreBridge.post(Act.CLOSE_TASK, it.card.task) }
                        when (pick) {
                            TAB_TODO -> CoreBridge.post(Action(Act.SHOW_VIEW, n = View.TODO))
                            else -> {
                                // Today and Focus show today's Day view (10.2's "Today").
                                CoreBridge.post(Action(Act.SHOW_VIEW, n = View.DAY))
                                CoreBridge.post(Act.TODAY)
                            }
                        }
                    }, Modifier.padding(start = Size.pad, end = Size.pad, top = 8.dp, bottom = 20.dp))
                }
                val task = s.task
                if (task != null && focusTask == null) TaskSheet(s, task)
                s.add?.let { AddSheet(s, it) }
                if (s.question != null) QuestionSheet(s)
            }
            DragOverlay(drag)
        }
    }
    // Back closes what is on top, as its close control would.
    val task = s.task
    BackHandler(
        enabled = s.add != null || s.noteUse != null || s.panelOpen || (task != null && focusTask == null) ||
            (s.view == View.MONTH && !focus),
    ) {
        when {
            s.add != null -> CoreBridge.post(Act.ADD_CANCEL)
            s.noteUse != null -> CoreBridge.post(Act.CLOSE_NOTE, s.noteTask)
            task != null -> CoreBridge.post(Act.CLOSE_TASK, task.card.task)
            s.panelOpen -> CoreBridge.post(Act.CLOSE_PANEL)
            // Back from the Month view goes to the Day view it came from.
            else -> CoreBridge.post(Action(Act.SHOW_VIEW, n = View.DAY))
        }
    }
}

/** Shown before the first screen comes, and when the app must end with a text. */
@Composable
fun Message(text: String?, button: String? = null, onButton: () -> Unit = {}) {
    val p = Theme.colours
    Box(Modifier.fillMaxSize().background(p.bg).safeDrawingPadding(), contentAlignment = Alignment.Center) {
        Column(horizontalAlignment = Alignment.CenterHorizontally) {
            if (text != null) T(text, Theme.type.heading, p.text, Modifier.testTag("message"))
            if (button != null) {
                Gap(24.dp)
                Button(button, onButton, tag = "message:button")
            }
        }
    }
}

/** "A new version of Waypoint is ready" with Install and Later (README.md "Updates"). */
@Composable
private fun UpdateToast(modifier: Modifier) {
    if (Updater.ready == null || Updater.later) return
    val activity = LocalContext.current as? Activity ?: return
    val p = Theme.colours
    val shape = RoundedCornerShape(Size.cardRadius)
    Row(
        verticalAlignment = Alignment.CenterVertically,
        modifier = modifier
            .padding(top = 6.dp)
            .shadow(6.dp, shape)
            .clip(shape)
            .background(p.card)
            .border(1.dp, p.edge, shape)
            .testTag("update")
            .padding(start = 16.dp, end = 8.dp, top = 8.dp, bottom = 8.dp),
    ) {
        T(Labels.UPDATE_READY, Theme.type.body, p.text, Modifier.weight(1f, fill = false), maxLines = 2)
        Spacer(Modifier.width(10.dp))
        Button(Labels.LATER, { Updater.later = true }, tag = "update:later")
        Spacer(Modifier.width(6.dp))
        Button(Labels.INSTALL, { Updater.install(activity) }, filled = true, tag = "update:install")
    }
}

/** A sideways swipe over the Day view: left is the next day, right the previous one. */
private fun Modifier.daySwipe(day: String): Modifier = pointerInput(day) {
    val far = 64.dp.toPx()
    var swiped = 0f
    detectHorizontalDragGestures(
        onDragStart = { swiped = 0f },
        onDragEnd = { if (swiped <= -far) stepDays(1) else if (swiped >= far) stepDays(-1) },
    ) { change, dx ->
        change.consume()
        swiped += dx
    }
}
