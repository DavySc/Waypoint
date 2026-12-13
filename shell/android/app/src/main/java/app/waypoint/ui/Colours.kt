package app.waypoint.ui

/*
 * The two palettes as plain 0xAARRGGBB numbers: Theme.kt turns them into
 * Compose colours, and the home-screen widget (widget/TodayWidget.kt),
 * which is drawn by the launcher and cannot use Compose, sets them on its
 * views.  This and Theme.kt are the one place colours live.
 */
data class Colours(
    val bg: Int, val well: Int, val card: Int, val raised: Int, val text: Int,
    val muted: Int, val line: Int, val accent: Int, val warn: Int, val edge: Int,
    val onAccent: Int,
    /** Part headings: anytime, morning, afternoon, evening. */
    val parts: List<Int>,
    /** Icon tints, background and foreground of four families. */
    val tintBg: List<Int>, val tintFg: List<Int>,
)

private fun c(rgb: Int) = (0xff000000.toInt()) or rgb

val LightColours = Colours(
    bg = c(0xf3f3f1), well = c(0xe6e6e3), card = c(0xffffff), raised = c(0xe9eef8),
    text = c(0x1d1e22), muted = c(0x555862), line = c(0x7b7e88), accent = c(0x3b5ea8),
    warn = c(0x8a5a12), edge = c(0xe4e4e0), onAccent = c(0xffffff),
    parts = listOf(c(0xecece9), c(0xfbe8e0), c(0xe5e9fa), c(0xeae3f8)),
    tintBg = listOf(c(0xdbe5f6), c(0xd9eadd), c(0xe8dff1), c(0xe2e2df)),
    tintFg = listOf(c(0x2f4f94), c(0x2a6339), c(0x67428f), c(0x4d5059)),
)

val DarkColours = Colours(
    bg = c(0x17181c), well = c(0x101114), card = c(0x23252b), raised = c(0x2a2d35),
    text = c(0xe4e5ea), muted = c(0xb1b4c0), line = c(0x8a8d99), accent = c(0x8eaadc),
    warn = c(0xd8b27a), edge = c(0x2c2e35), onAccent = c(0x17181c),
    parts = listOf(c(0x2a2c33), c(0x4b452f), c(0x42354a), c(0x2d3350)),
    tintBg = listOf(c(0x2c3443), c(0x2a362e), c(0x352f3e), c(0x303239)),
    tintFg = listOf(c(0xa9bfe6), c(0xa5c9ae), c(0xc6b3da), c(0xbcbfc9)),
)

/** The icon family (tint) of an icon name (10.6). */
fun iconFamilyOf(name: String): Int = when (name) {
    "code", "mail", "phone", "book" -> 0
    "run", "health", "home" -> 1
    "cards", "people", "shop" -> 2
    else -> 3
}
