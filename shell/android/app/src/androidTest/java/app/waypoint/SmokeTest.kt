package app.waypoint

import android.graphics.Bitmap
import androidx.compose.ui.graphics.asAndroidBitmap
import androidx.compose.ui.test.ExperimentalTestApi
import androidx.compose.ui.test.captureToImage
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.onNodeWithTag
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
        rule.waitUntil(10_000) { screen?.let(cond) == true && !CoreBridge.waiting }
        rule.waitForIdle()
        assertTrue(what, screen?.let(cond) == true)
    }

    private fun shot(name: String) {
        rule.waitForIdle()
        val bmp = rule.onRoot().captureToImage().asAndroidBitmap()
        File(dir, "$name.png").outputStream().use { bmp.compress(Bitmap.CompressFormat.PNG, 100, it) }
    }

    private fun tap(tag: String) {
        rule.onNodeWithTag(tag).performScrollTo().performClick()
    }

    @OptIn(ExperimentalTestApi::class)
    @Test
    fun throughEveryView() {
        MainActivity.darkOverride = false
        until("the Day view comes") { it.view == View.DAY }
        shot("01-day")

        // The first task with steps (a "k/n" text), else the first card.
        val s = screen!!
        val cards = s.parts.flatMap { it.cards }
        assertTrue("the Day view has cards", cards.isNotEmpty())
        val card = cards.firstOrNull { c -> c.texts.any { '/' in it.text } } ?: cards.first()
        tap("card:${card.task}")
        until("the task view opens") { it.task?.card?.task == card.task }
        shot("02-task")
        rule.onNodeWithTag("taskview:close").performClick()
        until("the task view closes") { it.task == null }

        if (screen!!.dayLine.tappable) tap("dayline") else CoreBridge.post(Act.OPEN_PANEL)
        until("the panel opens") { it.panelOpen }
        shot("03-panel")
        rule.onNodeWithTag("panel:close").performClick()
        until("the panel closes") { !it.panelOpen }

        rule.onNodeWithTag("view:${View.TODO}").performClick()
        until("the To-do view comes") { it.view == View.TODO }
        rule.onNodeWithTag("create:todo").performClick().performTextInput("Smoke test caf\u00e9")
        rule.onNodeWithTag("create:todo").performImeAction()
        until("the typed task is on the list") { scr ->
            scr.groups.any { g -> g.cards.any { it.title == "Smoke test caf\u00e9" } }
        }
        shot("04-todo")

        rule.onNodeWithTag("view:${View.SETTINGS}").performClick()
        until("Settings comes") { it.view == View.SETTINGS }
        shot("05-settings")

        rule.onNodeWithTag("view:${View.DAY}").performClick()
        until("the Day view comes back") { it.view == View.DAY }
        MainActivity.darkOverride = true
        shot("06-day-dark")
        MainActivity.darkOverride = null
    }
}
