package app.waypoint.ui

import android.content.res.AssetManager
import android.content.Context
import android.content.SharedPreferences
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.remember
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.ExperimentalTextApi
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontVariation
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.em
import androidx.compose.ui.unit.sp

/*
 * Design tokens of the Android shell: the colours, type and sizes of the
 * phone boards of the design canvas (design/canvas/Main.dc.html, its
 * `themes` table; the same values as shell/windows/src/tokens.h).
 * spec/STACK.md wants both shells' tokens generated from one file (the
 * "Design tokens generator" side task of docs/PLAN.md); until then this
 * file is the one place they live, and no other file holds a literal
 * colour or size.
 */

@Immutable
data class Palette(
    val bg: Color, val well: Color, val card: Color, val raised: Color, val text: Color,
    val muted: Color, val line: Color, val accent: Color, val warn: Color, val edge: Color,
    val onAccent: Color,
    /** Part headings: anytime, morning, afternoon, evening. */
    val parts: List<Color>,
    /** Icon tints, background and foreground of four families. */
    val tintBg: List<Color>, val tintFg: List<Color>,
)

private fun c(rgb: Long) = Color(0xff000000 or rgb)

val Light = Palette(
    bg = c(0xf3f3f1), well = c(0xe6e6e3), card = c(0xffffff), raised = c(0xe9eef8),
    text = c(0x1d1e22), muted = c(0x555862), line = c(0x7b7e88), accent = c(0x3b5ea8),
    warn = c(0x8a5a12), edge = c(0xe4e4e0), onAccent = c(0xffffff),
    parts = listOf(c(0xecece9), c(0xfbe8e0), c(0xe5e9fa), c(0xeae3f8)),
    tintBg = listOf(c(0xdbe5f6), c(0xd9eadd), c(0xe8dff1), c(0xe2e2df)),
    tintFg = listOf(c(0x2f4f94), c(0x2a6339), c(0x67428f), c(0x4d5059)),
)

val Dark = Palette(
    bg = c(0x17181c), well = c(0x101114), card = c(0x23252b), raised = c(0x2a2d35),
    text = c(0xe4e5ea), muted = c(0xb1b4c0), line = c(0x8a8d99), accent = c(0x8eaadc),
    warn = c(0xd8b27a), edge = c(0x2c2e35), onAccent = c(0x17181c),
    parts = listOf(c(0x2a2c33), c(0x4b452f), c(0x42354a), c(0x2d3350)),
    tintBg = listOf(c(0x2c3443), c(0x2a362e), c(0x352f3e), c(0x303239)),
    tintFg = listOf(c(0xa9bfe6), c(0xa5c9ae), c(0xc6b3da), c(0xbcbfc9)),
)

/** Sizes in dp (Main.dc.html). */
object Size {
    val pad = 20.dp
    val gap = 12.dp
    val cardRadius = 14.dp
    val partRadius = 14.dp
    val pillRadius = 22.dp
    val button = 44.dp
    val iconDot = 34.dp
    val icon = 18.dp
    val tick = 22.dp
    val field = 44.dp
    val sheetRadius = 28.dp
}

@Immutable
data class Type(
    val body: TextStyle, val bodyBold: TextStyle, val small: TextStyle, val caps: TextStyle,
    val tiny: TextStyle, val heading: TextStyle, val title: TextStyle,
)

@OptIn(ExperimentalTextApi::class)
private fun variable(assets: AssetManager, file: String, weight: Int) = Font(
    path = file,
    assetManager = assets,
    weight = FontWeight(weight),
    variationSettings = FontVariation.Settings(FontVariation.weight(weight)),
)

/** Figtree and Fraunces ship with the app (spec/STACK.md; assets from shell/windows/fonts). */
fun type(assets: AssetManager): Type {
    val figtree = FontFamily(
        variable(assets, "Figtree.ttf", 400),
        variable(assets, "Figtree.ttf", 600),
    )
    val fraunces = FontFamily(variable(assets, "Fraunces.ttf", 400))
    fun s(f: FontFamily, size: Int, line: Int, weight: Int = 400, track: Double = 0.0) = TextStyle(
        fontFamily = f, fontSize = size.sp, lineHeight = line.sp, fontWeight = FontWeight(weight),
        letterSpacing = track.em,
    )
    return Type(
        body = s(figtree, 15, 20),
        bodyBold = s(figtree, 15, 20, 600),
        small = s(figtree, 13, 18),
        caps = s(figtree, 12, 20, 600, 0.08),
        tiny = s(figtree, 12, 16),
        heading = s(fraunces, 22, 28),
        title = s(fraunces, 30, 36),
    )
}

val LocalPalette = staticCompositionLocalOf { Light }
val LocalType = staticCompositionLocalOf<Type> { error("no type") }

object Theme {
    val colours: Palette @Composable get() = LocalPalette.current
    val type: Type @Composable get() = LocalType.current
}

/** The bit of a To-do group's heading in ThemeChoice.todoFolded, as the Windows shell's (wpw_todo_bit). */
fun todoBit(heading: String): Int = when (heading) {
    "High" -> 1
    "Medium" -> 2
    "Low" -> 4
    "To-do" -> 8
    "Done" -> TODO_DONE_BIT
    else -> 0
}

const val TODO_DONE_BIT = 16

/**
 * Light or dark, as chosen in Settings and kept in the app's preferences;
 * light until the user picks dark (Davy, 2026-12-09: light by default).
 * Also the folded To-do groups.
 */
object ThemeChoice {
    private var prefs: SharedPreferences? = null
    var dark by mutableStateOf(false)
        private set

    /** The folded To-do groups, a bit per heading (todoBit); "Done" starts folded (4.1). */
    var todoFolded by mutableStateOf(TODO_DONE_BIT)
        private set

    fun init(context: Context) {
        prefs = context.getSharedPreferences("shell", Context.MODE_PRIVATE)
        dark = prefs?.getBoolean("dark", false) ?: false
        todoFolded = prefs?.getInt("todoFolded", TODO_DONE_BIT) ?: TODO_DONE_BIT
    }

    fun fold(bit: Int) {
        todoFolded = todoFolded xor bit
        prefs?.edit()?.putInt("todoFolded", todoFolded)?.apply()
    }

    fun set(dark: Boolean) {
        this.dark = dark
        prefs?.edit()?.putBoolean("dark", dark)?.apply()
    }
}

@Composable
fun WaypointTheme(dark: Boolean = ThemeChoice.dark, content: @Composable () -> Unit) {
    val assets = LocalContext.current.assets
    val t = remember(assets) { type(assets) }
    CompositionLocalProvider(
        LocalPalette provides if (dark) Dark else Light,
        LocalType provides t,
        content = content,
    )
}
