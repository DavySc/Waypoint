package app.waypoint

import android.app.Activity
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.content.pm.PackageInstaller
import android.content.pm.PackageManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.util.Log
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import java.io.File
import java.net.HttpURLConnection
import java.net.URI
import java.security.MessageDigest

/**
 * The in-app update check (README.md "Updates"), as the Windows app's:
 * a minute after start and then once a day, it asks GitHub for a newer
 * Android test build, downloads its APK and checks it (size, the .sha256
 * file, GitHub's digest).  Then a toast offers "Install", which hands the
 * APK to Android's installer; Android itself checks that the APK carries
 * this app's key.  A build without a release tag never updates.
 */
object Updater {
    const val ACTION_STATUS = "app.waypoint.UPDATE_STATUS"
    private const val TAG = "waypoint"
    private const val FIRST_MS = 60_000L
    private const val EVERY_MS = 24 * 60 * 60 * 1000L

    /** The release downloaded and checked, ready to install; null until then. */
    var ready by mutableStateOf<Release?>(null)
        private set

    /** "Later" hides the toast until the app starts again. */
    var later by mutableStateOf(false)

    private var started = false
    private var file: File? = null

    fun start(app: Context) {
        if (started) return
        started = true
        val current = Updates.tagOf(versionName(app)) ?: return
        val dir = File(app.noBackupFilesDir, "update")
        val main = Handler(Looper.getMainLooper())
        Thread({
            Thread.sleep(FIRST_MS)
            while (true) {
                runCatching { check(dir, current, main) }
                    .onFailure { Log.w(TAG, "update check: $it") }
                Thread.sleep(EVERY_MS)
            }
        }, "waypoint-update").apply { isDaemon = true }.start()
    }

    private fun versionName(c: Context): String? = runCatching {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            c.packageManager.getPackageInfo(c.packageName, PackageManager.PackageInfoFlags.of(0)).versionName
        } else {
            @Suppress("DEPRECATION")
            c.packageManager.getPackageInfo(c.packageName, 0).versionName
        }
    }.getOrNull()

    private fun check(dir: File, current: String, main: Handler) {
        if (ready != null) return
        val r = Updates.newest(String(get(Updates.API)), current) ?: return
        dir.mkdirs()
        // Only the newest download is kept.
        dir.listFiles()?.forEach { if (it.name != "${r.tag}.apk") it.delete() }
        val apk = File(dir, "${r.tag}.apk")
        val sha = Updates.shaOfLine(String(get(r.shaUrl)))
        if (!apk.exists() || !ok(r, apk, sha)) {
            val part = File(dir, "${r.tag}.part")
            download(r.apkUrl, part)
            if (!ok(r, part, sha)) {
                part.delete()
                Log.w(TAG, "update ${r.tag}: the download does not match its checksum")
                return
            }
            if (!part.renameTo(apk)) return
        }
        Log.i(TAG, "update ${r.tag} ready")
        main.post {
            file = apk
            ready = r
        }
    }

    private fun ok(r: Release, f: File, sha: String?): Boolean =
        Updates.verified(r, f.length(), sha256(f), sha)

    private fun sha256(f: File): String {
        val md = MessageDigest.getInstance("SHA-256")
        f.inputStream().use { input ->
            val buf = ByteArray(64 * 1024)
            while (true) {
                val n = input.read(buf)
                if (n < 0) break
                md.update(buf, 0, n)
            }
        }
        return Updates.hex(md.digest())
    }

    private fun open(url: String): HttpURLConnection {
        val c = URI(url).toURL().openConnection() as HttpURLConnection
        c.connectTimeout = 30_000
        c.readTimeout = 60_000
        c.setRequestProperty("Accept", "application/vnd.github+json")
        c.setRequestProperty("User-Agent", "Waypoint-Android")
        if (c.responseCode != 200) {
            c.disconnect()
            throw java.io.IOException("HTTP ${c.responseCode} for $url")
        }
        return c
    }

    private fun get(url: String): ByteArray {
        val c = open(url)
        try {
            return c.inputStream.use { it.readBytes() }
        } finally {
            c.disconnect()
        }
    }

    private fun download(url: String, to: File) {
        val c = open(url)
        try {
            c.inputStream.use { input -> to.outputStream().use { input.copyTo(it) } }
        } finally {
            c.disconnect()
        }
    }

    /**
     * "Install": writes the APK into an installer session.  Android then
     * asks the person (and, the first time, to allow installs from
     * Waypoint); its answer comes back to the activity as ACTION_STATUS.
     */
    fun install(activity: Activity) {
        val apk = file ?: return
        runCatching {
            val installer = activity.packageManager.packageInstaller
            val params = PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL)
            params.setAppPackageName(activity.packageName)
            val id = installer.createSession(params)
            installer.openSession(id).use { session ->
                session.openWrite("waypoint.apk", 0, apk.length()).use { out ->
                    apk.inputStream().use { it.copyTo(out) }
                    session.fsync(out)
                }
                val back = Intent(activity, activity.javaClass).setAction(ACTION_STATUS)
                val mutable = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) PendingIntent.FLAG_MUTABLE else 0
                val pending = PendingIntent.getActivity(activity, 0, back, PendingIntent.FLAG_UPDATE_CURRENT or mutable)
                session.commit(pending.intentSender)
            }
        }.onFailure { Log.w(TAG, "update install: $it") }
    }

    /** The installer's answer: show its confirmation when it asks for one. */
    fun onStatus(activity: Activity, intent: Intent) {
        val status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE)
        if (status != PackageInstaller.STATUS_PENDING_USER_ACTION) {
            if (status != PackageInstaller.STATUS_SUCCESS) {
                Log.w(TAG, "update install: status $status ${intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE)}")
            }
            return
        }
        val confirm = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            intent.getParcelableExtra(Intent.EXTRA_INTENT, Intent::class.java)
        } else {
            @Suppress("DEPRECATION")
            intent.getParcelableExtra<Intent>(Intent.EXTRA_INTENT)
        }
        if (confirm != null) runCatching { activity.startActivity(confirm) }
    }
}
