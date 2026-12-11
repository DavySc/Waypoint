package app.waypoint.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.gestures.detectDragGesturesAfterLongPress
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.composed
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.LayoutCoordinates
import androidx.compose.ui.layout.boundsInRoot
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import app.waypoint.Act
import app.waypoint.Action
import app.waypoint.Card
import app.waypoint.CoreBridge
import kotlin.math.roundToInt

/*
 * Moving a task by hand (3.6, a drag): a long press lifts a card, which
 * follows the finger; letting go puts it where the marker shows.  As the
 * Windows shell's drag.c, the shell only finds where the finger is; the
 * move is the core's wp_drop_on_day / wp_drop_on_todo (with the card it
 * goes before, or the end), so the Undo of 7.5 is the core's too.
 *
 * Where a card can go:
 *   - a part of the day shown, before a card of it or at its end;
 *   - a day of the week strip: that day, in the part the card is in
 *     (Anytime when it comes from the To-do list), at the end;
 *   - the To-do tab: the end of the To-do list;  the Today tab: today's
 *     Anytime (as the To-do card's "Today");
 *   - in the To-do list, before a card of its own priority group or at its
 *     end (a drop elsewhere in the list would keep its priority anyway).
 */

/** Where a dragged card is from: a part of a day, or the To-do list (part -1). */
data class DragFrom(val day: String, val part: Int, val prio: Int)

/** A place a card can be dropped on, with the place's cards in their order. */
sealed class Zone {
    data class Part(val day: String, val part: Int) : Zone()
    data class Group(val prio: Int) : Zone()
    data class WeekDay(val day: String) : Zone()
    object TodoTab : Zone()
    object TodayTab : Zone()
}

/** What a drop would do now: where, and before which card (null: the end). */
data class Target(val zone: Zone, val before: String?, val markerY: Float?, val markerX: Float, val markerW: Float)

class DragState {
    var card by mutableStateOf<Card?>(null)
        private set
    var from by mutableStateOf(DragFrom("", -1, 0))
        private set
    /** The finger, in the root's coordinates. */
    var finger by mutableStateOf(Offset.Zero)
        private set
    /** Where the finger is in the lifted card, so the card does not jump. */
    var grab by mutableStateOf(Offset.Zero)
        private set
    var width by mutableStateOf(0f)
        private set
    /** False until the finger moves: a long press let go where it was is no move. */
    private var moved = false

    /** The places on screen now, by zone; and each zone's cards (id to bounds), in order. */
    val zones = mutableStateMapOf<Zone, Rect>()
    val cards = mutableStateMapOf<Zone, List<Pair<String, Rect>>>()
    private val cardRects = HashMap<Zone, LinkedHashMap<String, Rect>>()

    /** The view's visible box, for scrolling while the finger is at its edge. */
    var viewport by mutableStateOf(Rect.Zero)

    val active: Boolean get() = card != null

    fun start(c: Card, from: DragFrom, finger: Offset, bounds: Rect) {
        card = c
        this.from = from
        this.finger = finger
        grab = finger - bounds.topLeft
        width = bounds.width
        moved = false
    }

    fun move(by: Offset) {
        finger += by
        if (by != Offset.Zero) moved = true
    }

    fun cancel() {
        card = null
    }

    fun putZone(z: Zone, r: Rect?) {
        if (r == null) zones.remove(z) else zones[z] = r
    }

    fun putCard(z: Zone, id: String, r: Rect?, order: List<String>) {
        val m = cardRects.getOrPut(z) { LinkedHashMap() }
        if (r == null) m.remove(id) else m[id] = r
        cards[z] = order.mapNotNull { k -> m[k]?.let { k to it } }
    }

    /** What a drop at the finger would do, or null when it would do nothing. */
    fun target(): Target? {
        val c = card ?: return null
        val p = finger
        // The tabs and the week strip first: they lie over nothing else.
        for ((z, r) in zones) {
            if (!r.contains(p)) continue
            when (z) {
                is Zone.WeekDay -> return if (from.part >= 0 && z.day == from.day) null
                else Target(z, null, null, 0f, 0f)
                Zone.TodoTab -> return if (from.part < 0) null else Target(z, null, null, 0f, 0f)
                Zone.TodayTab -> return Target(z, null, null, 0f, 0f)
                else -> {}
            }
        }
        for ((z, r) in zones) {
            if (!r.contains(p)) continue
            if (z is Zone.Group && z.prio != from.prio) return null
            if (z !is Zone.Part && z !is Zone.Group) continue
            // Cards scrolled out of sight have no bounds (Rect.Zero).
            val list = cards[z].orEmpty().filter { it.first != c.task && it.second.height > 0f }
            val at = list.indexOfFirst { p.y < it.second.center.y }
            val before = if (at >= 0) list[at].first else null
            val y = when {
                at > 0 -> (list[at - 1].second.bottom + list[at].second.top) / 2
                at == 0 -> list[0].second.top
                list.isNotEmpty() -> list.last().second.bottom
                else -> r.bottom - 8f
            }
            return Target(z, before, y, r.left + 12f, r.width - 24f)
        }
        return null
    }

    /** Lets go: posts the drop, if the finger is on a place. */
    fun drop() {
        val c = card ?: return
        val t = if (moved) target() else null
        card = null
        if (t == null) return
        val id = c.task
        when (val z = t.zone) {
            is Zone.Part -> CoreBridge.post(
                Action(Act.DROP_ON_DAY, id = id, day = z.day, n = z.part, id2 = t.before, flag = t.before != null),
            )
            is Zone.Group -> CoreBridge.post(Action(Act.DROP_ON_TODO, id = id, id2 = t.before, flag = t.before != null))
            is Zone.WeekDay -> CoreBridge.post(
                Action(Act.DROP_ON_DAY, id = id, day = z.day, n = from.part.coerceAtLeast(0)),
            )
            Zone.TodoTab -> CoreBridge.post(Action(Act.DROP_ON_TODO, id = id))
            Zone.TodayTab -> CoreBridge.post(Action(Act.PUT_ON_TODAY, id = id))
        }
    }
}

val LocalDrag = staticCompositionLocalOf { DragState() }

/** Makes a card a drag source: a long press lifts it. */
fun Modifier.dragCard(drag: DragState, card: Card, from: DragFrom, enabled: Boolean, onLift: () -> Unit): Modifier =
    composed {
        val coords = remember { arrayOfNulls<LayoutCoordinates>(1) }
        val now by rememberUpdatedState(card)
        val lift by rememberUpdatedState(onLift)
        onGloballyPositioned { coords[0] = it }
            .pointerInput(card.task, from, enabled) {
                if (!enabled) return@pointerInput
                // When the card goes (or the input restarts) mid-drag, neither end
                // callback runs: the lift must not stay on.
                try {
                    detectDragGesturesAfterLongPress(
                        onDragStart = { at ->
                            val c = coords[0]
                            if (c != null && c.isAttached) {
                                lift()
                                drag.start(now, from, c.localToRoot(at), c.boundsInRoot())
                            }
                        },
                        onDrag = { change, by ->
                            change.consume()
                            drag.move(by)
                        },
                        onDragEnd = { drag.drop() },
                        onDragCancel = { drag.cancel() },
                    )
                } finally {
                    if (drag.card?.task == now.task) drag.cancel()
                }
            }
    }

/** Puts a card's bounds in its zone, so drops know where it is; taken out when it goes. */
fun Modifier.dropCard(drag: DragState, zone: Zone, id: String, order: List<String>): Modifier = composed {
    val o by rememberUpdatedState(order)
    DisposableEffect(drag, zone, id) { onDispose { drag.putCard(zone, id, null, o) } }
    onGloballyPositioned { drag.putCard(zone, id, it.boundsInRoot(), o) }
}

/** Puts a place's bounds in the drag state; taken out when it goes. */
fun Modifier.dropZone(drag: DragState, zone: Zone): Modifier = composed {
    DisposableEffect(drag, zone) { onDispose { drag.putZone(zone, null) } }
    onGloballyPositioned { drag.putZone(zone, it.boundsInRoot()) }
}

/** True while a dragged card is over `zone` (to light it up). */
fun DragState.over(zone: Zone): Boolean = target()?.zone == zone

/** The lifted card and the marker of where it would go, over everything. */
@Composable
fun DragOverlay(drag: DragState) {
    val card = drag.card ?: return
    val p = Theme.colours
    val density = LocalDensity.current
    val t = drag.target()
    if (t?.markerY != null) {
        Box(
            Modifier
                .offset { IntOffset(t.markerX.roundToInt(), (t.markerY - 1.5f * density.density).roundToInt()) }
                .width(with(density) { t.markerW.toDp() })
                .height(3.dp)
                .clip(RoundedCornerShape(2.dp))
                .background(p.accent)
                .testTag("drag:marker"),
        )
    }
    val topLeft = drag.finger - drag.grab
    Row(
        verticalAlignment = Alignment.CenterVertically,
        modifier = Modifier
            .offset { IntOffset(topLeft.x.roundToInt(), topLeft.y.roundToInt()) }
            .width(with(density) { drag.width.toDp() })
            .shadow(10.dp, RoundedCornerShape(Size.cardRadius))
            .clip(RoundedCornerShape(Size.cardRadius))
            .background(p.card)
            .border(1.dp, p.accent, RoundedCornerShape(Size.cardRadius))
            .alpha(0.96f)
            .testTag("drag:card")
            .padding(horizontal = 12.dp, vertical = 10.dp),
    ) {
        IconDot(if (card.ticked) "check" else card.icon, card.icon)
        Spacer(Modifier.width(12.dp))
        T(card.title, Theme.type.bodyBold, p.text, maxLines = 1)
    }
}

/** A buzz when a card is lifted. */
@Composable
fun liftFeedback(): () -> Unit {
    val h = LocalHapticFeedback.current
    return { h.performHapticFeedback(HapticFeedbackType.LongPress) }
}
