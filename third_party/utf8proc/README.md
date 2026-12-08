# utf8proc 2.9.0

Pinned Unicode library of the core (`spec/STACK.md`): NFC and the simple
lowercase mapping for the title key (SPEC 8.1). Unicode version 15.1.0,
the same as Python 3.13's `unicodedata`, which the reference model uses.

Copied unchanged from https://github.com/JuliaStrings/utf8proc, tag
`v2.9.0`: `utf8proc.c`, `utf8proc.h`, `utf8proc_data.c`, `LICENSE.md`
(MIT). Built without the project's warning flags; never edited here.

utf8proc has no White_Space property (only the bidi class "WS", a
different set), so SPEC 0.5 uses the table in `core/src/unicode.c`.
