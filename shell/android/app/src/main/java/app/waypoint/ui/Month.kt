package app.waypoint.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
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
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import app.waypoint.Act
import app.waypoint.Action
import app.waypoint.CoreBridge
import app.waypoint.MonthDay
import app.waypoint.Screen

/** The most chips a place of the phone's month shows; the rest is "+N" (10.9 leaves it to the shell). */
private const val CHIPS_SHOWN = 3

private val MONTH_WEEK = listOf("M", "T", "W", "T", "F", "S", "S")

/**
 * The Month view (10.9), as Tiimo's month overview: the month's name with
 * previous and next, Today; a Monday-first grid of whole weeks, each day
 * with its number (today in the accent) and the icons of its tasks.  A tap
 * on a day shows it in the Day view; a sideways swipe goes a month on or
 * back.  The phone does not show the To-do list beside the month.
 */
@Composable
fun MonthView(s: Screen) {
    val p = Theme.colours
    Row(verticalAlignment = Alignment.CenterVertically) {
        T(s.monthTitle ?: "", Theme.type.title, p.text, Modifier.weight(1f).testTag("month:title"), maxLines = 1)
        IconButton("left", { CoreBridge.post(Act.PREVIOUS_MONTH) }, tag = "month:previous")
        IconButton("right", { CoreBridge.post(Act.NEXT_MONTH) }, tag = "month:next")
        Spacer(Modifier.width(8.dp))
        IconButton("plus", { CoreBridge.post(Action(Act.OPEN_ADD, flag = true, day = "")) },
            enabled = s.canEdit, tag = "add", boxed = true)
    }
    Gap(6.dp)
    Row(verticalAlignment = Alignment.CenterVertically) {
        Button(Labels.TODAY, { CoreBridge.post(Act.THIS_MONTH) }, tag = "month:today")
        Spacer(Modifier.width(8.dp))
        Button(Labels.DAY_VIEW, { CoreBridge.post(Action(Act.SHOW_VIEW, n = app.waypoint.View.DAY)) }, tag = "month:day")
    }
    Gap(16.dp)
    Row(Modifier.fillMaxWidth()) {
        for (w in MONTH_WEEK) {
            T(w, Theme.type.caps, p.muted, Modifier.weight(1f), align = TextAlign.Center)
        }
    }
    Gap(6.dp)
    var swiped = 0f
    Column(
        verticalArrangement = Arrangement.spacedBy(4.dp),
        modifier = Modifier
            .fillMaxWidth()
            .testTag("month")
            .pointerInput(s.month) {
                detectHorizontalDragGestures(
                    onDragStart = { swiped = 0f },
                    onDragEnd = {
                        if (swiped < -80f) CoreBridge.post(Act.NEXT_MONTH)
                        else if (swiped > 80f) CoreBridge.post(Act.PREVIOUS_MONTH)
                    },
                ) { change, dx ->
                    change.consume()
                    swiped += dx
                }
            },
    ) {
        for (week in s.monthDays.chunked(7)) {
            Row(horizontalArrangement = Arrangement.spacedBy(4.dp), modifier = Modifier.fillMaxWidth()) {
                for (d in week) Place(d, Modifier.weight(1f))
                // A last row is always whole (28 to 42 places); keep the columns if it is not.
                repeat(7 - week.size) { Spacer(Modifier.weight(1f)) }
            }
        }
    }
    Gap(24.dp)
}

/** A place of the grid: a day of the month, a day of the next or previous one (muted), or an empty place. */
@Composable
private fun Place(d: MonthDay, modifier: Modifier) {
    val p = Theme.colours
    val day = d.day
    Column(
        horizontalAlignment = Alignment.CenterHorizontally,
        modifier = modifier
            .heightIn(min = 72.dp)
            .clip(RoundedCornerShape(12.dp))
            .background(if (d.inMonth) p.card else Color.Transparent)
            .border(1.dp, if (d.inMonth) p.edge else Color.Transparent, RoundedCornerShape(12.dp))
            .let { if (day != null) it.clickable { CoreBridge.post(Action(Act.SHOW_DAY, day = day)) } else it }
            .testTag("place:${day ?: ""}")
            .alpha(if (d.inMonth) 1f else 0.45f)
            .padding(vertical = 5.dp),
    ) {
        Box(
            contentAlignment = Alignment.Center,
            modifier = Modifier
                .size(24.dp)
                .clip(CircleShape)
                .background(if (d.today) p.accent else Color.Transparent),
        ) {
            T(d.number, Theme.type.bodyBold, if (d.today) p.onAccent else p.text)
        }
        Spacer(Modifier.heightIn(min = 3.dp))
        val shown = d.chips.take(CHIPS_SHOWN)
        for (c in shown) {
            val f = iconFamily(c.icon)
            Box(
                contentAlignment = Alignment.Center,
                modifier = Modifier
                    .padding(top = 2.dp)
                    .size(16.dp)
                    .clip(CircleShape)
                    .background(p.tintBg[f])
                    .alpha(if (c.ticked) 0.45f else 1f)
                    .testTag("chip:${c.task}"),
            ) { Icon(c.icon, p.tintFg[f], size = 11.dp) }
        }
        if (d.chips.size > CHIPS_SHOWN) {
            T("+${d.chips.size - CHIPS_SHOWN}", Theme.type.tiny, p.muted, Modifier.padding(top = 1.dp))
        }
    }
}
