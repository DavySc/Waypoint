package app.waypoint

import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * Decodes the bytes of shell/android/src/screen_codec.c.  The order of
 * reads here is the order of writes there; both change together, and
 * tests/golden/screen.bin pins them (test_codec.c, ScreenCodecTest).
 */
object ScreenCodec {
    const val VERSION = 10

    class FormatException(message: String) : Exception(message)

    fun decode(bytes: ByteArray): Snapshot = Reader(bytes).snapshot()

    private class Reader(bytes: ByteArray) {
        private val b = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)

        private fun need(n: Int) {
            if (n < 0 || b.remaining() < n) throw FormatException("screen bytes end early")
        }

        fun u8(): Int { need(1); return b.get().toInt() and 0xff }
        fun i32(): Int { need(4); return b.getInt() }
        fun i64(): Long { need(8); return b.getLong() }
        fun bool(): Boolean = u8() != 0

        fun strOrNull(): String? {
            val n = i32()
            if (n == -1) return null
            need(n)
            val s = String(b.array(), b.position(), n, Charsets.UTF_8)
            b.position(b.position() + n)
            return s
        }

        fun str(): String = strOrNull() ?: ""

        fun count(): Int {
            val n = i32()
            if (n < 0 || n > b.remaining()) throw FormatException("bad count $n")
            return n
        }

        fun <T> list(item: () -> T): List<T> = List(count()) { item() }

        fun text() = WpText(str(), i32(), bool())
        fun input() = Input(str(), bool())
        fun undo() = UndoOffer(strOrNull(), str(), i32(), Stamp(i64(), i64(), str()))

        fun card() = Card(
            task = str(),
            icon = str(),
            title = str(),
            ticked = bool(),
            priority = strOrNull(),
            texts = list { text() },
            timer = i32(),
            timerDisplay = strOrNull(),
            lengthUndo = undo(),
            fold = i32(),
            steps = list { CardStep(str(), str(), bool(), str()) },
            typedUndo = undo(),
        )

        /** A card of the glance (10.8): the card, all its steps, then its part, start and length when [place]. */
        fun glanceTask(place: Boolean): GlanceTask {
            val c = card()
            val steps = list {
                val id = str()
                val title = str()
                val ticked = bool()
                GlanceStep(id, title, str(), ticked)
            }
            return GlanceTask(
                c.task, c.icon, c.title, c.ticked, c.texts, c.timer,
                if (place) i32() else -1, if (place) i32() else -1, if (place) i32() else 0, steps,
            )
        }

        fun snapshot(): Snapshot {
            val version = u8()
            if (version != VERSION) throw FormatException("screen format $version, not $VERSION")
            val seq = i64()
            val status = i32()
            val exit = strOrNull()
            val screen = if (status == Status.OK) screen() else null
            return Snapshot(seq, status, exit, screen)
        }

        fun screen(): Screen {
            val view = i32()
            val banner = strOrNull()
            val canEdit = bool()
            val days = list {
                ShownDay(
                    day = str(),
                    weekday = strOrNull(),
                    date = strOrNull(),
                    dayLine = text(),
                    parts = List(PART_COUNT) { Part(str(), list { card() }, input()) },
                    moveUndo = undo(),
                ).let { d ->
                    val has = bool()
                    val next = strOrNull()
                    d.copy(next = next.takeIf { has }, nextText = strOrNull())
                }
            }
            if (days.size > DAYS_MAX) throw FormatException("${days.size} days")
            val groups = list { Group(str(), list { card() }, i32(), input()) }
            val moveUndo = undo()
            val suggestions = list { Suggestion(str(), str(), str(), bool()) }
            val budgets = List(7) { input() }
            val folder = strOrNull()
            val damaged = strOrNull()
            val clockWarning = strOrNull()
            val folderError = strOrNull()
            val deleteUndo = undo()
            val task = if (bool()) {
                TaskView(
                    card = card(),
                    title = input(),
                    length = input(),
                    createStep = input(),
                    hasStartControl = bool(),
                    start = i32(),
                    typedLabel = strOrNull(),
                    typedMinutes = input(),
                    typedDone = i64(),
                    steps = list { Step(str(), input(), bool(), str()) },
                )
            } else null
            val panelOpen = bool()
            val panelDay = str()
            val offers = list { Offer(str(), str(), str(), list { text() }, bool()) }
            val noteUse = strOrNull()
            val noteKeep = strOrNull()
            val noteTask = str()
            val noteMinutes = i32()
            val noteLines = list { text() }
            val question = strOrNull()
            val minutesSpent = input()
            val nextChange = i64()
            val month = strOrNull()
            val monthTitle = strOrNull()
            val monthDays = list {
                MonthDay(
                    day = strOrNull(),
                    number = str(),
                    inMonth = bool(),
                    today = bool(),
                    chips = list { Chip(str(), str(), str(), bool(), i32()) },
                )
            }
            val add = if (bool()) {
                AddSheet(
                    title = input(),
                    icon = str(),
                    prio = i32(),
                    onDay = bool(),
                    day = strOrNull(),
                    date = strOrNull(),
                    part = i32(),
                    start = i32(),
                    length = input(),
                    steps = list { AddStep(i32(), str()) },
                    createStep = input(),
                    canSave = bool(),
                )
            } else null
            val glanceDays = list {
                GlanceDay(str(), str(), str(), text(), list { glanceTask(place = true) })
            }
            val running = if (bool()) glanceTask(place = false) else null
            val runStart = i64()
            val hasNext = bool()
            val next = strOrNull()
            // The running card has no place: its length is the one of its card in the glance, if there.
            val runLen = glanceDays.flatMap { it.tasks }.firstOrNull { it.task == running?.task }
            val glance = Glance(glanceDays, running?.let { r -> runLen ?: r }, runStart, next.takeIf { hasNext })
            // 1.15 (v10): this device, the other devices, the conflict copies.
            val thisDevice = strOrNull()
            val devices = list { str() }
            val conflictCopies = strOrNull()
            if (b.remaining() != 0) throw FormatException("${b.remaining()} bytes left over")
            return Screen(
                view, banner, canEdit, days, groups, moveUndo, suggestions, budgets, folder, damaged,
                clockWarning, folderError, deleteUndo, task, panelOpen, panelDay, offers, noteUse, noteKeep, noteTask, noteMinutes, noteLines, question,
                minutesSpent, nextChange, month, monthTitle, monthDays, add, glance,
                thisDevice, devices, conflictCopies,
            )
        }
    }
}
