/* Checks of WO-1.01 (core/src/crc32.h) against harness/vectors crc32.tsv. */
// covers: 1.3
#include "crc32.h"
#include "vec.h"

int main(int argc, char **argv)
{
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "crc32.tsv"));
    while (vec_next(&v)) {
        size_t len;
        uint8_t *data = vec_bytes(&v, 1, &len);
        uint32_t want = (uint32_t)strtoul(vec_str(&v, 2), NULL, 16);
        uint32_t got = wp_crc32(data, len);
        vec_check(got == want, &v, "1.3 a", "wp_crc32 gave %08lx, want %08lx", (unsigned long)got,
                  (unsigned long)want);
        /* 1.7: the CRC is built up as a log is read, so every split agrees. */
        size_t step = len > 64 ? len / 17 + 1 : 1;
        for (size_t cut = 0; cut <= len; cut += step) {
            uint32_t part =
                wp_crc32_update(wp_crc32(data, cut), data ? data + cut : NULL, len - cut);
            vec_check(part == want, &v, "1.7", "split at %zu gave %08lx, want %08lx", cut,
                      (unsigned long)part, (unsigned long)want);
        }
        vec_check(wp_crc32_update(0, data, len) == want, &v, "1.7", "update from 0 differs");
        free(data);
    }
    vec_check(wp_crc32(NULL, 0) == 0, NULL, "1.7", "CRC of no bytes is not 0");
    return vec_done("crc32");
}
