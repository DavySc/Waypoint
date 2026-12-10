/*
 * What the updater decides, with no Windows in it (tested on Linux,
 * tests/test_update.c).  updater.c does the network and the files.
 *
 * A Windows build is named by its release tag, windows-YYYYMMDD-HHMM-sha:
 * the UTC time of its commit on main and the commit's first 7 hex digits
 * (.github/workflows/windows-shell.yml).  The build carries its own tag
 * (WPW_RELEASE); a build without one (a local or a PR build) never updates.
 *
 * The answer of GitHub's "list releases" call is outside input (MEM-4):
 * it is parsed here, once, with the core's JSON parser (ARCH-1), and every
 * URL is checked to be one of this repository's release downloads.
 */
#ifndef WPW_UPDATE_H
#define WPW_UPDATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WPW_UPDATE_TAG_CAP 32 /* "windows-20261210-1345-9b333ab" and its NUL */
#define WPW_UPDATE_URL_CAP 160
#define WPW_UPDATE_HEX_CAP 65 /* a SHA-256 in lower-case hex, and its NUL */
/* Larger downloads are refused (MEM-2): the exe is about 3 MB. */
#define WPW_UPDATE_EXE_MAX (64 * 1024 * 1024)
#define WPW_UPDATE_LIST_MAX (4 * 1024 * 1024)

/* Where the releases are listed (newest first) and downloaded from. */
#define WPW_UPDATE_LIST_URL "https://api.github.com/repos/DavySc/Waypoint/releases?per_page=30"
#define WPW_UPDATE_DOWNLOAD "https://github.com/DavySc/Waypoint/releases/download/"
#define WPW_UPDATE_EXE "Waypoint.exe"
#define WPW_UPDATE_SUM "Waypoint.exe.sha256"

typedef struct wpw_release {
    char tag[WPW_UPDATE_TAG_CAP];
    char exe_url[WPW_UPDATE_URL_CAP];
    char sum_url[WPW_UPDATE_URL_CAP];
    char digest[WPW_UPDATE_HEX_CAP]; /* GitHub's SHA-256 of the exe */
    int64_t size;                    /* of the exe, in bytes */
} wpw_release;

/* True when `tag` is windows-YYYYMMDD-HHMM-xxxxxxx (lower-case hex). */
bool wpw_update_tag_valid(const char *tag);
/* True when `tag` is a different build from `own` and not an older one.
   False when either is not a valid tag. */
bool wpw_update_newer(const char *own, const char *tag);

typedef enum wpw_pick {
    WPW_PICK_NONE = 0, /* no release newer than `own` carries the exe */
    WPW_PICK_FOUND,    /* *out is the newest that does */
    WPW_PICK_BAD,      /* not a list of releases (or out of memory) */
} wpw_pick;

/* From the list of releases, the newest one newer than `own` that is not
   a draft and carries both Waypoint.exe (uploaded, with GitHub's SHA-256,
   at most WPW_UPDATE_EXE_MAX bytes) and Waypoint.exe.sha256.  A release
   that lacks any of it is passed over. */
wpw_pick wpw_update_pick(const uint8_t *json, size_t len, const char *own, wpw_release *out);

/* The SHA-256 of a sha256sum line, "<64 hex>  Waypoint.exe", the file
   Waypoint.exe.sha256.  False when it is not one such line (a final
   newline, with or without \r, is allowed: WIN-4). */
bool wpw_update_sum_parse(const uint8_t *text, size_t len, char hex[WPW_UPDATE_HEX_CAP]);

/* Lower-case hex of a 32-byte hash. */
void wpw_update_hex(const uint8_t hash[32], char hex[WPW_UPDATE_HEX_CAP]);

/* The file next.txt beside a downloaded update: "<tag> <hex>\n".  Both
   ways; parse is false unless the tag is valid and hex is 64 hex digits. */
bool wpw_update_note_parse(const uint8_t *text, size_t len, char tag[WPW_UPDATE_TAG_CAP],
                           char hex[WPW_UPDATE_HEX_CAP]);

#endif
