/* update.h: which build is newer, which release is picked from GitHub's
   list (a real answer, tests/data/releases-zip-only.json, and the same
   with the update's assets added, releases.json), and the two small files
   beside an update.

     test_update DIR   (DIR: tests/data) */
#include "check.h"
#include "update.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OLD "windows-20000101-0000-0000000"
#define T1345 "windows-20261210-1345-9b333ab"
#define T1051 "windows-20261210-1051-0f3246c"

static char *slurp(const char *dir, const char *name, size_t *len)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        fprintf(stderr, "cannot open %s\n", path);
        exit(2);
    }
    char *buf = malloc(1 << 20);
    *len = fread(buf, 1, (1 << 20) - 1, f);
    buf[*len] = '\0';
    fclose(f);
    return buf;
}

/* Replaces the first `from` by `to` of the same length. */
static void replace_first(char *buf, const char *from, const char *to)
{
    char *p = strstr(buf, from);
    CHECK(p != NULL && strlen(from) == strlen(to));
    if (p != NULL) {
        memcpy(p, to, strlen(to));
    }
}

static wpw_pick pick(const char *json, size_t len, const char *own, wpw_release *r)
{
    memset(r, 0, sizeof *r);
    return wpw_update_pick((const uint8_t *)json, len, own, r);
}

static void test_tags(void)
{
    CHECK(wpw_update_tag_valid(T1345));
    CHECK(!wpw_update_tag_valid(""));
    CHECK(!wpw_update_tag_valid(NULL));
    CHECK(!wpw_update_tag_valid("windows-20261210-1345-9b333aB"));  /* capital */
    CHECK(!wpw_update_tag_valid("windows-20261210-1345-9b333ab0")); /* too long */
    CHECK(!wpw_update_tag_valid("windows-2026121O-1345-9b333ab"));  /* letter O */
    CHECK(!wpw_update_tag_valid("android-20261210-1345-9b333ab"));
    CHECK(!wpw_update_tag_valid("windows-20261210_1345-9b333ab"));

    CHECK(wpw_update_newer(T1051, T1345));
    CHECK(!wpw_update_newer(T1345, T1051));
    CHECK(!wpw_update_newer(T1345, T1345));
    CHECK(wpw_update_newer(T1345, "windows-20261210-1345-0000000")); /* same minute */
    CHECK(wpw_update_newer("windows-20261231-2359-fffffff", "windows-20270101-0000-0000000"));
    CHECK(!wpw_update_newer("", T1345)); /* a build without a tag never updates */
    CHECK(!wpw_update_newer(T1345, "windows-latest"));
}

static void test_pick(const char *dir)
{
    size_t len;
    wpw_release r;
    char *zip_only = slurp(dir, "releases-zip-only.json", &len);
    CHECK(pick(zip_only, len, OLD, &r) == WPW_PICK_NONE); /* builds before the updater */
    free(zip_only);

    char *json = slurp(dir, "releases.json", &len);
    CHECK(pick(json, len, OLD, &r) == WPW_PICK_FOUND);
    CHECK(strcmp(r.tag, T1345) == 0);
    CHECK(strcmp(r.exe_url, WPW_UPDATE_DOWNLOAD T1345 "/Waypoint.exe") == 0);
    CHECK(strcmp(r.sum_url, WPW_UPDATE_DOWNLOAD T1345 "/Waypoint.exe.sha256") == 0);
    CHECK(r.size == 3145728);
    CHECK(strncmp(r.digest, "abababab", 8) == 0 && strlen(r.digest) == 64);
    CHECK(pick(json, len, T1051, &r) == WPW_PICK_FOUND && strcmp(r.tag, T1345) == 0);
    CHECK(pick(json, len, T1345, &r) == WPW_PICK_NONE);
    CHECK(pick(json, len, "", &r) == WPW_PICK_NONE);
    CHECK(pick(json, len - 2, OLD, &r) == WPW_PICK_BAD); /* cut short */
    CHECK(pick("{}", 2, OLD, &r) == WPW_PICK_BAD);
    CHECK(pick("[]", 2, OLD, &r) == WPW_PICK_NONE);

    /* A release whose exe is not where it must be is passed over: the
       older one is picked. */
    char *copy = malloc(len + 1);
    const char *bad[][2] = {
        {"DavySc/Waypoint/releases/download/" T1345 "/Waypoint.exe\"",
         "DavySc/Waypoinx/releases/download/" T1345 "/Waypoint.exe\""},
        {"\"size\": 3145728", "\"size\":67108865"}, /* over WPW_UPDATE_EXE_MAX */
        {"\"digest\": \"sha256:abab", "\"digest\": \"sha512:abab"},
        {"\"state\": \"uploaded\",\n        \"size\": 3145728",
         "\"state\": \"starter\",\n         \"size\": 3145728"},
        {"\"draft\": false", "\"draft\": 0    "},
        {"\"name\": \"Waypoint.exe.sha256\"", "\"name\": \"Waypoint.exe.sha255\""},
        {"\"tag_name\": \"windows-20261210-1345", "\"tag_name\": \"windows-20261210-13:5"},
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        memcpy(copy, json, len + 1);
        replace_first(copy, bad[i][0], bad[i][1]);
        bool older = pick(copy, len, OLD, &r) == WPW_PICK_FOUND && strcmp(r.tag, T1051) == 0;
        if (!older) {
            fprintf(stderr, "plant %zu was not passed over\n", i);
        }
        CHECK(older);
    }
    free(copy);
    free(json);
}

static void test_files(void)
{
    char hex[WPW_UPDATE_HEX_CAP], tag[WPW_UPDATE_TAG_CAP];
    const char *h = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    char line[128];
    snprintf(line, sizeof line, "%s  Waypoint.exe\n", h);
    CHECK(wpw_update_sum_parse((const uint8_t *)line, strlen(line), hex) && strcmp(hex, h) == 0);
    snprintf(line, sizeof line, "%s  Waypoint.exe\r\n", h);
    CHECK(wpw_update_sum_parse((const uint8_t *)line, strlen(line), hex));
    snprintf(line, sizeof line, "%s  Waypoint.exe", h);
    CHECK(wpw_update_sum_parse((const uint8_t *)line, strlen(line), hex));
    snprintf(line, sizeof line, "%s  Other.exe\n", h);
    CHECK(!wpw_update_sum_parse((const uint8_t *)line, strlen(line), hex));
    snprintf(line, sizeof line, "%s  Waypoint.exe\n\n", h);
    CHECK(!wpw_update_sum_parse((const uint8_t *)line, strlen(line), hex));
    snprintf(line, sizeof line, "0123456789ABCDEF%s  Waypoint.exe\n", h + 16);
    CHECK(!wpw_update_sum_parse((const uint8_t *)line, strlen(line), hex));
    snprintf(line, sizeof line, "%s Waypoint.exe\n", h);
    CHECK(!wpw_update_sum_parse((const uint8_t *)line, strlen(line), hex));

    uint8_t hash[32];
    for (int i = 0; i < 32; i++) {
        hash[i] = (uint8_t)(i * 8 + 1);
    }
    wpw_update_hex(hash, hex);
    CHECK(strncmp(hex, "0109111921", 10) == 0 && strlen(hex) == 64);

    snprintf(line, sizeof line, "%s %s\n", T1345, h);
    CHECK(wpw_update_note_parse((const uint8_t *)line, strlen(line), tag, hex));
    CHECK(strcmp(tag, T1345) == 0 && strcmp(hex, h) == 0);
    snprintf(line, sizeof line, "%s %s", T1345, h + 1);
    CHECK(!wpw_update_note_parse((const uint8_t *)line, strlen(line), tag, hex));
    snprintf(line, sizeof line, "windows-latest-0000-0000000 %s", h);
    CHECK(!wpw_update_note_parse((const uint8_t *)line, strlen(line), tag, hex));
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: test_update DIR\n");
        return 2;
    }
    test_tags();
    test_pick(argv[1]);
    test_files();
    CHECK_DONE();
}
