package app.waypoint.ui

import android.app.TimePickerDialog
import android.content.Intent
import android.provider.Settings
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import app.waypoint.Act
import app.waypoint.CoreBridge
import app.waypoint.Field
import app.waypoint.FieldKind
import app.waypoint.ReminderPlan
import app.waypoint.ReminderPrefs
import app.waypoint.Reminding
import app.waypoint.Screen

/*
 * Settings (10.2), laid out as Tiimo's settings (Davy, 2026-12-12): a
 * list of rows with an icon, a value and a chevron, in groups under small
 * headings, each opening a page with a back button and its title in the
 * middle; switches and choices in rounded groups.  The content is the
 * rule book's (the seven budgets of 3.9, the folder of 3.10, the lines
 * of 1.9 and 1.14, "Your data" of 12.1) plus the shell's own: the theme
 * and the reminders.
 * Which page is open is the shell's state; leaving Settings closes it.
 */

private object Page {
    const val MAIN = 0
    const val BUDGETS = 1
    const val REMINDERS = 2
    const val THEME = 3
    const val FOLDER = 4
    const val DATA = 5
}

private var page by mutableIntStateOf(Page.MAIN)

private object Words {
    const val YOUR_DAY = "Your day"
    const val BUDGETS = "Day budgets"
    const val BUDGETS_LINE = "The time you plan for each day of the week."
    const val REMINDERS = "Reminders"
    const val LOOK = "Look"
    const val SYNC = "Files and sync"
    const val FOLDER = "Folder"
    const val DATA = "Your data"
    const val FOLDER_LINE = "Where Waypoint keeps its files. Share this folder with Syncthing to use Waypoint on more devices."
    const val ON = "On"
    const val OFF = "Off"
    const val VARIES = "Varies"
    const val A_DAY = "a day"
    const val TASKS = "Tasks"
    const val BEFORE = "Before a task"
    const val BEFORE_LINE = "For tasks with a start time"
    const val MINUTES_BEFORE = "Minutes before"
    const val AT_START = "When a task starts"
    const val TIME_UP = "When the time is up"
    const val TIME_UP_LINE = "While a timer runs on a task with a length"
    const val PARTS = "Parts of the day"
    const val PARTS_LINE = "What is still open in that part"
    const val AT = "At"
    const val BLOCKED = "Notifications are off for Waypoint"
    const val ALLOW = "Allow"
}

/** Settings (10.2): the list, or the page opened from it. */
@Composable
fun SettingsView(s: Screen, onChangeFolder: () -> Unit, onExport: () -> Unit = {}) {
    DisposableEffect(Unit) { onDispose { page = Page.MAIN } }
    BackHandler(enabled = page != Page.MAIN) { page = Page.MAIN }
    when (page) {
        Page.BUDGETS -> BudgetsPage(s)
        Page.REMINDERS -> RemindersPage()
        Page.THEME -> ThemePage()
        Page.FOLDER -> FolderPage(s, onChangeFolder)
        Page.DATA -> {
            PageHeader(Words.DATA)
            DataSection(onExport)
        }
        else -> MainPage(s)
    }
}

@Composable
private fun MainPage(s: Screen) {
    val p = Theme.colours
    // As Tiimo's: a round back button, the gear and a bold title, then plain
    // rows under bold section headings, each with an icon, a value and a chevron.
    IconButton("left", {
        CoreBridge.post(app.waypoint.Action(Act.SHOW_VIEW, n = app.waypoint.View.DAY))
        CoreBridge.post(Act.TODAY)
    }, tag = "settings:close", boxed = true)
    Gap(16.dp)
    Row(verticalAlignment = Alignment.CenterVertically) {
        Icon("settings", p.text, size = 26.dp)
        Box(Modifier.width(10.dp))
        T(Labels.SETTINGS, Theme.type.bodyBold.copy(fontSize = 28.sp, lineHeight = 34.sp), p.text)
    }
    Section(Words.YOUR_DAY)
    val r = Reminding.prefs
    val on = r.before || r.atStart || r.timeUp || r.parts.any { it }
    NavRow("clock", Words.BUDGETS, budgetSummary(s), "settings:budgets", plain = true) { page = Page.BUDGETS }
    NavRow("bell", Words.REMINDERS, if (on) Words.ON else Words.OFF, "settings:reminders", plain = true) { page = Page.REMINDERS }
    Section(Words.LOOK)
    NavRow(
        if (ThemeChoice.dark) "moon" else "sun", Labels.THEME, Labels.THEMES[if (ThemeChoice.dark) 1 else 0],
        "settings:theme", plain = true,
    ) { page = Page.THEME }
    Section(Words.SYNC)
    NavRow("folder", Words.FOLDER, s.folder?.substringAfterLast('/') ?: "", "settings:folder", plain = true) { page = Page.FOLDER }
    NavRow("book", Words.DATA, "", "settings:data", plain = true) { page = Page.DATA }
    Lines(s)
    Devices(s)
}

/** 1.15: this device, a line per other device with its last change, and
 *  the conflict copies, under the core's "Devices" heading. */
@Composable
private fun Devices(s: Screen) {
    val me = s.thisDevice ?: return
    Section(DEVICES_HEADING)
    T(me, Theme.type.small, Theme.colours.text)
    for (line in s.devices + listOfNotNull(s.conflictCopies)) {
        Gap(4.dp)
        T(line, Theme.type.small, Theme.colours.muted)
    }
}

/** waypoint.h WP_DEVICES_HEADING. */
private const val DEVICES_HEADING = "Devices"

/** A bold section heading of the list (Tiimo's "Settings", "Profile"). */
@Composable
private fun Section(text: String) {
    T(text, Theme.type.bodyBold, Theme.colours.text, Modifier.padding(top = 24.dp, bottom = 4.dp))
}

/** "8 h a day" when every day has the same budget, else "Varies". */
private fun budgetSummary(s: Screen): String {
    val all = s.budgets.map { it.content }.distinct()
    val n = all.singleOrNull()?.toIntOrNull() ?: return Words.VARIES
    return "${ReminderPlan.minutes(n)} ${Words.A_DAY}"
}

/** The lines of 3.10, 1.9 and 1.14, in the warning colour. */
@Composable
private fun Lines(s: Screen) {
    for (line in listOfNotNull(s.folderError, s.damagedLines, s.clockWarning)) {
        Gap(8.dp)
        T(line, Theme.type.small, Theme.colours.warn)
    }
}

@Composable
private fun BudgetsPage(s: Screen) {
    val p = Theme.colours
    PageHeader(Words.BUDGETS)
    T(Words.BUDGETS_LINE, Theme.type.small, p.muted, Modifier.padding(bottom = 12.dp))
    Group {
        s.budgets.forEachIndexed { i, b ->
            if (i > 0) Divider()
            Row(
                verticalAlignment = Alignment.CenterVertically,
                modifier = Modifier.fillMaxWidth().padding(horizontal = 14.dp, vertical = 6.dp),
            ) {
                T(Labels.WEEKDAYS[i], Theme.type.body, p.text, Modifier.weight(1f))
                CoreField(
                    Field(FieldKind.BUDGET, index = i), b, "", Modifier.width(96.dp), number = true,
                    tag = "budget:$i",
                )
                T("min", Theme.type.small, p.muted, Modifier.padding(start = 8.dp))
            }
        }
    }
}

@Composable
private fun RemindersPage() {
    val p = Theme.colours
    val context = LocalContext.current
    val r = Reminding.prefs
    fun set(n: ReminderPrefs) = Reminding.set(context, n)
    PageHeader(Words.REMINDERS)
    if (!Reminding.canNotify(context)) {
        Group {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                modifier = Modifier.fillMaxWidth().padding(horizontal = 14.dp, vertical = 10.dp),
            ) {
                T(Words.BLOCKED, Theme.type.body, p.warn, Modifier.weight(1f))
                Button(Words.ALLOW, {
                    val i = Intent(Settings.ACTION_APP_NOTIFICATION_SETTINGS)
                        .putExtra(Settings.EXTRA_APP_PACKAGE, context.packageName)
                    runCatching { context.startActivity(i) }
                }, tag = "reminders:allow")
            }
        }
        Gap(4.dp)
    }
    Heading(Words.TASKS)
    Group {
        SwitchRow(Words.BEFORE, Words.BEFORE_LINE, r.before, "reminders:before") { set(r.copy(before = it)) }
        if (r.before) {
            Divider()
            Column(Modifier.padding(horizontal = 14.dp, vertical = 10.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    T(Words.MINUTES_BEFORE, Theme.type.body, p.text, Modifier.weight(1f))
                    T(ReminderPlan.minutes(r.beforeMinutes), Theme.type.body, p.muted)
                }
                Gap(8.dp)
                ButtonRow {
                    for (m in ReminderPrefs.BEFORE_CHOICES) {
                        Button(
                            ReminderPlan.minutes(m), { set(r.copy(beforeMinutes = m)) },
                            selected = r.beforeMinutes == m, tag = "reminders:before:$m",
                        )
                    }
                }
            }
        }
        Divider()
        SwitchRow(Words.AT_START, null, r.atStart, "reminders:start") { set(r.copy(atStart = it)) }
        Divider()
        SwitchRow(Words.TIME_UP, Words.TIME_UP_LINE, r.timeUp, "reminders:up") { set(r.copy(timeUp = it)) }
    }
    Heading(Words.PARTS)
    T(Words.PARTS_LINE, Theme.type.small, p.muted, Modifier.padding(bottom = 6.dp))
    Group {
        for (i in 0..2) {
            if (i > 0) Divider()
            SwitchRow(ReminderPrefs.PART_NAMES[i], null, r.parts[i], "reminders:part:$i") {
                set(r.copy(parts = r.parts.toMutableList().also { l -> l[i] = it }))
            }
            if (r.parts[i]) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    modifier = Modifier.fillMaxWidth().padding(start = 14.dp, end = 14.dp, bottom = 10.dp),
                ) {
                    T(Words.AT, Theme.type.body, p.muted, Modifier.weight(1f))
                    val m = r.partTimes[i]
                    TimePill(m, "reminders:time:$i") {
                        TimePickerDialog(context, { _, h, min ->
                            val range = ReminderPrefs.PART_RANGES[i]
                            val t = (h * 60 + min).coerceIn(range.first, range.last)
                            set(r.copy(partTimes = r.partTimes.toMutableList().also { l -> l[i] = t }))
                        }, m / 60, m % 60, true).show()
                    }
                }
            }
        }
    }
}

@Composable
private fun ThemePage() {
    PageHeader(Labels.THEME)
    Group {
        Labels.THEMES.forEachIndexed { i, name ->
            if (i > 0) Divider()
            val on = ThemeChoice.dark == (i == 1)
            Row(
                verticalAlignment = Alignment.CenterVertically,
                modifier = Modifier
                    .fillMaxWidth()
                    .heightIn(min = 52.dp)
                    .clickable { ThemeChoice.set(i == 1) }
                    .padding(horizontal = 14.dp)
                    .testTag("theme:$i"),
            ) {
                Icon(if (i == 1) "moon" else "sun", Theme.colours.text)
                T(name, Theme.type.body, Theme.colours.text, Modifier.weight(1f).padding(start = 12.dp))
                if (on) Icon("check", Theme.colours.accent)
            }
        }
    }
}

@Composable
private fun FolderPage(s: Screen, onChangeFolder: () -> Unit) {
    val p = Theme.colours
    PageHeader(Words.FOLDER)
    T(Words.FOLDER_LINE, Theme.type.small, p.muted, Modifier.padding(bottom = 12.dp))
    Group {
        Column(Modifier.padding(14.dp)) {
            T(s.folder ?: "", Theme.type.body, p.text, Modifier.testTag("folder"))
            Gap(10.dp)
            Button(Labels.CHANGE, {
                CoreBridge.post(Act.CHANGE_FOLDER_TAPPED)
                onChangeFolder()
            }, enabled = s.canEdit, tag = "change-folder")
        }
    }
    Lines(s)
}

/** A page's top: a round back button, the title in the middle. */
@Composable
private fun PageHeader(title: String) {
    Box(Modifier.fillMaxWidth().padding(bottom = 16.dp)) {
        IconButton("left", { page = Page.MAIN }, Modifier.align(Alignment.CenterStart), tag = "settings:back", boxed = true)
        T(title, Theme.type.bodyBold, Theme.colours.text, Modifier.align(Alignment.Center), align = TextAlign.Center)
    }
}

/** A small heading above a group. */
@Composable
private fun Heading(text: String) {
    T(text, Theme.type.small, Theme.colours.muted, Modifier.padding(start = 4.dp, top = 18.dp, bottom = 6.dp))
}

/** A rounded group of rows, as the Day view's parts. */
@Composable
private fun Group(content: @Composable () -> Unit) {
    val p = Theme.colours
    Column(
        Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(Size.partRadius))
            .background(p.card),
    ) { content() }
}

@Composable
private fun Divider() {
    Box(Modifier.fillMaxWidth().padding(start = 14.dp).height(1.dp).background(Theme.colours.edge))
}

/** A row that opens a page: icon, label, its value, a chevron. */
@Composable
private fun NavRow(icon: String, label: String, value: String, tag: String, plain: Boolean = false, onClick: () -> Unit) {
    val p = Theme.colours
    Row(
        verticalAlignment = Alignment.CenterVertically,
        modifier = Modifier
            .fillMaxWidth()
            .heightIn(min = if (plain) 48.dp else 52.dp)
            .clickable(onClick = onClick)
            .padding(horizontal = if (plain) 0.dp else 14.dp)
            .testTag(tag),
    ) {
        Icon(icon, p.text)
        T(label, Theme.type.body, p.text, Modifier.weight(1f).padding(start = 12.dp))
        T(value, Theme.type.body, p.muted, Modifier.padding(start = 8.dp), maxLines = 1)
        Icon("right", p.muted, Modifier.padding(start = 6.dp))
    }
}

/** A row with a switch; [line] under the label when not null. */
@Composable
private fun SwitchRow(label: String, line: String?, on: Boolean, tag: String, onChange: (Boolean) -> Unit) {
    val p = Theme.colours
    Row(
        verticalAlignment = Alignment.CenterVertically,
        modifier = Modifier
            .fillMaxWidth()
            .heightIn(min = 52.dp)
            .clickable { onChange(!on) }
            .padding(horizontal = 14.dp, vertical = 8.dp)
            .testTag(tag),
    ) {
        Column(Modifier.weight(1f)) {
            T(label, Theme.type.body, p.text)
            if (line != null) T(line, Theme.type.small, p.muted)
        }
        Switch(on)
    }
}

/** A switch: a pill in the accent when on, in `line` when off, with a round knob. */
@Composable
private fun Switch(on: Boolean) {
    val p = Theme.colours
    Box(
        contentAlignment = if (on) Alignment.CenterEnd else Alignment.CenterStart,
        modifier = Modifier
            .padding(start = 12.dp)
            .size(width = 46.dp, height = 28.dp)
            .clip(RoundedCornerShape(14.dp))
            .background(if (on) p.accent else p.line)
            .padding(3.dp),
    ) {
        Box(Modifier.size(22.dp).clip(CircleShape).background(if (on) p.onAccent else p.card))
    }
}

/** A time of day as a grey pill ("08:00"); a tap changes it. */
@Composable
private fun TimePill(minute: Int, tag: String, onClick: () -> Unit) {
    val p = Theme.colours
    Box(
        Modifier
            .clip(RoundedCornerShape(Size.pillRadius))
            .background(p.well)
            .clickable(onClick = onClick)
            .padding(horizontal = 14.dp, vertical = 6.dp)
            .testTag(tag),
    ) {
        T("%02d:%02d".format(minute / 60, minute % 60), Theme.type.body, p.text)
    }
}
