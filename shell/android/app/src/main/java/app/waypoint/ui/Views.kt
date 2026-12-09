package app.waypoint.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.style.TextDecoration
import androidx.compose.ui.unit.dp
import app.waypoint.Act
import app.waypoint.CoreBridge
import app.waypoint.Field
import app.waypoint.FieldKind
import app.waypoint.Screen

private val PART_ICONS = listOf("clock", "sunrise", "sun", "moon")

/** The Day view (10.2). */
@Composable
fun DayView(s: Screen) {
    val p = Theme.colours
    Row(verticalAlignment = Alignment.CenterVertically) {
        T(s.weekday ?: "", Theme.type.title, p.text, Modifier.weight(1f).testTag("weekday"))
        IconButton("left", { CoreBridge.post(Act.PREVIOUS_DAY) }, tag = "prev")
        Button(Labels.TODAY, { CoreBridge.post(Act.TODAY) }, tag = "today")
        IconButton("right", { CoreBridge.post(Act.NEXT_DAY) }, tag = "next")
    }
    Row(verticalAlignment = Alignment.CenterVertically) {
        T(s.date ?: "", Theme.type.small, p.muted)
        if (s.dayLine.text.isNotEmpty()) {
            T(SEPARATOR, Theme.type.small, p.muted)
            val line = s.dayLine
            T(
                line.text, Theme.type.small, colourOf(line.colour),
                Modifier
                    .testTag("dayline")
                    .let { if (line.tappable) it.clickable { CoreBridge.post(Act.OPEN_PANEL) } else it },
                decoration = if (line.tappable) TextDecoration.Underline else null,
            )
        }
    }
    UndoLine(s.moveUndo, tag = "undo:move")
    Gap()
    s.parts.forEachIndexed { i, part ->
        CardList(
            part.cards, s.canEdit,
            header = {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    modifier = Modifier
                        .fillMaxWidth()
                        .background(p.parts[i])
                        .padding(horizontal = 14.dp, vertical = 8.dp),
                ) {
                    Icon(PART_ICONS[i], p.text, size = 16.dp)
                    Spacer(Modifier.width(10.dp))
                    T(part.heading.uppercase(), Theme.type.caps, p.text)
                }
            },
            footer = {
                CoreField(
                    Field(FieldKind.CREATE_TASK, index = i), part.create, Labels.ADD_TASK,
                    Modifier.padding(10.dp), tag = "create:$i",
                )
            },
        )
        Gap()
    }
}

/** The To-do view (4.1). */
@Composable
fun TodoView(s: Screen) {
    val p = Theme.colours
    T(Labels.TODO, Theme.type.title, p.text)
    Gap()
    CoreField(Field(FieldKind.CREATE_TODO), s.createTodo, Labels.ADD_TODO, tag = "create:todo")
    UndoLine(s.moveUndo, tag = "undo:move")
    Gap()
    for (g in s.groups) {
        Box(
            Modifier
                .clip(RoundedCornerShape(Size.pillRadius))
                .background(p.well)
                .padding(horizontal = 12.dp, vertical = 2.dp),
        ) {
            T(g.heading.uppercase(), Theme.type.caps, p.text)
        }
        Gap(8.dp)
        CardList(g.cards, s.canEdit)
        Gap()
    }
}

/** Settings (10.2): the budgets of 3.9, the folder of 3.10, the lines of 1.9 and 1.14. */
@Composable
fun SettingsView(s: Screen, onChangeFolder: () -> Unit) {
    val p = Theme.colours
    T(Labels.VIEWS[2], Theme.type.title, p.text)
    Label(Labels.BUDGETS)
    s.budgets.forEachIndexed { i, b ->
        Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.padding(vertical = 3.dp)) {
            T(Labels.WEEKDAYS[i], Theme.type.body, p.text, Modifier.weight(1f))
            CoreField(
                Field(FieldKind.BUDGET, index = i), b, "", Modifier.width(120.dp), number = true,
                tag = "budget:$i",
            )
        }
    }
    Label(Labels.FOLDER)
    T(s.folder ?: "", Theme.type.body, p.text, Modifier.testTag("folder"))
    Gap(8.dp)
    Button(Labels.CHANGE, {
        CoreBridge.post(Act.CHANGE_FOLDER_TAPPED)
        onChangeFolder()
    }, enabled = s.canEdit, tag = "change-folder")
    for (line in listOfNotNull(s.folderError, s.damagedLines, s.clockWarning)) {
        Gap(8.dp)
        T(line, Theme.type.small, p.warn)
    }
}

/** The bar of the three views. */
@Composable
fun ViewBar(view: Int, modifier: Modifier = Modifier) {
    val p = Theme.colours
    // To-do, Day, Settings, as the phone canvas orders To-do and Today.
    val order = listOf(app.waypoint.View.TODO, app.waypoint.View.DAY, app.waypoint.View.SETTINGS)
    Row(
        horizontalArrangement = Arrangement.SpaceEvenly,
        modifier = modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(Size.pillRadius + 4.dp))
            .background(p.well)
            .padding(4.dp),
    ) {
        for (v in order) {
            val on = v == view
            Box(
                contentAlignment = Alignment.Center,
                modifier = Modifier
                    .weight(1f)
                    .clip(RoundedCornerShape(Size.pillRadius))
                    .background(if (on) p.card else p.well)
                    .clickable { CoreBridge.post(app.waypoint.Action(Act.SHOW_VIEW, n = v)) }
                    .testTag("view:$v")
                    .padding(vertical = 12.dp),
            ) {
                T(Labels.VIEWS[v], if (on) Theme.type.bodyBold else Theme.type.body, if (on) p.text else p.muted)
            }
        }
    }
}
