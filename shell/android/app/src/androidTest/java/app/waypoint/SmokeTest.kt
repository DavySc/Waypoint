package app.waypoint

import android.graphics.Bitmap
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.asAndroidBitmap
import androidx.compose.ui.test.swipeLeft
import androidx.compose.ui.test.swipeRight
import androidx.compose.ui.test.ComposeTimeoutException
import androidx.compose.ui.test.ExperimentalTestApi
import androidx.compose.ui.semantics.SemanticsActions
import androidx.compose.ui.semantics.SemanticsProperties
import androidx.compose.ui.test.SemanticsMatcher
import androidx.compose.ui.test.hasAnyDescendant
import androidx.compose.ui.test.hasTestTag
import androidx.compose.ui.test.performSemanticsAction
import androidx.compose.ui.test.captureToImage
import androidx.compose.ui.test.click
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.onAllNodesWithTag
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.performTouchInput
import androidx.compose.ui.test.onRoot
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performImeAction
import androidx.compose.ui.test.performScrollTo
import androidx.compose.ui.test.performTextInput
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import java.io.File
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith

/**
 * The smoke test of the app on the emulator (docs/PLAN.md M9: Compose UI
 * tests and screenshots), as the Windows shell's --smoke: it taps through
 * every view, the task view and the panel, types a task, and writes a PNG
 * of each step to the app's files/smoke (CI pulls them with run-as).
 */
@RunWith(AndroidJUnit4::class)
class SmokeTest {
    @get:Rule
    val rule = createAndroidComposeRule<MainActivity>()

    private val dir: File by lazy {
        val ctx = InstrumentationRegistry.getInstrumentation().targetContext
        File(ctx.filesDir, "smoke").apply { mkdirs() }
    }

    private val screen: Screen? get() = CoreBridge.snapshot?.screen

    private fun until(what: String, cond: (Screen) -> Boolean) {
        try {
            rule.waitUntil(10_000) { screen?.let(cond) == true && !CoreBridge.waiting }
        } catch (e: ComposeTimeoutException) {
            // What was waited for, and what the screen looked like then.
            shotScreen("99-failed")
            throw AssertionError("not seen in 10 s: $what", e)
        }
        rule.waitForIdle()
        assertTrue(what, screen?.let(cond) == true)
    }

    private fun shot(name: String) {
        rule.waitForIdle()
        val bmp = rule.onRoot().captureToImage().asAndroidBitmap()
        File(dir, "$name.png").outputStream().use { bmp.compress(Bitmap.CompressFormat.PNG, 100, it) }
    }

    /** The whole screen, with any popup over the app (a menu is a window of its own). */
    private fun shotScreen(name: String) {
        rule.waitForIdle()
        val bmp = InstrumentationRegistry.getInstrumentation().uiAutomation.takeScreenshot() ?: return
        File(dir, "$name.png").outputStream().use { bmp.compress(Bitmap.CompressFormat.PNG, 100, it) }
    }

    private fun tap(tag: String) {
        rule.onNodeWithTag(tag).performScrollTo().performClick()
    }

    private fun type(tag: String, text: String) {
        rule.onNodeWithTag(tag).performClick().performTextInput(text)
        rule.onNodeWithTag(tag).performImeAction()
    }

    /** Types without Enter. */
    private fun input(tag: String, text: String) {
        rule.onNodeWithTag(tag).performClick().performTextInput(text)
    }

    private fun allCards(s: Screen) = s.parts.flatMap { it.cards }

    @OptIn(ExperimentalTestApi::class)
    @Test
    fun throughEveryView() {
        MainActivity.darkOverride = false
        until("the Day view comes") { it.view == View.DAY }

        // Two tasks through the add sheet (3.12), so the real core's empty day has cards.
        val before = allCards(screen!!).size
        tap("add")
        until("the add sheet opens") { it.add != null }
        input("add:title", "Smoke run")
        until("the draft can be saved") { it.add?.canSave == true }
        tap("add:save")
        until("the first task is on the day") { it.add == null && allCards(it).size == before + 1 }
        // From Morning's own "+": the sheet starts in Morning; a step and a quick length.
        tap("add:1")
        until("the add sheet opens in Morning") { it.add?.part == 1 }
        input("add:title", "Smoke plan")
        type("add:new-step", "Stretch")
        until("the draft step is added") { it.add?.steps?.size == 1 }
        tap("add:quick:30")
        until("the quick length is in the draft") { it.add?.length?.content == "30" }
        shot("13-add-sheet")
        tap("add:save")
        until("the second task is on the day") { it.add == null && allCards(it).size == before + 2 }
        rule.waitForIdle()
        shot("01-day")

        // 10.7: a card with steps folds and unfolds (a new task's card starts either way).
        allCards(screen!!).firstOrNull { it.fold != Fold.NONE }?.let { c ->
            val first = c.fold
            val other = if (first == Fold.FOLDED) Fold.UNFOLDED else Fold.FOLDED
            rule.onNodeWithTag("fold:${c.task}").performScrollTo().performClick()
            until("the card's steps fold or unfold") { scr -> allCards(scr).any { it.task == c.task && it.fold == other } }
            if (other == Fold.UNFOLDED) shot("12-unfolded")
            rule.onNodeWithTag("fold:${c.task}").performScrollTo().performClick()
            until("the card's steps go back") { scr -> allCards(scr).any { it.task == c.task && it.fold == first } }
            if (first == Fold.UNFOLDED) shot("12-unfolded")
        }

        // Swiped sideways, the Day view goes to the next day, and back.
        val today = screen!!.day
        rule.onNodeWithTag("weekday").performScrollTo()
        rule.onNodeWithTag("view").performTouchInput { swipeLeft() }
        until("a left swipe shows the next day") { it.day != today && it.day > today }
        rule.onNodeWithTag("view").performTouchInput { swipeRight() }
        until("a right swipe comes back") { it.day == today }

        // The first task with steps (a "k/n" text), else the first card.
        val cards = allCards(screen!!)
        val card = cards.firstOrNull { c -> c.texts.any { '/' in it.text } } ?: cards.first()
        // On the title row: the middle of a card with steps is its fold bar.
        rule.onNodeWithTag("card:${card.task}").performScrollTo().performTouchInput { click(Offset(width / 2f, 20f)) }
        until("the task view opens") { it.task?.card?.task == card.task }
        type("field:step", "Warm up")
        until("the step is added") { s -> s.task?.steps?.any { it.title.content == "Warm up" } == true }
        shot("02-task")
        // A menu of the settings card: the priority.
        tap("row:prio")
        rule.onNodeWithTag("menu:prio").assertExists()
        shotScreen("09-task-menu")
        rule.onNodeWithTag("prio:3").assertIsDisplayed().performClick()
        rule.waitForIdle()
        until("the priority is set (now ${screen?.task?.card?.priority}, menu ${
            rule.onAllNodesWithTag("menu:prio").fetchSemanticsNodes().size})") { it.task?.card?.priority == "High" }
        tap("taskview:close")
        until("the task view closes") { it.task == null }

        // A long press lifts "Smoke plan" (Morning); let go over the top of
        // Anytime, it goes before "Smoke run" (3.6, wp_drop_on_day).
        val plan = allCards(screen!!).first { it.title == "Smoke plan" }
        val run = allCards(screen!!).first { it.title == "Smoke run" }
        // The card first, then Anytime's heading: the drop spot must be on screen
        // (a card taller with its steps may not fit below it otherwise).
        rule.onNodeWithTag("card:${plan.task}").performScrollTo()
        rule.onNodeWithTag("part:0").performScrollTo()
        // Away from the view's bottom edge, where a held card scrolls the view
        // (App.kt, 72 px): the drop spot would move from under the finger.
        val low = rule.onNodeWithTag("card:${plan.task}").fetchSemanticsNode().boundsInRoot.top + 20f
        if (low > 380f) {
            rule.onNode(SemanticsMatcher.keyIsDefined(SemanticsProperties.VerticalScrollAxisRange)
                and hasAnyDescendant(hasTestTag("part:0")))
                .performSemanticsAction(SemanticsActions.ScrollBy) { it(0f, low - 380f) }
            rule.waitForIdle()
        }
        val from = rule.onNodeWithTag("card:${plan.task}").fetchSemanticsNode().boundsInRoot
        val to = rule.onNodeWithTag("card:${run.task}").fetchSemanticsNode().boundsInRoot
        assertTrue("both cards are in sight", to.height > 0f && from.height > 0f)
        rule.onNodeWithTag("card:${plan.task}").performTouchInput {
            // On the title row: the middle of a card with steps is its fold bar.
            down(Offset(centerX, 20f))
            advanceEventTime(viewConfiguration.longPressTimeoutMillis + 200)
            moveBy(Offset(0f, (to.top + 4f) - (from.top + 20f)), delayMillis = 100)
            moveBy(Offset(0f, -2f), delayMillis = 100)
        }
        rule.waitForIdle()
        rule.onNodeWithTag("drag:card").assertExists()
        shot("08-drag")
        val ghost = rule.onNodeWithTag("drag:card").fetchSemanticsNode().boundsInRoot
        rule.onNodeWithTag("card:${plan.task}").performTouchInput { up() }
        until("the dropped task is just before Smoke run in Anytime (from $from, to $to, ghost $ghost)") { scr ->
            val ids = scr.parts[0].cards.map { it.task }
            val i = ids.indexOf(plan.task)
            i >= 0 && ids.getOrNull(i + 1) == run.task
        }

        // The panel (5.3) where the core offers it (the stub does; the core once M4 shows it).
        if (screen!!.dayLine.tappable) {
            tap("dayline")
            until("the panel opens") { it.panelOpen && it.panelDay == it.day }
            shot("03-panel")
            tap("panel:close")
            until("the panel closes") { !it.panelOpen }
        }

        // 10.9: the month around the day; a tap on today shows it in the Day view.
        val shown = screen!!.day
        rule.onNodeWithTag("weekday").performScrollTo()
        tap("month")
        until("the Month view comes") { it.view == View.MONTH && it.monthDays.isNotEmpty() }
        shot("14-month")
        tap("place:$shown")
        until("a tap on a day shows it") { it.view == View.DAY && it.day == shown }

        rule.onNodeWithTag("tab:0").performClick()
        until("the To-do view comes") { it.view == View.TODO }
        type("create:todo:0", "Smoke test caf\u00e9")
        until("the typed task is on the list") { scr ->
            scr.groups.any { g -> g.cards.any { it.title == "Smoke test caf\u00e9" } }
        }
        shot("04-todo")

        // Swiped left, a To-do card is deleted (3.5); the toast's Undo brings it back.
        val cafe = screen!!.groups.flatMap { it.cards }.first { it.title == "Smoke test caf\u00e9" }
        rule.onNodeWithTag("card:${cafe.task}").performScrollTo().performTouchInput {
            // A finger dragged left in steps, as a person swipes (past a third of the card).
            down(Offset(width * 0.45f, centerY))
            repeat(12) { moveBy(Offset(-width * 0.06f, 0f)) }
            up()
        }
        rule.waitForIdle()
        until("the swiped task is deleted (still listed: ${
            screen?.groups?.any { g -> g.cards.any { it.task == cafe.task } }}, undo: ${screen?.deleteUndo?.text})") { scr ->
            scr.groups.none { g -> g.cards.any { it.task == cafe.task } } && scr.deleteUndo.text != null
        }
        shot("10-deleted-toast")
        rule.onNodeWithTag("undo:delete").performClick()
        until("Undo brings it back") { scr -> scr.groups.any { g -> g.cards.any { it.task == cafe.task } } }

        // Hand order in a To-do group (3.6, wp_drop_on_todo): a second task,
        // lifted and dragged over the café card with a sideways drift as a
        // thumb makes, goes before it (the swipe must not take the drag).
        type("create:todo:0", "Smoke second")
        until("the second task is on the list") { scr ->
            scr.groups.any { g -> g.cards.any { it.title == "Smoke second" } }
        }
        val second = screen!!.groups.flatMap { it.cards }.first { it.title == "Smoke second" }
        // The keyboard down first: with it up the list ends above it, and a
        // finger held over it would scroll the list by itself (App.kt).
        rule.runOnUiThread {
            val a = rule.activity
            a.currentFocus?.clearFocus()
            a.getSystemService(android.view.inputmethod.InputMethodManager::class.java)
                ?.hideSoftInputFromWindow(a.window.decorView.windowToken, 0)
        }
        rule.waitForIdle()
        rule.onNodeWithTag("card:${cafe.task}").performScrollTo()
        rule.onNodeWithTag("card:${second.task}").performScrollTo()
        val lift = rule.onNodeWithTag("card:${second.task}").fetchSemanticsNode().boundsInRoot
        val over = rule.onNodeWithTag("card:${cafe.task}").fetchSemanticsNode().boundsInRoot
        assertTrue("both To-do cards are in sight", lift.height > 0f && over.height > 0f)
        rule.onNodeWithTag("card:${second.task}").performTouchInput {
            down(center)
            advanceEventTime(viewConfiguration.longPressTimeoutMillis + 200)
            moveBy(Offset(-40f, ((over.top + 4f) - lift.center.y) / 2), delayMillis = 100)
            moveBy(Offset(-30f, ((over.top + 4f) - lift.center.y) / 2), delayMillis = 100)
            moveBy(Offset(0f, -2f), delayMillis = 100)
        }
        rule.waitForIdle()
        rule.onNodeWithTag("drag:card").assertExists()
        rule.onNodeWithTag("card:${second.task}").performTouchInput { up() }
        until("the second task is just before the caf\u00e9 task") { scr ->
            val ids = scr.groups.flatMap { g -> g.cards.map { it.task } }
            val i = ids.indexOf(second.task)
            i >= 0 && ids.getOrNull(i + 1) == cafe.task
        }

        // 4.5: a suggested task's "+" adds it to To-do (the stub always has some;
        // the real core only once there is history).
        screen?.suggestions?.firstOrNull()?.let { first ->
            if (first.added) return@let
            rule.onNodeWithTag("suggestion:0").performScrollTo().performClick()
            until("the suggestion is added") { scr ->
                scr.suggestions.any { it.title == first.title && it.added }
            }
            shot("11-suggested")
        }

        rule.onNodeWithTag("tab:1").performClick()
        until("the Day view comes back") { it.view == View.DAY }
        tap("settings")
        until("Settings comes") { it.view == View.SETTINGS }
        shot("05-settings")

        // One tap on a card starts its timer (10.3); Focus shows the running
        // task (Tiimo's ring); its Stop ends the run.  The stub has no timer.
        rule.onNodeWithTag("tab:1").performClick()
        until("the Day view for the timer") { it.view == View.DAY && it.task == null }
        val timed = allCards(screen!!).firstOrNull { it.timer == Timer.START }
        if (timed != null) {
            tap("start:${timed.task}")
            until("the timer runs") { s -> allCards(s).any { it.task == timed.task && it.timer == Timer.STOP } }
            rule.onNodeWithTag("done:${timed.task}").assertExists()
            rule.onNodeWithTag("tab:2").performClick()
            until("Focus opens the running task") { it.task?.card?.task == timed.task }
            rule.onNodeWithTag("focus:ring").assertExists()
            shot("15-timer")
            tap("focus:stop")
            until("the timer stops") { s -> allCards(s).none { it.timer == Timer.STOP } }
            rule.onNodeWithTag("tab:1").performClick()
            tap("taskview:close")
            until("the task view closes after the timer") { it.task == null }
            // 10.10: with no timer running, today's next task has its Start line.
            if (screen!!.days.firstOrNull()?.nextText != null) {
                rule.onNodeWithTag("next").performScrollTo().assertIsDisplayed()
            }
        }

        rule.onNodeWithTag("tab:2").performClick()
        until("Focus shows the Day view's today") { it.view == View.DAY }
        shot("06-focus")

        rule.onNodeWithTag("tab:1").performClick()
        until("the Day view") { it.view == View.DAY && it.task == null }
        MainActivity.darkOverride = true
        shot("07-day-dark")
        MainActivity.darkOverride = null
    }
}
