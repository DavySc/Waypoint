package app.waypoint

import org.json.JSONArray

/**
 * A test build on GitHub's releases that is newer than this one
 * (android-shell.yml, "prerelease"): its tag and its APK.
 */
data class Release(
    val tag: String,
    val apkUrl: String,
    val apkSize: Long,
    /** GitHub's "sha256:..." digest of the APK, when the API gives one. */
    val apkDigest: String?,
    val shaUrl: String,
)

/**
 * The pure half of the in-app update check (README.md "Updates"), kept
 * apart from the network and the installer so unit tests can run it.
 */
object Updates {
    const val PREFIX = "android-"
    const val API = "https://api.github.com/repos/DavySc/Waypoint/releases?per_page=30"

    /**
     * The release tag of a version name "0.1 (android-...)" (app/build.gradle.kts),
     * or null for a build without one (local, pull request: they never update).
     */
    fun tagOf(versionName: String?): String? {
        val tag = versionName?.substringAfter('(', "")?.substringBefore(')') ?: return null
        return if (tag.startsWith(PREFIX)) tag else null
    }

    /**
     * The newest Android release in GitHub's release list newer than
     * `current`, with both its assets, or null.  Tags are
     * android-YYYYMMDD-HHMM-sha7 (the commit's UTC time), so a later tag
     * sorts after an earlier one.
     */
    fun newest(json: String, current: String): Release? {
        val list = JSONArray(json)
        var best: Release? = null
        for (i in 0 until list.length()) {
            val r = list.optJSONObject(i) ?: continue
            if (r.optBoolean("draft")) continue
            val tag = r.optString("tag_name")
            if (!tag.startsWith(PREFIX) || tag <= current) continue
            if (best != null && tag <= best.tag) continue
            val assets = r.optJSONArray("assets") ?: continue
            var apk: Release? = null
            var sha: String? = null
            for (k in 0 until assets.length()) {
                val a = assets.optJSONObject(k) ?: continue
                val url = a.optString("browser_download_url")
                when (a.optString("name")) {
                    "Waypoint-$tag.apk" -> apk = Release(
                        tag, url, a.optLong("size"), a.optString("digest").ifEmpty { null }, "",
                    )
                    "Waypoint-$tag.apk.sha256" -> sha = url
                }
            }
            if (apk != null && sha != null && apk.apkUrl.startsWith("https://") && sha.startsWith("https://")) {
                best = apk.copy(shaUrl = sha)
            }
        }
        return best
    }

    /** The hash in a `sha256sum` line ("<64 hex>  name"), lower case, or null. */
    fun shaOfLine(text: String): String? {
        val h = text.trim().substringBefore(' ').lowercase()
        return if (h.length == 64 && h.all { it in '0'..'9' || it in 'a'..'f' }) h else null
    }

    /** Whether a downloaded APK of `size` bytes and SHA-256 `hash` is the release's. */
    fun verified(r: Release, size: Long, hash: String, shaFile: String?): Boolean {
        if (size != r.apkSize || size <= 0) return false
        if (shaFile == null || shaFile != hash) return false
        val digest = r.apkDigest ?: return true
        return digest.lowercase() == "sha256:$hash"
    }

    fun hex(bytes: ByteArray): String = bytes.joinToString("") { "%02x".format(it.toInt() and 0xff) }
}
