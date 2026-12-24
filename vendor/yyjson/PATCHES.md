# Patches applied to vendored yyjson sources

The bundled yyjson sources at `vendor/yyjson/yyjson.{c,h}` are an
upstream master snapshot, commit
`a20d571a4f209db1be4d6028774cf29ab57d9e34`, with nine local modifications
(P-002 through P-010) documented below. The snapshot is newer than tag
0.13.0 but is not a release: `YYJSON_VERSION_STRING` still reads `0.13.0`.
`vendor/yyjson/VERSION` and `.upstream/yyjson.yml` record the commit. The
upstream `vendor/yyjson/LICENSE`, `vendor/yyjson/README.md`, and
`vendor/yyjson/CHANGELOG.md` are unchanged from that commit.

The patch files under `vendor/yyjson/patches/` are the canonical replayable
series. `scripts/verify-yyjson-patches.sh` downloads the pinned pristine
source (a release tag or a commit archive, from `VERSION`), checks its
archive digest, applies the series in order, and compares the result
byte-for-byte with the vendored sources. Run it after any patch or vendor
update. The prose below records rationale and upgrade caveats.

## Upstream sync: master `a20d571` (from `be9bd74`)

All nine patches carried over without conflict. Eight apply to the new
source unchanged; `0008-validate-without-input-copy.patch` was regenerated
because upstream changed a context line in `yyjson_read_opts()`. No local
patch was retired. Removing the series from the vendored sources gives
upstream's `src/yyjson.{c,h}` byte for byte:

```sh
tmp=$(mktemp -d) && mkdir -p "$tmp/vendor/yyjson"
cp vendor/yyjson/yyjson.[ch] "$tmp/vendor/yyjson/"
for p in $(tac vendor/yyjson/patches/series); do
  (cd "$tmp" && git apply -R "$OLDPWD/vendor/yyjson/patches/$p")
done
base=https://raw.githubusercontent.com/ibireme/yyjson/$(cat vendor/yyjson/VERSION)/src
for f in yyjson.c yyjson.h; do
  curl -fsSL "$base/$f" | cmp - "$tmp/vendor/yyjson/$f"
done
```

Upstream changes in this range that fastjson's paths reach:

- `yyjson_locate_pos()` advances by the continuation bytes present, not by
  the width the lead byte announces (3da9923). The old code skipped ASCII,
  newlines included, after an invalid lead byte, so the line and column of a
  later error were wrong under `ALLOW_INVALID_UNICODE` or in a relaxed
  comment. It did not read out of bounds. Covered by
  `tests/error_pos_invalid_utf8_lead.phpt`.
- `is_truncated_end()` tests for a high surrogate with `0xFC00` (67f1dbd).
  Input ending after a lone low surrogate escape now reports
  `invalid high surrogate in string` at the escape, not
  `unexpected end of data`.
- An unclosed comment before the root value reports
  `UNEXPECTED_END`, not `INVALID_COMMENT` (b7c7a1e), so under
  `FASTJSON_DECODE_RELAXED` only the message changes. The last two are
  covered by `tests/error_truncated_surrogate_comment.phpt`.
- `is_truncated_end()` keeps `MEMORY_ALLOCATION` at the end of input. This
  is reachable only when the allocator returns NULL, where PHP raises the
  `memory_limit` fatal error.

Upstream changes fastjson does not call or compiles out: the document
writers' initial-buffer overflow, which needs a 32-bit `usize` (03b048d,
44596d4; fastjson calls only `yyjson_write_string_to_buf()` and
`yyjson_write_number()`), NULL handling in the pool and dynamic allocators,
`yyjson_mut_obj_add_val()`, `yyjson_ptr_ctx_append()` and
`yyjson_mut_doc_ptr_setx()`, the incremental reader, the `read_num_hex`
error position (needs `ALLOW_EXT_NUMBER`), and the bounds checks under
`YYJSON_DISABLE_UTF8_VALIDATION`.

Verification on x86-64, PHP 8.4, against a build of the be9bd74 tree: 150,000
generated inputs under 6 decode flag sets (900,000 decode calls, 300,000 of
them also validated) differed only in the three behaviors above; no input
changed between accepted and rejected, and decode and validate agreed on every
pair.

## Upstream sync: master `be9bd74` (from `2c9c76a`)

Eight of the nine patches rebased without conflict. P-004 conflicted with
f7005b0 and was re-ported. P-002, P-008 and P-009 were then edited so the
validate reader keeps matching the full reader. No local patch was retired:
none of the upstream changes in this range is equivalent to one of them.

Patch changes:

- P-002: `YYJSON_READ_VALIDATE_ONLY` moved from `1 << 14` to `1 << 15`.
  f7005b0 assigns bit 14 to the new `YYJSON_READ_ALLOW_UNESCAPED_CTRL` and
  adds it to `YYJSON_READ_JSON5`, so on bit 14 a JSON5 read would have run
  the validate-only reader and returned the stub doc. fastjson passes the
  flag by name, so no fastjson source changes.
- P-002 and P-009: the validate reader's `obj_key_begin` skips comments
  and whitespace before the unquoted-key test, as f5932e6 does in
  `read_root_minify` and `read_root_pretty`. Under
  `ALLOW_EXT_WHITESPACE | ALLOW_UNQUOTED_KEY`, the lead byte of U+00A0 is
  also an identifier start. fastjson passes neither flag.
- P-004: f7005b0 rewrote the control-character condition this patch
  replaces. The re-port keeps P-004's rule (`ALLOW_INVALID_UNICODE` does not
  admit control characters) and upstream's: `ALLOW_UNESCAPED_CTRL` admits
  control characters other than LF and CR.
- P-008 and P-009: `read_str_validate` admits the same control characters
  under `ALLOW_UNESCAPED_CTRL`. fastjson never passes that flag.

Upstream changes in this range that fastjson's paths reach:

- `read_num_raw` reports a missing exponent digit at that byte instead of
  one past it (565899a). `fastjson_pointer_set()` reads the target with
  `YYJSON_READ_NUMBER_AS_RAW`, so for `[1e]` it now reports `no digit
  after exponent sign` at offset 3, as `fastjson_decode()` does, instead
  of `unexpected end of data` at offset 4. Covered by
  `tests/pointer_set_exponent_error.phpt`.
- The tree readers widen the container length to 64 bits before shifting
  it into the tag (68b270c). On a 32-bit `usize`, an array of 2^24 or more
  elements, or an object of 2^24 or more members, recorded a truncated
  size. 64-bit builds are unaffected.
- `read_num`'s long-number path ignores a trailing decimal point with the
  trailing zeros (9ee90f9), and `read_num_hex` skips leading zeros. Under
  strict JSON a number cannot end in `.`, and fastjson never passes
  `ALLOW_EXT_NUMBER`.

Verification on x86-64, PHP 8.6, against a build of the 2c9c76a tree:
`fastjson_decode()` and `fastjson_validate()` on 61 inputs under 5 flag
sets (long reals with trailing zeros, bignums, exponent edge cases, control
and invalid UTF-8 bytes, duplicate keys), 40 `fastjson_encode()` calls,
42 pointer calls on malformed numbers and 21 on a document with duplicate
keys, and 4 `fastjson_merge_patch()` calls gave identical results except
for the `fastjson_pointer_set()` positions above.

A standalone ASAN/UBSan harness compared `yyjson_read_opts()` with and
without `YYJSON_READ_VALIDATE_ONLY` on exact-length buffers: every prefix
of each upstream `test/data` file up to 2,048 bytes, 200 prefixes of each
larger one, and generated cases (control bytes inside and after the 16-byte
scan, LF and CR, U+00A0 before an unquoted key after `{` and after `,`,
the number cases above). Over 453,804 checks in 13 flag sets, success, code,
position and message matched, and the input was left unchanged, in every set
except `YYJSON_READ_JSON5`. Its 439 differences are all extended escapes,
which `read_str_validate` does not implement (469 on the 2c9c76a tree; P-008
leaves JSON5 flags out of the parity claim). Removing the P-009
`UNESCAPED_CTRL` branch produced 100 differences under
`ALLOW_UNESCAPED_CTRL`. A plain `YYJSON_READ_JSON5` read returns a real
document, not the validate stub.

Upstream changes in code fastjson does not call or compiles out: the
tree and mutable writers' buffer-growth overflow (a0fca8b) and
caller-buffer alignment (b01620f) fixes, `yyjson_mut_val_imut_copy` size overflow
(68b270c), `yyjson_obj_iter_getn` on an empty object (0cfe478),
`yyjson_mut_obj_replace` (3a9b7da), pointer context after duplicate-key
replacement and JSON Patch error indexes (292fe5c, 565899a; utilities are
compiled out), `yyjson_read_number` error reset, the libc number fallbacks
(`YYJSON_DISABLE_FAST_FP_CONV`, be9bd74), the pool allocator's realloc
(b01620f), and
the overridable `YYJSON_*_ESTIMATED_*_RATIO` macros (99a4fe9).
`write_str()`, `get_enc_table_with_flag()` and `get_hex_table_with_flag()`
keep the signatures P-003 depends on.

## Retired: P-001 lowercase hex table

yyjson 0.13.0 adds `YYJSON_WRITE_LOWERCASE_HEX` and a second hex
table. `fastjson_translate_write_flags()` always sets that flag, so
`\uXXXX` stays lowercase without editing the tables. The old
`0001-lowercase-hex-escapes.patch` is not in the series.

## P-002: `YYJSON_READ_VALIDATE_ONLY`, no-tree validate mode

**File:** `vendor/yyjson/yyjson.c` (new function `read_root_validate`)
+ `vendor/yyjson/yyjson.h` (new flag `YYJSON_READ_VALIDATE_ONLY`)

**Reason.** yyjson's `yyjson_read_opts` always builds a full
`yyjson_doc` tree, even when the caller only wants to know "is this
JSON well-formed?". `fastjson_validate` was paying this cost: peak
memory ≈ 3× input size for a value it immediately discards. ext/json's
`json_validate` is a streaming parser using ~80 bytes of state.

P-002 adds a forked parser entry point `read_root_validate` that
mirrors `read_root_minify`'s state machine but uses an auxiliary stack
(starts at 32 inline frames × 8 bytes = 256 bytes; grows on demand
via the standard alc) for container-type tracking, instead of yyjson's
slot-based parent-offset trick. The val_hdr buffer is eliminated. All
scalar reads (`read_str`, `read_num`, `read_true`, `read_false`,
`read_null`, `read_inf_or_nan`) share a single stack-allocated
`yyjson_val dummy`. They write to it, but we discard the result.

On success, the parser returns a stub `yyjson_doc` (~64 bytes total)
whose `alc` is seeded so `yyjson_doc_free()` frees it. Its `str_pool`
is NULL because validate reads the caller buffer (P-008). Caller MUST
NOT walk the returned doc; it carries no values.

**Effect.**
- Validate memory peak (corpus aggregate, 14.81 MB total input):
  40.85 MB → 14.91 MB (2.7× reduction). Per-file: canada.json
  (2.15 MB input) drops from 7.88 MB to 2.15 MB peak.
- Validate throughput (corpus aggregate): 525 MB/s → 1,312 MB/s
  (2.5× faster). Driven by removal of the val_hdr alloc + realloc
  growth path and reduced write traffic.
- vs ext/json memory: ratio drops from 277.78× to 101.40×. At the
  time the rest was the input copy `yyjson_read_opts` made without
  `YYJSON_READ_INSITU`. P-008 removed that copy.
- The stub doc's `val_read` is the maximum container nesting counted
  while parsing (P-007: the root container counts as 1, a top-level
  scalar leaves it 0). `fastjson_validate` reads that field instead of
  scanning the input a second time. The stub still must not be walked.

**How to apply.** The patch is two-sided (header + impl) and structural
enough that a sed reproducer is impractical. Re-applying after a
yyjson upgrade requires:

1. Add `YYJSON_READ_VALIDATE_ONLY = 1 << 15` to
   `vendor/yyjson/yyjson.h` (after the `YYJSON_READ_JSON5` block). Pick a
   bit no upstream read flag uses; bit 14 became
   `YYJSON_READ_ALLOW_UNESCAPED_CTRL` in be9bd74.
2. Insert the `read_root_validate` function in `vendor/yyjson/yyjson.c`
   above the existing `// MARK: - JSON Reader (Public)` divider.
3. Add the dispatch in `yyjson_read_opts`:
   ```c
   if (has_flg(VALIDATE_ONLY)) {
       doc = read_root_validate(hdr, cur, eof, alc, flg, err);
   } else if (likely(char_is_ctn(*cur))) { ... existing ... }
   ```

The function's structure tracks `read_root_minify` 1:1: labels
(arr_val_begin, arr_val_end, arr_end, obj_*, doc_end, fail_*) match
upstream's, so a side-by-side diff of the two functions is the easiest
re-port.

Two details must follow upstream on a re-port. A closing bracket ends
an empty container only directly after `[` or `{`, and a closed nested
container is an element of its parent, so `[[],]` has a trailing comma.
Upstream tracks this with `ctn_len`; since P-009 the validate reader
uses separate `arr_val_first`/`obj_key_first` states after an opening
bracket instead (see P-009). The trailing-comma scan starts before the
closing bracket (`do { cur--; } while (*cur != ',');`, the 0.13.0
form); starting at the bracket's successor reports the comma after it
in `[[1,],`.

**Caveats.**
- Caller must pass `YYJSON_READ_VALIDATE_ONLY` AND must not walk the
  returned doc. Ungated use of the returned `yyjson_doc *` segfaults.
- `YYJSON_READ_NUMBER_AS_RAW` and `YYJSON_READ_BIGNUM_AS_RAW` are
  honored at the parse level (validation accepts them) but their
  side-effects (writing raw text into the doc) are no-ops.
- Top-level scalars stay inside `read_root_validate` (P-008).
  `read_root_single` writes a NUL into the buffer, which the no-copy
  path cannot do.

**Permanent local patch.** Upstream declined validate-only mode ([ibireme/yyjson#308](https://github.com/ibireme/yyjson/pull/308), closed 2026-10-08): the rework (`~/ai/yyjson` branch `pr-validate-v2`, head 78f3473) made normal parse about 4% slower on large files (otfcc.json, fgo.json) and grew the binary, and the maintainer called it not a common need. P-002, P-008, and P-009 stay local; resubmit only if parse speed and binary size are unchanged.

## P-003: expose `yyjson_write_string_to_buf()` public API

**Files:** `vendor/yyjson/yyjson.h`, `vendor/yyjson/yyjson.c`

**Reason.** fastjson's direct-write encoder walks PHP zvals straight
into a `smart_str` buffer instead of building a `yyjson_mut_doc` first
(one-stage vs two-stage). To do that without losing yyjson's tight
escape-table writer, we need to call `write_str` on raw byte buffers
from outside yyjson. `yyjson_write_number` is already public via the
upstream API, but no equivalent exists for strings.

**Patch.** Adds a thin public wrapper that delegates to the existing
internal `static_inline write_str()`. yyjson's writer logic is
untouched; the patch only changes its surface.

In `yyjson.h`, after `yyjson_mut_write_number`:

```c
yyjson_api char *yyjson_write_string_to_buf(char *cur,
                                            const char *str,
                                            size_t str_len,
                                            yyjson_write_flag flg);
```

In `yyjson.c`, immediately before the `YYJSON_DISABLE_WRITER` end-
of-block `#endif`:

```c
char *yyjson_write_string_to_buf(char *cur, const char *str, size_t str_len,
                                 yyjson_write_flag flg) {
    bool esc = has_flg(ESCAPE_UNICODE);
    bool inv = has_flg(ALLOW_INVALID_UNICODE);
    const char_enc_type *enc_table = get_enc_table_with_flag(flg);
    const u8 *hex_table = get_hex_table_with_flag(flg);
    return (char *)write_str((u8 *)cur, esc, inv,
                             (const u8 *)str, (usize)str_len,
                             enc_table, hex_table);
}
```

Caller's destination buffer must have capacity `>= str_len * 6 + 2`
to fit worst-case `\uXXXX` expansion plus surrounding quotes.

**Re-apply recipe on yyjson upgrade.**

1. Apply the header declaration verbatim after the existing
   `yyjson_mut_write_number` inline wrapper.
2. Apply the implementation verbatim immediately before the
   `#undef has_flg` lines that close the writer block in yyjson.c
   (search for `#endif /* YYJSON_DISABLE_WRITER */`).
3. Confirm `get_enc_table_with_flag()`, `get_hex_table_with_flag()`,
   and `write_str()` still have the signatures shown above.

**Caveats.**
- The wrapper does NOT take an allocator argument. It writes into
  caller-provided memory; if the caller wants growth, that's their
  smart_str / yyjson_alc concern.
- No `YYJSON_WRITE_INF_AND_NAN_AS_NULL` handling (string-only path).
- No pretty-print logic (strings have no indentation context).

## P-004: reject control characters in strings under `ALLOW_INVALID_UNICODE`

**File:** `vendor/yyjson/yyjson.c` (the string reader `read_string`)
**Region:** the `else` branch that handles a non-escape, non-quote byte,
carrying the `"unexpected control character in string"` message (around
line 5549 in the patched be9bd74 snapshot).

**Reason.** ext/json rejects raw control characters (byte `< 0x20`)
inside JSON strings as `JSON_ERROR_CTRL_CHAR`, *regardless* of its
`JSON_INVALID_UTF8_IGNORE` / `SUBSTITUTE` flags — those relax UTF-8
validity only. yyjson conflates the two: `YYJSON_READ_ALLOW_INVALID_UNICODE`
(which fastjson enables for the INVALID_UTF8 flags) also makes yyjson
*accept* raw control chars in strings. The result was `fastjson_decode()`
and `fastjson_validate()` silently accepting `"[\"a\x01b\"]"` under
`JSON_INVALID_UTF8_IGNORE`.

**Permanent local patch.** Upstream declined this change
([ibireme/yyjson#307](https://github.com/ibireme/yyjson/pull/307), closed
2026-10-06): `ALLOW_INVALID_UNICODE` is meant to keep bad bytes and keep
parsing, and raw control bytes count as bad bytes there. Re-apply on every
yyjson upgrade.

Fixing this in the reader (rather than post-parse in fastjson) is the
correct layer: the check fires exactly where a string byte is consumed,
so it covers `fastjson_decode`, `fastjson_file_decode`, `fastjson_validate`,
`fastjson_pointer_*`, and `fastjson_merge_patch` uniformly, and it is
comment-aware for free under `RELAXED` (yyjson's comment parser never
routes comment bytes through the string reader, so a quote or control
char inside a `//`/`/* */` comment is not misread as string content).

**Invalid UTF-8 tolerance is preserved.** High bytes (`>= 0x80`) are
handled on a *separate* path (the non-ASCII branch, message
`"invalid UTF-8 encoding in string"`), which still honors
`ALLOW_INVALID_UNICODE`. Only the control-char branch is made
unconditional.

**This arm is not reached for control characters alone.** The reader has
two string paths: a non-copying `skip_*` path, and a `copy_*` path it
switches to once an escape appears. On the copy path, `copy_utf8` sends a
byte tolerated by `ALLOW_INVALID_UNICODE` to `copy_ascii_stop_1`, which
copies that byte and re-enters `copy_utf8`; the next *ordinary* ASCII byte
then arrives in this arm via `goto copy_escape`. So the branch must test the
control range explicitly and let everything else fall through to upstream's
byte copy. Rejecting unconditionally instead broke any string that carried
both a backslash escape and an invalid UTF-8 byte with more text after it —
`"\/\xFFe"` under `JSON_INVALID_UTF8_IGNORE` was reported as
`"unexpected control character in string"` where ext/json decodes `/e`.
Covered by `tests/decode_invalid_utf8_after_escape.phpt`.

**Patch.** Replace the flag-gated control-char branch:

```c
    } else {
        if (!has_allow(INVALID_UNICODE) &&
            (!has_allow(UNESCAPED_CTRL) || char_is_eol(*src))) {
            return_err(src, "unexpected control character in string");
        }
        if (src >= eof) return_err(src, "unclosed string");
        *dst++ = *src++;
    }
```

with a rejection scoped to the control range, keeping the byte copy:

```c
    } else {
        if (src >= eof) return_err(src, "unclosed string");
        if (unlikely(*src < 0x20) &&
            (!has_allow(UNESCAPED_CTRL) || char_is_eol(*src))) {
            return_err(src, "unexpected control character in string");
        }
        *dst++ = *src++;
    }
```

`YYJSON_READ_ALLOW_UNESCAPED_CTRL` keeps upstream's meaning: control
characters other than LF and CR are copied. fastjson never passes it.

**Verification.**

```sh
make && php -d extension=$(pwd)/modules/fastjson.so -r '
    var_dump(fastjson_decode("[\"a\x01b\"]", true, 512, JSON_INVALID_UTF8_IGNORE));   // NULL
    var_dump(fastjson_validate("[\"a\x01b\"]", 512, JSON_INVALID_UTF8_IGNORE));       // false
    var_dump(fastjson_decode("[\"a\xffb\"]", true, 512, JSON_INVALID_UTF8_IGNORE));   // ["ab"] (utf-8 still tolerated)
    var_dump(fastjson_decode("// x \" y\n[1]", true, 512, FASTJSON_DECODE_RELAXED));  // [1] (comment quote not misread)
'
```

**Re-apply recipe on yyjson upgrade.** Locate the single
`"unexpected control character in string"` return in `read_string`,
drop the `has_allow(INVALID_UNICODE)` gate, move the `eof` check first,
and keep upstream's `UNESCAPED_CTRL` condition as shown. Confirm the
high-byte path still carries its own separate
`"invalid UTF-8 encoding in string"` return (that one keeps the flag
gate).

## P-005: tag strings accepted with invalid UTF-8

**Files:** `vendor/yyjson/yyjson.h`, `vendor/yyjson/yyjson.c`
**Region:** `read_str_opt()` and the reserved value-tag definitions

**Reason.** With `YYJSON_READ_ALLOW_INVALID_UNICODE`, yyjson still identifies
each invalid byte while parsing but discards that information. fastjson then
had to validate every decoded string again to discover which strings needed
`JSON_INVALID_UTF8_IGNORE` or `JSON_INVALID_UTF8_SUBSTITUTE`. Clean tolerant
decodes paid for a redundant scan; malformed strings were scanned once to
detect the fault and again to sanitize it.

**Patch.** Reserve tag bit `1 << 5` as
`YYJSON_RESERVED_INVALID_UNICODE`. `read_str_opt()` records accepted invalid
UTF-8 in an internal high bit of its existing local flag
word, then includes the reserved bit in the final string tag. Reusing that word
avoids the register pressure and strict-read regression caused by a dedicated
per-string boolean. The bit is metadata only: the existing type, subtype,
length, and string bytes are unchanged. yyjson's immutable-to-mutable copy
preserves the full tag, so merge-patch output retains the marker too.

fastjson's sanitizing walkers check this bit. Clean strings go directly to the
Zend value; tagged strings go directly through the sanitizer without a
separate well-formedness scan.

Since ibireme/yyjson#319 every accepted invalid byte is on the copy path:
the no-copy path jumps to `copy_utf8` at the first invalid byte under
`ALLOW_INVALID_UNICODE`, and `copy_utf8` tests the same bytes with the
same `is_utf8_seq*` checks, so it reaches its own invalid-UTF-8 branch for
that byte. Nothing on the copy path jumps back to a `skip_*` label. The
patch therefore sets the internal bit only in `copy_utf8` and tags only
the copy-path string return. The earlier no-copy hunks, which set the bit
before `++src` and tagged the `NOESC` return, would be unreachable on this
snapshot and were dropped.

**Re-apply recipe on yyjson upgrade.**

1. Add `YYJSON_RESERVED_INVALID_UNICODE` to an unused reserved tag bit.
2. Reserve an internal high bit in `read_str_opt()`'s by-value `flg` word; do
   not add another local variable to this register-sensitive loop.
3. Set the internal bit in every branch that accepts invalid UTF-8 under
   `ALLOW_INVALID_UNICODE`. On this snapshot that is only `copy_utf8`; if
   the no-copy path again accepts an invalid byte without switching to
   the copy path, set the bit there too.
4. Write each normal string tag first, then OR the reserved tag bit inside an
   `unlikely(flg & READ_INVALID_UNICODE_SEEN)` branch, on every string
   return that the bit can reach.
5. Confirm immutable/mutable value-copy functions still copy the entire tag.

**Verification.** Run the UTF-8 decode, pointer, merge-patch, and upstream
compatibility PHPTs. Benchmark strict validation with short strings and tolerant
decoding with clean strings plus an invalid byte near the end. Strict parsing
must match the pre-patch path, and tolerant decoding must not retain a redundant
full-string scan.

## P-006: bound the validate reader's depth-stack growth

**File:** `vendor/yyjson/yyjson.c`
**Region:** the `push_ctn` macro inside `read_root_validate` (around line
7241 in the patched tree; introduced by P-002)

**Reason.** P-002's validate-only reader tracks open containers on a heap
stack that starts at 32 inline slots and doubles on demand. The growth did
`new_cap = stack_cap * 2` and then asked the allocator for
`new_cap * sizeof(u64)` with neither conversion checked against
`USIZE_MAX`. On a 32-bit `usize` a `stack_cap` of 2^28 doubles to 2^29 and
the byte size 2^32 wraps to 0: the allocator is asked for a zero-byte
block, may return non-NULL for it, and the push that follows then writes
at the stale 2^28 offset. Reaching that capacity needs a 256 MiB document
nested one level per byte, so the overflow is reachable only on ILP32 and
only with a very large input; the wrap itself is plain 32-bit arithmetic.

Upstream guards the same class of wrap in the value-header growth of
`read_root_minify` with `if ((sizeof(usize) < 8) && (alc_len >= alc_max))
goto fail_alloc;`. P-006 applies the check unconditionally and to both
conversions, since the invariant — never ask the allocator for a size that
does not fit `usize` — does not depend on the word size.

**Patch.** Two guards ahead of the allocator calls, both routing to the
existing `fail_alloc` label (`YYJSON_READ_ERROR_MEMORY_ALLOCATION`):

```c
        usize new_cap, new_bytes; \
        u64 *new_buf; \
        if (unlikely(stack_cap > USIZE_MAX / 2)) goto fail_alloc; \
        new_cap = stack_cap * 2; \
        if (unlikely(new_cap > USIZE_MAX / sizeof(u64))) goto fail_alloc; \
        new_bytes = new_cap * sizeof(u64); \
```

`new_bytes` is used for both the `alc.malloc` and the `alc.realloc`
request. The pre-existing `if (!new_buf) goto fail_alloc;` checks stay, so
no code path reaches the push with a null or unwritten-sized block. Growth
for every capacity that fits is byte-for-byte the same arithmetic as
before, which keeps validation results and the `$depth` semantics
unchanged; `USIZE_MAX / sizeof(u64)` is 2^29 - 1 on ILP32, far above any
capacity a document can reach.

**Re-apply recipe on yyjson upgrade.** Locate `push_ctn` in
`read_root_validate` and add the two guards plus the `new_bytes` local, as
shown. If a future yyjson restructures the validate reader, re-check every
other `alc.realloc`/`alc.malloc` size expression in the file: the same
unguarded `len * sizeof(...)` pattern is the thing to look for.

**Verification.** `tests/validate_stack_growth_ilp32.phpt` builds this
macro for real ILP32 (`-m32`, so `usize` is 4 bytes) against a fake
allocator and a static arena, so the 2^28 case costs a few kilobytes
instead of 256 MiB; `tests/validate_stack_growth_guard.phpt` runs the same
harness at the LP64 boundaries, and `tests/validate_stack_growth_depth.phpt`
covers the growth through `fastjson_validate()`. With the two guards
removed, the ILP32 harness segfaults on the write past the arena and the
LP64 harness reports 8 failed checks.

## P-007: record validate nesting on the stub doc

**File:** `vendor/yyjson/yyjson.c` (`read_root_validate`)

The validate reader already counts open containers. `val_read` on the
stub doc is that maximum (the root container counts as 1). A top-level
scalar also returns the stub, with `val_read` 0 (P-008 keeps scalars in
`read_root_validate`). `fastjson_validate` reads the field instead of
scanning the input again. `push_ctn` itself is unchanged.

## P-008: validate without copying the input

**File:** `vendor/yyjson/yyjson.c`

`YYJSON_READ_VALIDATE_ONLY` reads the caller buffer. Strings go through
`read_str_validate`, which does not write a NUL over the closing quote.
Numbers and `true`/`false`/`null` near `eof` use a stack tail with the
usual 4-byte pad. A number that runs to `eof` is copied too, because
`read_num` looks one byte past the token. The UTF-8 BOM check and the
truncated-UTF-8 check read only bytes that exist. `NaN`/`Inf` literals
use the same padded tail, including a top-level `Inf`/`NaN` under
`YYJSON_READ_ALLOW_INF_AND_NAN`. The stub's `str_pool` is NULL, so
`yyjson_doc_free` does not free the caller's memory. On the release
build, canada.json validate peak dropped from about 2.25 MB to 64 bytes.

Validate reads only `[dat, dat + len)`: no NUL terminator or padding is
needed with the flags fastjson uses (strict, `ALLOW_INVALID_UNICODE`,
`ALLOW_INF_AND_NAN`) and with `ALLOW_COMMENTS`/`ALLOW_TRAILING_COMMAS`/
`ALLOW_BOM`. To keep that true outside the validate reader,
`skip_trivia` bounds each load by `eof`, and the leading-whitespace
skip in `yyjson_read_opts` is bounded for every mode. The other JSON5
flags (`ALLOW_EXT_NUMBER`, `ALLOW_EXT_ESCAPE`, `ALLOW_EXT_WHITESPACE`,
`ALLOW_SINGLE_QUOTED_STR`, `ALLOW_UNQUOTED_KEY`) have readers that write
into or look past the buffer, so validate with any of them goes through
`read_validate_copy`: a padded copy read with `INSITU`, freed before
return. That branch sits in a separate function because with GCC 11
`-O2` an inline flag test in `yyjson_read_opts` cost the inlined state
machine up to 0.8% on numeric documents under callgrind. Validate
results under those flags are not checked against the full reader;
fastjson never passes them.

With the six flags above, results match the full reader: success, error
code, position, message, and container nesting. A prefix harness found
no difference over every prefix of a 12,122-document corpus in 8 flag
combinations (validate on exact-length and NUL-terminated buffers under
ASAN/UBSan), and neither did a 300-second libFuzzer run that aborts on
any difference. `read_str_validate` reproduces
`read_str`'s messages, including the four surrogate-pair messages and
the UTF-8 message, which `read_str` spells "invalid UTF-8 encoding in
string" before the first escape in a string and "invalid utf-8 encoding
in string" after it. It picks the spelling on the error path (a `\`
earlier in the string means an escape came first), so the scan loop
carries no extra state. The validate failure labels use the reader's
`MSG_*` strings. The leading-content check still reports an input that
is only a UTF-8 BOM (under `ALLOW_BOM`) as empty. To re-check after an
upgrade, run every prefix of a corpus through validate and through the
full reader with each flag set and diff the results.

## P-009: faster validate scanning

**File:** `vendor/yyjson/yyjson.c` (`read_root_validate` and the
helpers above it)

**Reason.** After P-008, validate cost 1.27-1.81x the instructions of a
full parse of the same document, although it builds no tree. Every
number ran a token-length prescan, then `read_num` on a stack copy;
strings went through a byte-at-a-time scanner outside the state
machine; whitespace was skipped one byte at a time.

**Change.** Nothing outside `read_root_validate` and its helpers
changes; P-008's no-copy design and 64-byte peak are unchanged.

- Numbers. `read_num`, `read_inf` and `read_nan` read byte k + 1 of a
  token only after byte k matched `[0-9A-Za-z+.-]`. `num_inplace_end` is
  one past the last byte outside that set, found once per document by a
  backward scan. A number starting before it is read in place, since
  that byte stops it inside the buffer. `read_num_fast` accepts the
  strict grammar when the integer digits plus a positive exponent stay
  at most 308. `read_num` accepts the same bytes, ends at the same byte
  and cannot round such a value to infinity, so these skip the float
  conversion. Anything else (errors, `Inf`/`NaN`, a leading `0x`,
  possible overflow) goes to `read_num`. Numbers in the trailing run
  are copied with only the token and the byte after it, not the rest
  of the input. With `NUMBER_AS_RAW` or `BIGNUM_AS_RAW` every number
  takes the copy path, because those flags store a NUL through `pre`.
  Before P-009 the in-place path shared `pre` across numbers, so the
  second raw number wrote a NUL into the caller buffer. fastjson never
  passes those flags to validate.
- Strings. `read_str_validate` is inlined and uses `read_str`'s
  16-byte ASCII unroll, then an 8-byte word test for quote, backslash,
  control and non-ASCII bytes, while 16 bytes remain. UTF-8 uses
  `read_str`'s 4-byte-load loops while 4 bytes remain and the old
  per-byte check near `eof`. Messages, positions and the two UTF-8
  spellings are unchanged.
- Whitespace. Value states test whitespace first, and runs of two
  spaces are skipped as in `read_root_pretty` while 32 bytes remain.
- Structure. The container element count is gone: `arr_val_first` and
  `obj_key_first` follow an opening bracket, so a closing bracket in
  `arr_val_begin`/`obj_key_begin` always follows a comma. Out-of-line
  readers get a copy of `cur` (`v_call`), so `cur` is not forced into
  memory for the whole state machine.

**Effect.** Callgrind instructions for 5 reads, GCC 11 `-O2`:

| File | Parse | Validate before | Validate after | After / parse |
|---|---:|---:|---:|---:|
| twitter | 19,293,433 | 30,064,471 | 17,258,226 | 0.89 |
| twitterescaped | 24,388,580 | 31,217,849 | 19,359,739 | 0.79 |
| canada | 166,851,402 | 270,603,182 | 82,268,242 | 0.49 |
| citm_catalog | 46,485,313 | 83,996,338 | 36,163,503 | 0.78 |
| github_events | 2,025,179 | 2,566,921 | 1,643,311 | 0.81 |
| gsoc-2018 | 65,824,904 | 85,397,224 | 48,903,724 | 0.74 |
| mesh | 62,369,067 | 106,195,116 | 34,327,836 | 0.55 |
| marine_ik | 202,357,072 | 337,512,760 | 116,319,650 | 0.57 |
| random | 24,958,335 | 37,352,489 | 21,607,114 | 0.87 |

`read_root_validate` stays inlined into `yyjson_read_opts`, as before.
The parse paths in the same function moved by -0.67% to +1.72%
(random +1.72%, mesh +1.10%, canada -0.67%) from register allocation
and block layout alone; their source is unchanged. Marking
`read_root_validate` noinline leaves parse within 0.13% of the old
numbers, but validate then costs 4-17% more, and twitter rises to
0.97x parse.

**Verification.** A differential harness compared validate with the full
reader on 1,180,735 inputs: every prefix of the yyjson test corpus and
the small bench files, 279 prefixes and 20 mutants of each large bench
file, random byte mutants, and generated cases (truncated escapes and
surrogates, invalid UTF-8 before and after an escape, control bytes,
numbers and literals at `eof`, bignums, `1e999`, `-Infinity`/`NaN`,
digit runs over 256 bytes, whitespace runs around the 32-byte skip,
strings around the 16-byte skip). Each ran under the 8 combinations of
the six fastjson flags plus `ALLOW_COMMENTS`, `ALLOW_TRAILING_COMMAS`
and `ALLOW_BOM` alone and three RAW-flag combinations, on exact-length
buffers under ASAN/UBSan, and again with junk after `len`; the input
was compared byte for byte afterwards. Success, code, position, message
and nesting matched in all 16,530,290 checks (9,445,880 in the core
combinations). On the P-008 tree the same harness found 3,083 caller
buffer writes under `NUMBER_AS_RAW | ALLOW_INF_AND_NAN`. Four
600-second libFuzzer jobs (about 4.6 million inputs) that abort on any
difference found none.

**Re-apply recipe on yyjson upgrade.** Confirm that `read_num`,
`read_num_raw`, `read_num_hex`, `read_inf` and `read_nan` still read a
byte only after the previous one matched `[0-9A-Za-z+.-]`, that they
write only through `pre` and only under the RAW flags, and that
`read_num` reports infinity only for values of at least 1e308
(`F64_MAX_DEC_EXP`). Re-check `read_str`'s messages and the stop set of
`char_is_ascii_skip`. Then rerun the prefix harness described in P-008
with the RAW flags included.

## P-010: vectorized UTF-8 string scanning and escaping

**File:** `vendor/yyjson/yyjson.c` (new "SIMD String Scan" section after
the UTF-8 validation macros; hooks in `read_str_opt`,
`read_str_validate` and `write_str`)

**Reason.** Non-ASCII strings went through 4-byte-load loops that
checked one code point at a time, and the writer re-validated and
dispatched through its encode table once per code point. On
Neoverse-N1, validating JSON whose strings are CJK or Cyrillic ran at
37-46% of the ASCII rate, and encoding at 54-64%.

**Change.**

- `simd_str_scan()` validates string bytes 16 at a time with the lookup
  algorithm of Keiser and Lemire, "Validating UTF-8 In Less Than One
  Instruction Per Byte" (2021), as used by simdutf and simdjson. It
  stops before the first 16-byte block holding the quote, a backslash,
  a control byte or an optional extra stop byte (`/` when slashes are
  escaped), and before the first block holding an invalid byte, then
  backs up to a code point boundary. The prefix it returns is valid, so
  the scalar code finds every error at the same position with the same
  message, and a scan that starts at an invalid byte reads one block
  before returning, which keeps decoding with ignored or substituted
  invalid bytes linear. SSSE3 is detected once with CPUID on x86-64 and cached with
  relaxed atomic loads and stores, since ZTS threads can run the first
  detection concurrently; NEON is used unconditionally on AArch64. Other targets, and builds with
  `YYJSON_DISABLE_UTF8_VALIDATION` or `YYJSON_DISABLE_SIMD`, compile
  the scan to `return 0`.
- The reader calls it where a string first turns non-ASCII, in the
  no-copy loop, after an escape on the copy path (followed by
  `memmove`, since the destination trails the source by only the bytes
  the escapes saved), and in `read_str_validate`.
- `write_str` is now `write_str_part` with a `resume` flag. Where it
  meets a non-ASCII byte it tail-calls `write_str_tail`, which copies
  the scanned run (`JSON_UNESCAPED_UNICODE`) or escapes it with
  `write_str_esc_run` without checking each code point again, then
  resumes the scalar writer at the following byte. The tail call keeps
  `yyjson_write_string_to_buf` a leaf function on ASCII strings; a
  plain call there cost 4% on ASCII-only encode. In escape mode a run
  that starts with a 4-byte code point skips the scan: sparse emoji in
  ASCII text cost more to scan than to escape. Runs of eight or more
  3-byte code points are escaped four at a time with byte shuffles that
  read the hex nibbles straight from the UTF-8 bytes.

**Effect.** MB/s of UTF-8 input on Neoverse-N1 (`gir`, GCC 13 `-O2`,
PHP 8.4.27 release), 500 KB documents of 3,000-6,000 rows whose `text`
fields hold words of the given script separated by spaces:

| Strings | validate | decode | encode, escaped | encode, `JSON_UNESCAPED_UNICODE` |
|---|---:|---:|---:|---:|
| ASCII | 1,965 → 1,962 | 522 → 517 | 783 → 771 | 786 → 774 |
| CJK | 909 → 1,658 | 559 → 685 | 449 → 463 | 507 → 1,017 |
| Cyrillic | 734 → 1,616 | 481 → 677 | 419 → 471 | 429 → 1,015 |
| ASCII with 1 in 5 words an emoji | 991 → 1,255 | 414 → 439 | 580 → 563 | 607 → 673 |

Encoding 3,000 strings of 20-80 CJK characters without spaces took
1,054 → 857 µs escaped and 909 → 614 µs unescaped. The ASCII encode
cost is about 2.5 extra instructions per string (`perf stat`: +0.46%
instructions, +2% cycles): GCC loads the escape prefix constant from
memory instead of building it in a register.

**Verification.** A differential harness compared every encode, decode
and validate result, error code and message between the patched and
unpatched builds over 120,000 generated strings mixing valid sequences of
every length, ASCII stop bytes, JSON escapes and malformed sequences, on
x86-64 (SSSE3) and Neoverse-N1 (NEON). Outputs were identical; planting
a wrong table entry, a wrong output shuffle or a missing `/` stop byte
made it fail. `tests/simd_utf8_strings.phpt` checks the same paths
against ext/json at every offset around the 16-byte blocks.

**Re-apply recipe on yyjson upgrade.** Re-check that `write_str`'s
callers in `yyjson_write_string_to_buf` still return its result
directly (the tail call depends on it), that the writer's encode tables
still escape only `"`, `\\`, bytes below 0x20 and optionally `/` among
ASCII bytes, and that the reader's string loops still enter their
non-ASCII branch at a code point boundary. Then rerun the differential
harness on both architectures.

## Build-flag dependencies (not vendor patches)

### Compiled-out yyjson features

`config.m4` and `config.w32` define `YYJSON_DISABLE_INCR_READER`,
`YYJSON_DISABLE_FILE`, and `YYJSON_DISABLE_UTILS`. fastjson never calls
`yyjson_incr_*`, the `FILE*`/path readers and writers, or yyjson's JSON
Pointer, JSON Patch, and JSON Merge Patch functions: it reads files
through PHP streams and implements pointer and merge-patch handling
itself. No local patch touches those regions. On upgrade, grep fastjson's
own sources for `yyjson_` calls and confirm none falls inside a
`YYJSON_DISABLE_INCR_READER`, `YYJSON_DISABLE_FILE`, or
`YYJSON_DISABLE_UTILS` block; a call that does fails the build.

These aren't edits to vendored sources, but they depend on a specific
invariant in the upstream code. Re-check on every yyjson upgrade.

### `-Dyyjson_api=` neutralizes `visibility("default")`

**File:** `vendor/yyjson/yyjson.h` (read-only invariant)
**Build site:** `config.m4` FASTJSON_CFLAGS

**Reason.** `-fvisibility=hidden` alone doesn't keep yyjson symbols
out of the .so's dynamic table because upstream defines `yyjson_api`
as `__attribute__((visibility("default")))` per-symbol, overriding
the compiler default. Without the workaround, `nm -D` lists ~49
`yyjson_*` / `unsafe_yyjson_*` symbols.

**Mechanism.** `config.m4` passes `-Dyyjson_api=` so the preprocessor
sees the macro as already defined before `yyjson.h` reaches its
`#ifndef yyjson_api` guard (line 339 of `yyjson.h` in the be9bd74
snapshot, unchanged from 0.13.0). The
visibility-default branch is skipped; symbols inherit
`-fvisibility=hidden`. fastjson is the only caller of yyjson within
the .so, so hidden visibility doesn't affect functionality.

**Re-check on upgrade.**

1. Confirm `yyjson.h` still uses `#ifndef yyjson_api` to guard its
   visibility-default definition. If upstream switches to an
   unconditional `#define`, `-Dyyjson_api=` will trigger a
   redefinition warning and the build flag will need to change (e.g.
   patch the header instead).
2. After building, verify with:
   ```sh
   nm -D --defined-only modules/fastjson.so | grep -v get_module
   ```
   Expected output: empty. Anything else means the override leaked
   again.

**Permanent local patch.** Upstream rejects explicit SIMD by design ([ibireme/yyjson#294](https://github.com/ibireme/yyjson/pull/294), closed 2026-08-02; the README lists "no explicit SIMD"). Don't propose P-010 upstream unless that stance changes; scalar-only improvements remain upstream candidates.
