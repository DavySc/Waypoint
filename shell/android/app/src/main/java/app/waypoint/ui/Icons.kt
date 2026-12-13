package app.waypoint.ui

import androidx.compose.foundation.Image
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ColorFilter
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.graphics.vector.PathParser
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.foundation.layout.size

/*
 * Icons as SVG path data on a 24 x 24 grid, stroked 2 wide with round caps
 * and joins: the same drawings as shell/windows/src/icons.c (the names of
 * spec 10.6, then the shell's own marks), until the design tokens file
 * holds them (spec/STACK.md).
 */
private val PATHS = mapOf(
    // spec 10.6
    "task" to "M5 5h14v14H5zM9 12l2 2 4-4",
    "code" to "M8 7l-5 5 5 5M16 7l5 5-5 5",
    "cards" to "M4 8h12v12H4zM8 8V4h12v12h-4",
    "ask" to "M12 17v.01M9 9a3 3 0 1 1 4.5 2.6c-1 .6-1.5 1.2-1.5 2.4",
    "run" to "M3 12h4l3-7 4 14 3-7h4",
    "home" to "M4 11l8-7 8 7M6 9.5V20h12V9.5M10 20v-5h4v5",
    "mail" to "M3 6h18v12H3zM3 7l9 6 9-6",
    "phone" to "M7 3h10v18H7zM11 18h2",
    "shop" to "M5 8h14l-1 12H6zM9 8a3 3 0 0 1 6 0",
    "book" to "M5 4h11a3 3 0 0 1 3 3v13H8a3 3 0 0 1-3-3zM5 17a3 3 0 0 1 3-3h11",
    "health" to "M12 20C7 17 4 13 4 9a4 4 0 0 1 8-1 4 4 0 0 1 8 1c0 4-3 8-8 11z",
    "people" to "M9 11a3 3 0 1 0 0-6 3 3 0 0 0 0 6zM3 20a6 6 0 0 1 12 0M16 5a3 3 0 0 1 0 6M18 14a5 5 0 0 1 3 6",
    // The shell's marks
    "check" to "M5 12l5 5 9-10",
    "plus" to "M12 5v14M5 12h14",
    "refresh" to "M20 11a8 8 0 0 0-14.9-3M4 4v4h4M4 13a8 8 0 0 0 14.9 3M20 20v-4h-4",
    "clock" to "M12 7v5l3 2M21 12a9 9 0 1 1-18 0 9 9 0 0 1 18 0z",
    "sunrise" to "M3 18h18M7 18a5 5 0 0 1 10 0M12 6v3M5 10l2 2M19 10l-2 2",
    "sun" to "M12 8a4 4 0 1 0 0 8 4 4 0 0 0 0-8zM12 2v2M12 20v2M2 12h2M20 12h2M5 5l1.5 1.5M17.5 17.5L19 19M19 5l-1.5 1.5M6.5 17.5L5 19",
    "moon" to "M20 14A8 8 0 1 1 10 4a6 6 0 0 0 10 10z",
    "x" to "M6 6l12 12M18 6L6 18",
    "left" to "M15 6l-6 6 6 6",
    "right" to "M9 6l6 6-6 6",
    "down" to "M6 9l6 6 6-6",
    "up" to "M6 15l6-6 6 6",
    "play" to "M8 5l11 7-11 7z",
    "stop" to "M7 7h10v10H7z",
    "trash" to "M4 7h16M10 11v6M14 11v6M6 7l1 13h10l1-13M9 7V4h6v3",
    "settings" to "M12 9a3 3 0 1 0 0 6 3 3 0 0 0 0-6zM12 2v3M12 19v3M2 12h3M19 12h3M5 5l2 2M17 17l2 2M19 5l-2 2M7 17l-2 2",
    "timer" to "M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18zM12 7.5V12l3 2M12 3v2M21 12h-2M12 21v-2M3 12h2", // the Focus tab: an analog clock (same glyph as Windows)
    "list" to "M8 6h12M8 12h12M8 18h12M4 6h.01M4 12h.01M4 18h.01",
    "day" to "M4 6h16v14H4zM4 10h16M8 3v4M16 3v4",
    "month" to "M4 6h16v14H4zM4 10h16M8 3v4M16 3v4M8 14h.01M12 14h.01M16 14h.01M8 17h.01M12 17h.01",
)

/** The 12 names of spec 10.6, in its order. */
val ICON_NAMES = listOf(
    "task", "code", "cards", "ask", "run", "home", "mail", "phone", "shop", "book", "health",
    "people",
)

/** The tint family of an icon name (0..3), as the canvas colours them. */
fun iconFamily(name: String): Int = when (name) {
    "code", "mail", "phone", "book" -> 0
    "run", "health", "home" -> 1
    "cards", "people", "shop" -> 2
    else -> 3
}

private val cache = HashMap<String, ImageVector>()

/** The drawing of `name`; that of "task" for a name it does not know (10.6). */
fun iconVector(name: String): ImageVector = cache.getOrPut(name) {
    val d = PATHS[name] ?: PATHS.getValue("task")
    ImageVector.Builder(
        name = name, defaultWidth = 24.dp, defaultHeight = 24.dp,
        viewportWidth = 24f, viewportHeight = 24f,
    ).addPath(
        pathData = PathParser().parsePathString(d).toNodes(),
        fill = null,
        stroke = SolidColor(Color.Black),
        strokeLineWidth = 2f,
        strokeLineCap = StrokeCap.Round,
        strokeLineJoin = StrokeJoin.Round,
    ).build()
}

@Composable
fun Icon(name: String, tint: Color, modifier: Modifier = Modifier, size: Dp = Size.icon) {
    Image(
        imageVector = iconVector(name),
        contentDescription = null,
        colorFilter = ColorFilter.tint(tint),
        modifier = modifier.size(size),
    )
}
