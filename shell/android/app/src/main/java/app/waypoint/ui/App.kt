package app.waypoint.ui

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.unit.dp
import app.waypoint.Act
import app.waypoint.CoreBridge
import app.waypoint.Screen
import app.waypoint.View

/**
 * Everything shown: the view of the screen, the bar of views, and on top
 * the task view, the panel, an opened note and the question of 6.5, as
 * the screen says.  Draws exactly the screen (waypoint.h).
 */
@Composable
fun App(s: Screen, onChangeFolder: () -> Unit) {
    val p = Theme.colours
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
                    .verticalScroll(rememberScrollState())
                    .padding(horizontal = Size.pad, vertical = 16.dp)
                    .testTag("view"),
            ) {
                when (s.view) {
                    View.TODO -> TodoView(s)
                    View.SETTINGS -> SettingsView(s, onChangeFolder)
                    else -> DayView(s)
                }
            }
            UndoLine(s.deleteUndo, Modifier.padding(horizontal = Size.pad), tag = "undo:delete")
            ViewBar(s.view, Modifier.padding(horizontal = Size.pad, vertical = 10.dp))
        }
        val task = s.task
        if (task != null) TaskSheet(s, task)
        if (s.panelOpen) PanelSheet(s)
        if (s.noteUse != null) NoteSheet(s)
        if (s.question != null) QuestionSheet(s)
    }
    // Back closes what is on top, as its close control would.
    val task = s.task
    BackHandler(enabled = s.noteUse != null || s.panelOpen || task != null) {
        when {
            s.noteUse != null -> CoreBridge.post(Act.CLOSE_NOTE, s.noteTask)
            s.panelOpen -> CoreBridge.post(Act.CLOSE_PANEL)
            task != null -> CoreBridge.post(Act.CLOSE_TASK, task.card.task)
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
