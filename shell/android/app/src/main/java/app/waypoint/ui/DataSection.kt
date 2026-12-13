package app.waypoint.ui

import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.unit.dp
import app.waypoint.Exporter

/* The texts of the Windows shell's "Your data" section (shell/windows/src/ui.c). */
private const val YOUR_DATA = "Your data"
private const val DATA_LINE = "Your plans are plain files in the folder above, on your devices only. " +
    "Waypoint sends nothing about them anywhere."
private const val EXPORT = "Export…"

/**
 * Settings "Your data" (spec 12.1, docs/PRIVACY.md): what stays on the
 * device, and "Export…".  Export reads the cache, so it works in "Folder
 * unavailable" mode too: it is never disabled.  `onExport` opens the
 * system's save screen (MainActivity).
 */
@Composable
fun DataSection(onExport: () -> Unit) {
    val p = Theme.colours
    Label(YOUR_DATA)
    T(DATA_LINE, Theme.type.body, p.muted)
    Gap(8.dp)
    Button(EXPORT, onExport, tag = "export")
    Exporter.note?.let {
        Gap(8.dp)
        T(it, Theme.type.small, p.muted, Modifier.testTag("export-note"))
    }
    DisposableEffect(Unit) { onDispose { Exporter.forget() } }
}
