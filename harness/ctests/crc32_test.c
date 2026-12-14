/* Checks of WO-1.01 (core/src/crc32.h) against harness/vectors crc32.tsv. */
// covers: 1.3
#include "crc32.h"
#include "vec.h"

/* The CRC one bit at a time, straight from the polynomial: the reference for the tables. */
static uint32_t crc_bitwise(const uint8_t *data, size_t len)
{
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        c ^= data[i];
        for (int k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return c ^ 0xFFFFFFFFu;
}

int main(int argc, char **argv)
{
    /* Every length 0..64 at every alignment 0..7, every byte value, against the bit-by-bit CRC
       (the eight-byte steps and the bytes after them). */
    uint8_t bytes[80];
    for (size_t i = 0; i < sizeof bytes; i++)
        bytes[i] = (uint8_t)(i * 37u + 11u);
    for (size_t at = 0; at < 8; at++)
        for (size_t len = 0; len <= 64; len++)
            vec_check(wp_crc32(bytes + at, len) == crc_bitwise(bytes + at, len), NULL, "1.3 a",
                      "wp_crc32 of %zu bytes at %zu differs from the bitwise CRC", len, at);
    uint8_t all[256];
    for (size_t i = 0; i < 256; i++)
        all[i] = (uint8_t)i;
    vec_check(wp_crc32(all, 256) == crc_bitwise(all, 256), NULL, "1.3 a",
              "wp_crc32 of the 256 byte values differs from the bitwise CRC");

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
