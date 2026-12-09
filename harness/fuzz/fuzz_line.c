/* H18 (docs/PLAN.md, "Quality evidence"): libFuzzer target for the log-line parser of 1.3.
   Every input is cut after its first '\n', if it has one (wp_line_parse's contract: the read pass
   hands it one line), and copied into a buffer of exactly that size (STYLE.md TEST-3),
   so a read one byte past the line is an ASan report, not allocator slack.  Besides "no crash, no
   sanitizer report", it checks what 1.3 says a valid line is:
     - (h) a valid line is at most WP_LINE_MAX bytes and ends in '\n';
     - (a) its first 8 bytes are the lowercase hex CRC-32 of J, followed by one space;
     - (g) it has at least one write, and every write's nodes are inside the parsed doc;
     - the parser is a function: parsing the same bytes again gives the same answer. */
// covers: 1.3
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "buf.h"
#include "crc32.h"
#include "line.h"

static void fail(const char *what)
{
    fprintf(stderr, "fuzz_line: %s\n", what);
    abort();
}

static void check_valid(const uint8_t *line, size_t len, const wp_edit *edit)
{
    if (len > WP_LINE_MAX || len < 10 || line[len - 1] != '\n')
        fail("a valid line breaks the length or '\\n' rule of 1.3 (h)");
    static const char hex[] = "0123456789abcdef";
    uint32_t crc = wp_crc32(line + 9, len - 10);
    for (int i = 0; i < 8; i++) {
        if (line[i] != (uint8_t)hex[(crc >> (28 - 4 * i)) & 0xFu])
            fail("a valid line's 8 hex digits are not the CRC-32 of J (1.3 (a))");
    }
    if (line[8] != ' ')
        fail("a valid line has no space after its CRC (1.3)");
    if (edit->write_count == 0)
        fail("a valid line has no write (1.3 (g))");
    for (size_t i = 0; i < edit->write_count; i++) {
        const wp_write *w = &edit->writes[i];
        if (w->item >= edit->doc.node_count || w->field >= edit->doc.node_count ||
            w->value >= edit->doc.node_count)
            fail("a write names a node outside the doc");
        if (edit->doc.nodes[w->item].kind != WP_JSON_STRING ||
            edit->doc.nodes[w->field].kind != WP_JSON_STRING)
            fail("a write's item or field is not a string (1.3 (g))");
    }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    const uint8_t *nl = size ? memchr(data, '\n', size) : NULL;
    if (nl)
        size = (size_t)(nl - data) + 1;
    /* Exactly sized: malloc(0) may return NULL, so an empty input gets one byte it never reads. */
    uint8_t *line = malloc(size ? size : 1);
    if (!line)
        return 0;
    if (size)
        memcpy(line, data, size);
    wp_arena *a = NULL;
    wp_arena *b = NULL;
    if (wp_arena_new(&a) != WP_ERR_OK || wp_arena_new(&b) != WP_ERR_OK)
        goto done;
    bool valid = false, again = false;
    wp_edit edit, edit2;
    wp_err e = wp_line_parse(line, size, a, &valid, &edit);
    wp_err e2 = wp_line_parse(line, size, b, &again, &edit2);
    if (e != e2)
        fail("two parses of the same bytes returned different errors");
    if (e == WP_ERR_OK) {
        if (valid != again)
            fail("two parses of the same bytes disagree on validity");
        if (valid) {
            check_valid(line, size, &edit);
            if (edit.write_count != edit2.write_count || edit.stamp.l != edit2.stamp.l ||
                edit.stamp.c != edit2.stamp.c)
                fail("two parses of the same valid line give different edits");
        }
    }
done:
    wp_arena_free(a);
    wp_arena_free(b);
    free(line);
    return 0;
}
