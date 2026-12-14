/* The POSIX host (host_posix.c) on a temporary directory. */
#include "check.h"
#include "host_posix.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char names[8][64];
static int name_count;

static void each(void *arg, const char *name)
{
    (void)arg;
    if (name_count < 8) {
        snprintf(names[name_count++], sizeof names[0], "%s", name);
    }
}

static bool exists(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0;
}

static void touch(const char *p)
{
    FILE *f = fopen(p, "w");
    if (f != NULL) {
        fclose(f);
    }
}

int main(void)
{
    char dir[] = "/tmp/wpa-host-XXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    char p[1024];

    wp_host host;
    wpa_host *h = wpa_host_init(&host, dir, NULL);
    CHECK(h != NULL);
    snprintf(p, sizeof p, "%s/logs", dir);
    CHECK(strcmp(host.private_storage.default_folder, p) == 0);
    snprintf(p, sizeof p, "%s/cache.sqlite3", dir);
    CHECK(strcmp(host.private_storage.cache_path, p) == 0);

    /* Clock and random. */
    CHECK(host.clock.now_ms(host.clock.ctx) > 1700000000000LL);
    int y = 0, m = 0, d = 0;
    host.clock.local_date(host.clock.ctx, &y, &m, &d);
    CHECK(y >= 2024 && m >= 1 && m <= 12 && d >= 1 && d <= 31);
    int64_t left = wpa_host_ms_to_next_date(h);
    CHECK(left >= 0 && left <= 86400000);
    /* The start of today: today, at most a day (and an hour of clock
       change) before now. */
    int64_t start = host.clock.today_start_ms(host.clock.ctx);
    int64_t now = host.clock.now_ms(host.clock.ctx);
    CHECK(start <= now && now - start < 25 * 3600000LL);
    uint8_t a[8] = {0}, b[8] = {0};
    host.random.bytes(host.random.ctx, a, sizeof a);
    host.random.bytes(host.random.ctx, b, sizeof b);
    CHECK(memcmp(a, b, sizeof a) != 0);

    /* App-private storage. */
    const wp_private *ps = &host.private_storage;
    uint8_t buf[64];
    size_t len = 99;
    CHECK(ps->get(ps->ctx, WP_KEY_INSTALL_ID, buf, sizeof buf, &len) && len == 0);
    CHECK(ps->put(ps->ctx, WP_KEY_INSTALL_ID, (const uint8_t *)"0123456789abcdef", 16));
    CHECK(ps->get(ps->ctx, WP_KEY_INSTALL_ID, buf, sizeof buf, &len) && len == 16);
    CHECK(memcmp(buf, "0123456789abcdef", 16) == 0);
    CHECK(!ps->get(ps->ctx, WP_KEY_INSTALL_ID, buf, 4, &len) && len == 16);
    CHECK(ps->put(ps->ctx, WP_KEY_FOLDER, (const uint8_t *)"", 0));
    CHECK(ps->get(ps->ctx, WP_KEY_FOLDER, buf, sizeof buf, &len) && len == 0);
    CHECK(!ps->put(ps->ctx, "../x", (const uint8_t *)"x", 1));
    snprintf(p, sizeof p, "%s/%s.new", dir, WP_KEY_INSTALL_ID);
    CHECK(!exists(p));

    /* The lock: a second holder (another open file) is refused. */
    CHECK(ps->take_lock(ps->ctx));
    CHECK(ps->take_lock(ps->ctx));
    wp_host host2;
    wpa_host *h2 = wpa_host_init(&host2, dir, "/elsewhere");
    CHECK(h2 != NULL && strcmp(host2.private_storage.default_folder, "/elsewhere") == 0);
    CHECK(!host2.private_storage.take_lock(h2));
    wpa_host_free(h);
    CHECK(host2.private_storage.take_lock(h2));
    wpa_host_free(h2);
    h = wpa_host_init(&host, dir, NULL);

    /* The cache and its side files. */
    for (int i = 0; i < 3; i++) {
        static const char *const SIDE[] = {"", "-wal", "-journal"};
        snprintf(p, sizeof p, "%s%s", ps->cache_path, SIDE[i]);
        touch(p);
    }
    CHECK(ps->delete_cache(ps->ctx));
    CHECK(!exists(ps->cache_path));
    snprintf(p, sizeof p, "%s-wal", ps->cache_path);
    CHECK(!exists(p));
    CHECK(ps->delete_cache(ps->ctx));

    /* The folder. */
    const wp_folder *f = &host.folder;
    char folder[512];
    snprintf(folder, sizeof folder, "%s/a/b/logs", dir);
    CHECK(wpa_host_watch_folder(h) == NULL);
    CHECK(!f->list(f->ctx, folder, each, NULL));
    CHECK(wpa_host_watch_folder(h) == NULL); /* a failed list names no folder to watch */
    CHECK(f->create(f->ctx, folder));
    CHECK(f->create(f->ctx, folder));
    CHECK(f->can_write(f->ctx, folder));
    CHECK(f->append(f->ctx, folder, "x.log", (const uint8_t *)"", 0));
    uint64_t size = 99;
    CHECK(f->size(f->ctx, folder, "x.log", &size) && size == 0);
    CHECK(f->append(f->ctx, folder, "x.log", (const uint8_t *)"hello ", 6));
    CHECK(f->append(f->ctx, folder, "x.log", (const uint8_t *)"world\n", 6));
    CHECK(f->flush(f->ctx, folder, "x.log"));
    CHECK(f->size(f->ctx, folder, "x.log", &size) && size == 12);
    uint8_t got_bytes[32];
    size_t got = 0;
    CHECK(f->read(f->ctx, folder, "x.log", 6, got_bytes, 4, &got) && got == 4);
    CHECK(memcmp(got_bytes, "worl", 4) == 0);
    CHECK(f->read(f->ctx, folder, "x.log", 6, got_bytes, 32, &got) && got == 6);
    CHECK(f->read(f->ctx, folder, "x.log", 100, got_bytes, 32, &got) && got == 0);
    CHECK(!f->read(f->ctx, folder, "missing.log", 0, got_bytes, 32, &got));
    CHECK(!f->size(f->ctx, folder, "missing.log", &size));
    snprintf(p, sizeof p, "%s/sub", folder);
    CHECK(f->create(f->ctx, p));
    name_count = 0;
    CHECK(f->list(f->ctx, folder, each, NULL));
    CHECK(name_count == 1 && strcmp(names[0], "x.log") == 0);
    /* 1.8: the folder listed whole is the one to watch. */
    CHECK(wpa_host_watch_folder(h) != NULL && strcmp(wpa_host_watch_folder(h), folder) == 0);
    CHECK(!f->can_write(f->ctx, "/proc"));

    /* 12.1: the export file, made and then replaced whole. */
    snprintf(p, sizeof p, "%s/export.csv", dir);
    CHECK(wpa_host_write_file(h, p, "a,b\r\nlonger text\r\n", 18));
    CHECK(wpa_host_write_file(h, p, "x\r\n", 3));
    {
        FILE *e = fopen(p, "rb");
        char back[32] = {0};
        CHECK(e != NULL && fread(back, 1, sizeof back, e) == 3 && memcmp(back, "x\r\n", 3) == 0);
        if (e != NULL) {
            fclose(e);
        }
    }
    snprintf(p, sizeof p, "%s/export.csv.new", dir);
    CHECK(!exists(p));
    snprintf(p, sizeof p, "%s/no/such/folder/export.csv", dir);
    CHECK(!wpa_host_write_file(h, p, "x", 1));

    wpa_host_free(h);
    char cmd[600];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    CHECK(system(cmd) == 0);
    CHECK_DONE();
}
