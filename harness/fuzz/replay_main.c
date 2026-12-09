/* H18: the fuzz targets without libFuzzer (gcc, STYLE.md TEST-4): run every file named on the
   command line through LLVMFuzzerTestOneInput once, in an exactly sized buffer.  CI builds it
   with gcc and sanitizers and runs it on the committed corpus, so that a crash found by clang's
   fuzzer and committed to the corpus is also tried by the other compiler. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int main(int argc, char **argv)
{
    int ran = 0;
    for (int i = 1; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb");
        if (!f) {
            fprintf(stderr, "HARNESS ERROR: cannot open %s\n", argv[i]);
            return 2;
        }
        size_t cap = 4096, len = 0;
        uint8_t *buf = malloc(cap);
        size_t n;
        while (buf && (n = fread(buf + len, 1, cap - len, f)) > 0) {
            len += n;
            if (len == cap) {
                uint8_t *grown = realloc(buf, cap * 2);
                if (!grown) {
                    free(buf);
                    buf = NULL;
                    break;
                }
                buf = grown;
                cap *= 2;
            }
        }
        fclose(f);
        if (!buf) {
            fprintf(stderr, "HARNESS ERROR: out of memory reading %s\n", argv[i]);
            return 2;
        }
        uint8_t *exact = malloc(len ? len : 1); /* TEST-3: no slack after the input */
        if (!exact) {
            free(buf);
            return 2;
        }
        for (size_t k = 0; k < len; k++)
            exact[k] = buf[k];
        free(buf);
        LLVMFuzzerTestOneInput(exact, len);
        free(exact);
        ran++;
    }
    if (ran == 0) {
        fprintf(stderr, "HARNESS ERROR: no corpus file given\n"); /* TEST-7 */
        return 2;
    }
    printf("replayed %d inputs\n", ran);
    return 0;
}
