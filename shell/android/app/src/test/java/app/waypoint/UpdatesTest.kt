package app.waypoint

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** The pure half of the in-app update check (Updates.kt). */
class UpdatesTest {
    private fun release(tag: String, draft: Boolean = false, sha: Boolean = true, digest: String? = null): String {
        val apk = """{"name":"Waypoint-$tag.apk","size":100,"browser_download_url":"https://example.test/$tag.apk"""" +
            (if (digest != null) ""","digest":"$digest"""" else "") + "}"
        val shaAsset = if (sha) """,{"name":"Waypoint-$tag.apk.sha256","size":90,"browser_download_url":"https://example.test/$tag.sha256"}""" else ""
        return """{"tag_name":"$tag","draft":$draft,"prerelease":true,"assets":[$apk$shaAsset]}"""
    }

    private fun list(vararg r: String) = r.joinToString(",", "[", "]")

    private val now = "android-20261211-2240-778b9a8"

    @Test
    fun tagOfReadsTheVersionName() {
        assertEquals(now, Updates.tagOf("0.1 ($now)"))
        assertNull(Updates.tagOf("0.1 (dev)"))
        assertNull(Updates.tagOf(null))
        assertNull(Updates.tagOf("0.1"))
    }

    @Test
    fun picksTheNewestNewerAndroidRelease() {
        val json = list(
            release("windows-20261212-0600-aaaaaaa"),
            release("android-20261212-0536-386913e"),
            release("android-20261212-0700-9999999"),
            release(now),
            release("android-20261210-1200-1111111"),
        )
        val r = Updates.newest(json, now)!!
        assertEquals("android-20261212-0700-9999999", r.tag)
        assertEquals("https://example.test/android-20261212-0700-9999999.apk", r.apkUrl)
        assertEquals("https://example.test/android-20261212-0700-9999999.sha256", r.shaUrl)
        assertEquals(100L, r.apkSize)
    }

    @Test
    fun nothingWhenUpToDate() {
        assertNull(Updates.newest(list(release(now), release("android-20261210-1200-1111111")), now))
    }

    @Test
    fun skipsDraftsAndReleasesWithoutChecksum() {
        val json = list(
            release("android-20261213-0000-2222222", draft = true),
            release("android-20261213-0100-3333333", sha = false),
            release("android-20261212-0900-4444444"),
        )
        assertEquals("android-20261212-0900-4444444", Updates.newest(json, now)!!.tag)
    }

    @Test
    fun checksumLine() {
        val h = "a".repeat(64)
        assertEquals(h, Updates.shaOfLine("${h.uppercase()}  Waypoint.apk\n"))
        assertNull(Updates.shaOfLine("not a hash"))
    }

    @Test
    fun verifiesSizeHashAndDigest() {
        val h = "b".repeat(64)
        val r = Release("t", "https://x", 100, null, "https://y")
        assertTrue(Updates.verified(r, 100, h, h))
        assertFalse(Updates.verified(r, 99, h, h))
        assertFalse(Updates.verified(r, 100, h, "c".repeat(64)))
        assertFalse(Updates.verified(r, 100, h, null))
        assertTrue(Updates.verified(r.copy(apkDigest = "sha256:$h"), 100, h, h))
        assertFalse(Updates.verified(r.copy(apkDigest = "sha256:" + "d".repeat(64)), 100, h, h))
    }

    @Test
    fun hex() {
        assertEquals("00ff10", Updates.hex(byteArrayOf(0, -1, 16)))
    }
}
