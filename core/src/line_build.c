#include "line_build.h"

#include "buf.h"
#include "crc32.h"
#include "err.h"
#include "json_write.h"
#include "line.h"

/* Length of the "CRC space" prefix of a line: 8 hex digits and a space. */
#define LINE_BUILD_PREFIX 9

/* 2^53: the bound of `l` and `c` (SPEC 1.3 (e)). */
#define LINE_BUILD_LIMIT ((int64_t)1 << 53)

/* True when d is 16 lowercase hex digits (SPEC 1.3 (f)). */
static bool line_build_is_hex16(const char *d)
{
    for (size_t i = 0; i < 16; i++) {
        char c = d[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            return false;
    }
    return true;
}

/* Appends J: {"l":L,"c":C,"d":"D","w":[[item,field,value],...]}, with no
   white space (1.12 step 4). */
static wp_err line_build_json(wp_buf *out, const wp_stamp *stamp, const wp_out_write *writes,
                              size_t count)
{
    wp_err e = wp_buf_append_str(out, "{\"l\":");
    if (e == WP_ERR_OK)
        e = wp_json_write_int(out, stamp->l);
    if (e == WP_ERR_OK)
        e = wp_buf_append_str(out, ",\"c\":");
    if (e == WP_ERR_OK)
        e = wp_json_write_int(out, stamp->c);
    if (e == WP_ERR_OK)
        e = wp_buf_append_str(out, ",\"d\":\"");
    if (e == WP_ERR_OK)
        e = wp_buf_append(out, stamp->d, 16);
    if (e == WP_ERR_OK)
        e = wp_buf_append_str(out, "\",\"w\":[");

    for (size_t i = 0; e == WP_ERR_OK && i < count; i++) {
        const wp_out_write *w = &writes[i];
        if (i > 0)
            e = wp_buf_append_byte(out, ',');
        if (e == WP_ERR_OK)
            e = wp_buf_append_byte(out, '[');
        if (e == WP_ERR_OK)
            e = wp_json_write_string(out, w->item, w->item_len);
        if (e == WP_ERR_OK)
            e = wp_buf_append_byte(out, ',');
        if (e == WP_ERR_OK)
            e = wp_json_write_string(out, w->field, w->field_len);
        if (e == WP_ERR_OK)
            e = wp_buf_append_byte(out, ',');
        WP_ASSERT(w->value_len > 0); /* canonical JSON is never empty */
        if (e == WP_ERR_OK)
            e = wp_buf_append(out, w->value, w->value_len);
        if (e == WP_ERR_OK)
            e = wp_buf_append_byte(out, ']');
    }

    if (e == WP_ERR_OK)
        e = wp_buf_append_str(out, "]}");
    return e;
}

wp_err wp_line_build(wp_buf *out, const wp_stamp *stamp, const wp_out_write *writes, size_t count)
{
    WP_ASSERT(count >= 1);
    WP_ASSERT(stamp->l >= 0 && stamp->l < LINE_BUILD_LIMIT);
    WP_ASSERT(stamp->c >= 0 && stamp->c < LINE_BUILD_LIMIT);
    WP_ASSERT(line_build_is_hex16(stamp->d));

    static const char hex[] = "0123456789abcdef";
    size_t start = out->len;

    /* The CRC is not known until J is written: reserve its 8 digits and
       the space, then fill them in. */
    wp_err e = wp_buf_append_str(out, "00000000 ");
    if (e == WP_ERR_OK)
        e = line_build_json(out, stamp, writes, count);
    if (e == WP_ERR_OK) {
        size_t j = start + LINE_BUILD_PREFIX;
        uint32_t crc = wp_crc32(out->data + j, out->len - j);
        for (int i = 0; i < 8; i++) {
            uint32_t nibble = (crc >> (28 - 4 * i)) & 0xFu;
            out->data[start + (size_t)i] = (uint8_t)hex[nibble];
        }
        e = wp_buf_append_byte(out, '\n');
    }

    if (e != WP_ERR_OK)
        out->len = start;
    return e;
}
