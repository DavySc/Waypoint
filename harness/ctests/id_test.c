/* Checks of WO-1.15 (core/src/id.h) against harness/vectors id.tsv. */
// covers: 0.3, 1.2, 2.1, 2.5a
#include "id.h"
#include "vec.h"

static const char *kind_name(wp_kind k)
{
    switch (k) {
    case WP_KIND_TASK:
        return "task";
    case WP_KIND_STEP:
        return "step";
    case WP_KIND_SEGMENT:
        return "segment";
    case WP_KIND_RUN:
        return "run";
    case WP_KIND_SETTINGS:
        return "settings";
    case WP_KIND_DEVICE:
        return "device";
    case WP_KIND_OTHER:
        return "other";
    }
    return "?";
}

int main(int argc, char **argv)
{
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "id.tsv"));
    while (vec_next(&v)) {
        const char *kind = vec_str(&v, 0);
        size_t len;
        if (strcmp(kind, "gen") == 0) {
            uint8_t *b = vec_bytes(&v, 2, &len);
            if (len != 8)
                vec_die("%s:%ld: need 8 bytes", v.path, v.number);
            char out[18];
            memset(out, 'x', sizeof out);
            wp_id_generate(vec_str(&v, 1)[0], b, out);
            vec_check(out[17] == '\0' && strcmp(out, vec_str(&v, 3)) == 0, &v, "0.3",
                      "generated %.17s, want %s", out, vec_str(&v, 3));
            free(b);
        } else if (strcmp(kind, "install") == 0) {
            uint8_t *b = vec_bytes(&v, 1, &len);
            if (len != 8)
                vec_die("%s:%ld: need 8 bytes", v.path, v.number);
            char out[17];
            memset(out, 'x', sizeof out);
            wp_id_generate_install(b, out);
            vec_check(out[16] == '\0' && strcmp(out, vec_str(&v, 2)) == 0, &v, "1.2",
                      "generated %.16s, want %s", out, vec_str(&v, 2));
            free(b);
        } else if (strcmp(kind, "kind") == 0) {
            uint8_t *id = vec_bytes(&v, 1, &len);
            const char *got = kind_name(wp_id_kind(id, len));
            vec_check(strcmp(got, vec_str(&v, 2)) == 0, &v, "2.1", "kind %s, want %s", got,
                      vec_str(&v, 2));
            free(id);
        } else if (strcmp(kind, "hex16") == 0) {
            uint8_t *s = vec_bytes(&v, 1, &len);
            bool want = vec_int(&v, 2) == 1;
            vec_check(wp_id_is_hex16(s, len) == want, &v, "1.2", "hex16 gave %d", !want);
            free(s);
        } else {
            vec_die("%s:%ld: unknown vector kind %s", v.path, v.number, kind);
        }
    }
    return vec_done("id");
}
