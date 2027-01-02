/*
  +----------------------------------------------------------------------+
  | Copyright (c) 2026, Ilia Alshanetsky                                 |
  | Copyright (c) 2026, Advanced Internet Designs Inc.                   |
  +----------------------------------------------------------------------+
  | This source file is subject to the BSD 3-Clause license that is      |
  | bundled with this package in the file LICENSE.                       |
  +----------------------------------------------------------------------+
  | Author: Ilia Alshanetsky <ilia@ilia.ws>                              |
  +----------------------------------------------------------------------+
*/

/* Include through php_fastjson.h for the required PHP and yyjson types. */

#ifndef PHP_FASTJSON_INTERNAL_H
#define PHP_FASTJSON_INTERNAL_H

#include "php_streams.h"
#include "zend_bitset.h"
#include "fastjson_alloc.h"

static zend_always_inline bool fastjson_depth_fits_int(zend_long depth)
{
#ifdef ZEND_IN_RANGE_OF
    return ZEND_IN_RANGE_OF(depth, int);
#else
    return !ZEND_LONG_EXCEEDS_INT(depth);
#endif
}

typedef enum {
    FJ_STRING_SIZE_OK = 0,
    FJ_STRING_SIZE_INVALID_UTF8,
    FJ_STRING_SIZE_TOO_LARGE,
    FJ_STRING_SIZE_OOM,
} fj_string_size_status;

/* Grow as fastjson_output_reserve() does, but let a string writer unwind on a
 * deferred memory-limit error instead of jumping to the hard limit. */
static zend_always_inline bool fastjson_string_reserve(smart_str *buf, size_t add)
{
    if (buf->s != NULL && ZSTR_LEN(buf->s) + add >= buf->a) {
        add = fastjson_output_step(buf, add);
    }
#ifdef ZEND_HAS_OOM
    return !fastjson_oom_pending()
        && smart_str_falloc(buf, add, 0, true) != (size_t)-1;
#else
    smart_str_alloc(buf, add, 0);
    return true;
#endif
}

/* Append one large JSON string to `buf` with exact capacity. On OK the
 * smart-string length is advanced; other statuses leave it unchanged. */
fj_string_size_status fastjson_write_large_json_string(
    smart_str *buf, const char *s, size_t len, yyjson_write_flag flags);

/* Reserve add bytes past the output's length, as smart_str_alloc() does, in
 * larger steps once the output is over 2 MiB. The buffer must exist. */
static zend_always_inline void fastjson_output_reserve(smart_str *buf, size_t add)
{
    if (UNEXPECTED(ZSTR_LEN(buf->s) + add >= buf->a)) {
        fastjson_output_grow(buf, add);
    }
}

/* Source bytes the chunked string writer escapes per step, at most. */
#define FASTJSON_STRING_CHUNK 2048

/* Append one JSON string of any length with the JSON_HEX_* escapes in
 * php_flags, under the same status contract. Callers check
 * fastjson_hex_escape_needed() first, so other strings keep the plain
 * writers. */
fj_string_size_status fastjson_write_hex_json_string(
    smart_str *buf, const char *s, size_t len, yyjson_write_flag flags,
    zend_long php_flags);

/* Finish such a string whose opening quote and first pos bytes, which need no
 * escapes, are already in the buffer at start_pos. Sets the smart-string
 * length to start_pos on failure. */
fj_string_size_status fastjson_write_hex_json_string_tail(
    smart_str *buf, const char *s, size_t len, size_t pos, size_t start_pos,
    yyjson_write_flag flags, zend_long php_flags);

#define FASTJSON_HAS_UTF8_HANDLING_FLAG(flags) \
    (((flags) & (FASTJSON_INVALID_UTF8_IGNORE \
                 | FASTJSON_INVALID_UTF8_SUBSTITUTE)) != 0)

/* Strings from 8 KiB take the sized writer when their 6x reserve would
 * grow the buffer. Below 8 MiB it copies clean ASCII at its exact size,
 * writes a string whose escapes sit in the last eighth as a copied prefix
 * plus a 6x tail, and writes any other string in 2 KiB chunks, which
 * reserve the input length plus 12 KiB instead of 6x (a 137 KiB PHP
 * source string peaked at 828 KiB under the 6x reserve). From 8 MiB it
 * copies clean ASCII in one fused scan and measures the exact output of
 * anything else first. Shorter strings, and reserves that
 * already fit, keep the one-pass writers, which are faster and whose
 * headroom costs at most 48 KiB. From 256 KiB the sized writer is always
 * used: it measured -35%/-31% on x86_64 and +8% on aarch64 versus 6x at
 * that size; re-measure both before moving it. */
#define FASTJSON_EXACT_STRING_THRESHOLD (8 * 1024)
#define FASTJSON_EXACT_STRING_ALWAYS (256 * 1024)

/* Bytes to reserve for fastjson_write_string_rest(). */
#define FASTJSON_STRING_REST_SIZE(len) ((len) * 6 + 16)

static zend_always_inline bool fastjson_string_wants_sized_writer(
    const smart_str *buf, size_t len)
{
    if (len < FASTJSON_EXACT_STRING_THRESHOLD) {
        return false;
    }
    if (len >= FASTJSON_EXACT_STRING_ALWAYS) {
        return true;
    }
    size_t used = buf->s ? ZSTR_LEN(buf->s) : 0;
    /* smart_str_alloc() grows once used + add reaches a, so equal is short. */
    return buf->a < used
        || buf->a - used <= 1 + FASTJSON_STRING_REST_SIZE(len);
}
/* Non-ASCII preflight measured +75%/+160% on x86_64/aarch64 at 1 MiB.
 * Delay it until the 6x reservation reaches 48 MiB against a 128M memory_limit.
 * Clean ASCII bypasses preflight via the fused scan-and-copy path. */
#define FASTJSON_EXACT_NONASCII_THRESHOLD (8 * 1024 * 1024)
#define FASTJSON_ENCODE_HEX_MASK (FASTJSON_ENCODE_HEX_TAG \
    | FASTJSON_ENCODE_HEX_AMP | FASTJSON_ENCODE_HEX_APOS \
    | FASTJSON_ENCODE_HEX_QUOT)
/* yyjson_write_number requires at least 21 bytes for integers, 40 for reals. */
#define FASTJSON_NUM_INT_WORST 24
#define FASTJSON_NUM_REAL_WORST 40

/* Initial smart_str request stays within Zend MM's 256-byte small slot
 * (SMART_STR_START_LEN = 256 - 24 - 1 = 231 B); 256 would jump directly to a 4 KiB page. */
#define FASTJSON_SMART_STR_INIT_CAP 224

/* Give back the whole 4 KiB pages of finished output s that its length does
 * not reach; held is the size its buffer was allocated with. Past its first
 * 256-byte slot a smart_str grows by whole pages, and its last reservation can
 * leave pages unused. A result keeps at least one page rather than moving into
 * a smaller slot, which would cost a copy. Sizes count ZEND_MM_OVERHEAD, the
 * header a debug build adds to each block, as smart_str does. Buffers over
 * 2 MiB go through fastjson_trim_huge_output(), which never raises peak memory
 * or needs memory past memory_limit. */
static zend_always_inline zend_string *fastjson_trim_output(zend_string *s, size_t held)
{
    if (held + ZEND_MM_OVERHEAD <= ZEND_MM_MAX_SMALL_SIZE) {
        return s;
    }
    size_t need = ZEND_MM_ALIGNED_SIZE_EX(
        _ZSTR_STRUCT_SIZE(ZSTR_LEN(s)) + ZEND_MM_OVERHEAD, ZEND_MM_PAGE_SIZE)
        - ZEND_MM_OVERHEAD;
    if (need >= held) {
        return s;
    }
    if (UNEXPECTED(held + ZEND_MM_OVERHEAD > ZEND_MM_MAX_LARGE_SIZE)) {
        return fastjson_trim_huge_output(s, need);
    }
    return (zend_string *) erealloc(s, need);
}

/* Terminate finished output and trim it as fastjson_trim_output() does. */
static zend_always_inline zend_string *fastjson_finish_output(smart_str *buf)
{
    smart_str_0(buf);
    return fastjson_trim_output(buf->s, _ZSTR_STRUCT_SIZE(buf->a));
}

/* Start a new line of pretty output: an optional ',' after the previous item,
 * '\n', the indentation, and the closing bracket unless close is 0. Levels up
 * to 11 copy a fixed 16 or 48 bytes, which costs less than the exact length. */
static zend_always_inline void fastjson_append_line(
    smart_str *buf, bool comma, int level, char close)
{
    static const char nl_spaces[] =
        "\n                                               ";
    if (EXPECTED(level <= 11)) {
        fastjson_output_reserve(buf, 1 + 48);
        size_t len = ZSTR_LEN(buf->s);
        char *p = ZSTR_VAL(buf->s) + len;
        size_t line = (size_t)comma + 1 + (size_t)level * 4;
        *p = ',';
        if (level <= 3) {
            memcpy(p + comma, nl_spaces, 16);
        } else {
            memcpy(p + comma, nl_spaces, 48);
        }
        if (close != 0) {
            p[line++] = close;
        }
        ZSTR_LEN(buf->s) = len + line;
        return;
    }
    if (EXPECTED((size_t)level <= (ZSTR_MAX_LEN - 3) / 4)) {
        size_t spaces = (size_t)level * 4;
        fastjson_output_reserve(buf, spaces + 3);
        char *p = ZSTR_VAL(buf->s) + ZSTR_LEN(buf->s);
        if (comma) {
            *p++ = ',';
        }
        *p++ = '\n';
        memset(p, ' ', spaces);
        p += spaces;
        if (close != 0) {
            *p++ = close;
        }
        ZSTR_LEN(buf->s) = (size_t)(p - ZSTR_VAL(buf->s));
        return;
    }
    if (comma) {
        smart_str_appendc(buf, ',');
    }
    smart_str_appendc(buf, '\n');
    for (int i = 0; i < level; i++) {
        smart_str_appendl(buf, "    ", 4);
    }
    if (close != 0) {
        smart_str_appendc(buf, close);
    }
}

typedef enum {
    FJ_SPLICE_OK = 0,
    FJ_SPLICE_SETTABLE_FAIL,
    FJ_SPLICE_WRITE_FAIL,
    FJ_SPLICE_DEPTH_FAIL,
    FJ_SPLICE_TOO_LARGE,
    FJ_SPLICE_INF_OR_NAN,
    FJ_SPLICE_INVALID_UTF8,
    FJ_SPLICE_AMBIGUOUS,
} fj_splice_status;

typedef struct {
    const char *str;
    size_t len;
} fj_ptr_seg;

#define FASTJSON_POINTER_INLINE_SEGS    16
#define FASTJSON_POINTER_INLINE_STORAGE 256

typedef struct {
    fj_ptr_seg *segs;
    char *storage;
    size_t nsegs;
    fj_ptr_seg inline_segs[FASTJSON_POINTER_INLINE_SEGS];
    char inline_storage[FASTJSON_POINTER_INLINE_STORAGE];
} fastjson_pointer_plan;

typedef struct {
    char *owned_str;
    zend_string *encoded;
    yyjson_val stack_val;
    const yyjson_val *repl;
} fastjson_pointer_repl;

bool fastjson_pointer_build_replacement(zval *value, zend_long value_flags,
                                        zend_long depth,
                                        fastjson_pointer_repl *out,
                                        fastjson_error_state *error_state);

/* Count RFC 6901 segments in a pointer ("" -> 0, "/a" -> 1, "/a/b" -> 2).
 * The replacement in a non-root set nests under this many path containers,
 * so the caller subtracts it from the value's depth budget. */
size_t fastjson_pointer_count_segments(const char *ptr, size_t len);

bool fastjson_pointer_plan_init(yyjson_val *root, const char *pointer,
                                size_t pointer_len, size_t depth_limit,
                                fastjson_pointer_plan *plan,
                                fj_splice_status *status);
void fastjson_pointer_plan_destroy(fastjson_pointer_plan *plan);

zend_string *fastjson_imut_pointer_set_write(yyjson_val *root,
                                             const fastjson_pointer_plan *plan,
                                             const fastjson_pointer_repl *replacement,
                                             zend_long flags,
                                             size_t depth_limit,
                                             size_t hint_len,
                                             size_t *held,
                                             fj_splice_status *status);

#if defined(__SSE2__)
# include <emmintrin.h>
#elif defined(__aarch64__) && (defined(__ARM_NEON) || defined(__ARM_NEON__))
# include <arm_neon.h>
#endif

extern const uint8_t fastjson_str_esc_tbl[256];
extern const char fastjson_digit_pairs[201];

/* fastjson_str_esc_tbl bits of the bytes the string writers escape. */
static zend_always_inline uint8_t fastjson_esc_mask(yyjson_write_flag yflags,
                                                    zend_long php_flags)
{
    return (uint8_t)(1u | ((unsigned int)php_flags << 2)
        | ((yflags & YYJSON_WRITE_ESCAPE_SLASHES) ? 2u : 0u));
}

/* Copy clean printable ASCII (no control, '"', '\\', >=0x80, or '/' when
 * escape_slashes is set) from s[0..len) into dst[0..len), returning the index
 * of the first byte needing escape (or len if all clean). With hex, a constant
 * at each call, the '<', '>', '&', and '\'' that php_flags escapes also need
 * one. */
static zend_always_inline size_t fastjson_copy_clean_ascii_ex(
    char *dst, const char *s, size_t len, bool escape_slashes, bool hex,
    zend_long php_flags)
{
    size_t i = 0;
#if defined(__SSE2__) || (defined(__aarch64__) \
        && (defined(__ARM_NEON) || defined(__ARM_NEON__)))
    /* An inactive flag compares with 0xFF, which stops the copy anyway. */
    const char c_lt = php_flags & FASTJSON_ENCODE_HEX_TAG ? '<' : '\xff';
    const char c_gt = php_flags & FASTJSON_ENCODE_HEX_TAG ? '>' : '\xff';
    const char c_amp = php_flags & FASTJSON_ENCODE_HEX_AMP ? '&' : '\xff';
    const char c_apos = php_flags & FASTJSON_ENCODE_HEX_APOS ? '\'' : '\xff';
#endif
#if defined(__SSE2__)
    if (len >= 16) {
        const __m128i v_min = _mm_set1_epi8(0x20);
        const __m128i v_quot = _mm_set1_epi8('"');
        const __m128i v_bsl = _mm_set1_epi8('\\');
        const __m128i v_fsl = _mm_set1_epi8('/');
        for (; i + 16 <= len; i += 16) {
            __m128i v = _mm_loadu_si128((const __m128i *)(s + i));
            /* Signed < 0x20 catches both [0x00..0x1F] and [0x80..0xFF]. */
            __m128i bad = _mm_cmplt_epi8(v, v_min);
            bad = _mm_or_si128(bad, _mm_cmpeq_epi8(v, v_quot));
            bad = _mm_or_si128(bad, _mm_cmpeq_epi8(v, v_bsl));
            if (escape_slashes) {
                bad = _mm_or_si128(bad, _mm_cmpeq_epi8(v, v_fsl));
            }
            if (hex) {
                bad = _mm_or_si128(bad, _mm_cmpeq_epi8(v, _mm_set1_epi8(c_lt)));
                bad = _mm_or_si128(bad, _mm_cmpeq_epi8(v, _mm_set1_epi8(c_gt)));
                bad = _mm_or_si128(bad, _mm_cmpeq_epi8(v, _mm_set1_epi8(c_amp)));
                bad = _mm_or_si128(bad, _mm_cmpeq_epi8(v, _mm_set1_epi8(c_apos)));
            }
            int mask = _mm_movemask_epi8(bad);
            if (UNEXPECTED(mask != 0)) {
                size_t clean = (size_t)zend_ulong_ntz((zend_ulong)(unsigned int)mask);
                for (size_t k = 0; k < clean; k++) {
                    dst[i + k] = s[i + k];
                }
                return i + clean;
            }
            _mm_storeu_si128((__m128i *)(dst + i), v);
        }
    }
    /* A narrow load covers eight clean bytes without reading a full vector. */
    if (len - i >= 8) {
        const __m128i v = _mm_loadl_epi64((const __m128i *)(s + i));
        __m128i bad = _mm_cmplt_epi8(v, _mm_set1_epi8(0x20));
        bad = _mm_or_si128(bad, _mm_cmpeq_epi8(v, _mm_set1_epi8('"')));
        bad = _mm_or_si128(bad, _mm_cmpeq_epi8(v, _mm_set1_epi8('\\')));
        if (escape_slashes) {
            bad = _mm_or_si128(bad, _mm_cmpeq_epi8(v, _mm_set1_epi8('/')));
        }
        if (hex) {
            bad = _mm_or_si128(bad, _mm_cmpeq_epi8(v, _mm_set1_epi8(c_lt)));
            bad = _mm_or_si128(bad, _mm_cmpeq_epi8(v, _mm_set1_epi8(c_gt)));
            bad = _mm_or_si128(bad, _mm_cmpeq_epi8(v, _mm_set1_epi8(c_amp)));
            bad = _mm_or_si128(bad, _mm_cmpeq_epi8(v, _mm_set1_epi8(c_apos)));
        }
        if (EXPECTED((_mm_movemask_epi8(bad) & 0xff) == 0)) {
            _mm_storel_epi64((__m128i *)(dst + i), v);
            i += 8;
        }
    }
#elif defined(__aarch64__) && (defined(__ARM_NEON) || defined(__ARM_NEON__))
    if (len >= 16) {
        const uint8x16_t v_sub = vdupq_n_u8(0x20);
        const uint8x16_t v_lim = vdupq_n_u8(0x5F);
        const uint8x16_t v_quot = vdupq_n_u8('"');
        const uint8x16_t v_bsl = vdupq_n_u8('\\');
        const uint8x16_t v_fsl = vdupq_n_u8('/');
        for (; i + 16 <= len; i += 16) {
            uint8x16_t v = vld1q_u8((const uint8_t *)(s + i));
            /* Unsigned (v - 0x20) > 0x5F catches both <0x20 and >=0x80. */
            uint8x16_t bad = vcgtq_u8(vsubq_u8(v, v_sub), v_lim);
            bad = vorrq_u8(bad, vceqq_u8(v, v_quot));
            bad = vorrq_u8(bad, vceqq_u8(v, v_bsl));
            if (escape_slashes) {
                bad = vorrq_u8(bad, vceqq_u8(v, v_fsl));
            }
            if (hex) {
                bad = vorrq_u8(bad, vceqq_u8(v, vdupq_n_u8((uint8_t)c_lt)));
                bad = vorrq_u8(bad, vceqq_u8(v, vdupq_n_u8((uint8_t)c_gt)));
                bad = vorrq_u8(bad, vceqq_u8(v, vdupq_n_u8((uint8_t)c_amp)));
                bad = vorrq_u8(bad, vceqq_u8(v, vdupq_n_u8((uint8_t)c_apos)));
            }
            if (UNEXPECTED(vmaxvq_u8(bad) != 0)) {
                break;
            }
            vst1q_u8((uint8_t *)(dst + i), v);
        }
    }
#endif
    uint8_t esc_mask = fastjson_esc_mask(
        escape_slashes ? YYJSON_WRITE_ESCAPE_SLASHES : 0, hex ? php_flags : 0);
    for (; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (UNEXPECTED((fastjson_str_esc_tbl[c] & esc_mask) != 0)) {
            return i;
        }
        dst[i] = (char)c;
    }
    return len;
}

static zend_always_inline size_t fastjson_copy_clean_ascii(
    char *dst, const char *s, size_t len, bool escape_slashes)
{
    return fastjson_copy_clean_ascii_ex(dst, s, len, escape_slashes, false, 0);
}

/* The same copy for calls with JSON_HEX_* flags, out of line. */
size_t fastjson_copy_clean_ascii_hex(char *dst, const char *s, size_t len,
                                     bool escape_slashes, zend_long php_flags);

/* Copy the leading bytes of s that these flags write as they are. */
static zend_always_inline size_t fastjson_copy_unescaped(
    char *dst, const char *s, size_t len, yyjson_write_flag yflags,
    zend_long php_flags)
{
    bool escape_slashes = (yflags & YYJSON_WRITE_ESCAPE_SLASHES) != 0;
    if (UNEXPECTED((php_flags & FASTJSON_ENCODE_HEX_MASK) != 0)) {
        return fastjson_copy_clean_ascii_hex(dst, s, len, escape_slashes,
                                             php_flags);
    }
    return fastjson_copy_clean_ascii(dst, s, len, escape_slashes);
}

/* yyjson_write_string_to_buf() for the rest of a string: cur follows a byte of
 * that string, where the opening quote lands and is then replaced. */
static zend_always_inline char *fastjson_continue_string(
    char *cur, const char *s, size_t len, yyjson_write_flag flags)
{
    char *at = cur - 1;
    char saved = *at;
    cur = yyjson_write_string_to_buf(at, s, len, flags);
    *at = saved;
    return cur;
}

#if defined(__SSE2__)
char *fastjson_write_ascii_escapes(char *cur, const char *s, size_t len,
                                   yyjson_write_flag flags);
#endif

/* Write the len > 0 bytes from s on and a closing quote at cur, where a copy
 * stopped at s[0], with the escapes flags ask for but no JSON_HEX_* ones.
 * Returns the end, or NULL on malformed UTF-8. */
static zend_always_inline char *fastjson_write_string_rest(
    char *cur, const char *s, size_t len, yyjson_write_flag flags)
{
#if defined(__SSE2__)
    /* yyjson's vector scan covers text that starts with other characters. */
    if ((unsigned char)*s < 0x80) {
        return fastjson_write_ascii_escapes(cur, s, len, flags);
    }
#endif
    return fastjson_continue_string(cur, s, len, flags);
}

/* Reports whether the JSON_HEX_* bits in flags would rewrite the encoded form
 * of s: '<' or '>' for TAG, '&' for AMP, '\'' for APOS, '"' for QUOT. The
 * writer emits these bytes, and the \" pair, only for these source bytes. */
bool fastjson_hex_escape_needed(const char *s, size_t len, zend_long flags);

/* The same report for the len > 0 bytes from s on, where a copy stopped at
 * s[0]. That byte is often the one to rewrite, which saves the scan. */
static zend_always_inline bool fastjson_hex_tail_needed(
    const char *s, size_t len, zend_long flags)
{
    return (flags & FASTJSON_ENCODE_HEX_MASK) != 0
        && ((fastjson_str_esc_tbl[(unsigned char)s[0]]
                & ((unsigned int)flags << 2)) != 0
            || fastjson_hex_escape_needed(s, len, flags));
}

/* Finish a pre-copied opening quote and clean prefix of pos bytes. The
 * caller has reserved at least len + 2 bytes at start_pos and pos < len.
 * On failure reset to start_pos so the caller can apply its own error policy. */
static zend_always_inline fj_string_size_status fastjson_write_escaped_string_tail(
    smart_str *buf, const char *s, size_t len, size_t pos, size_t start_pos,
    yyjson_write_flag flags, zend_long php_flags)
{
    size_t tail_len = len - pos;
    if (UNEXPECTED(fastjson_hex_tail_needed(s + pos, tail_len, php_flags))) {
        return fastjson_write_hex_json_string_tail(
            buf, s, len, pos, start_pos, flags, php_flags);
    }
    if (UNEXPECTED(tail_len > (ZSTR_MAX_LEN - 16) / 6)) {
        ZSTR_LEN(buf->s) = start_pos;
        return FJ_STRING_SIZE_TOO_LARGE;
    }
    /* Include the prefix in the live length so buffer growth preserves it. */
    size_t prefix_end = start_pos + 1 + pos;
    size_t reserve = FASTJSON_STRING_REST_SIZE(tail_len);
    if (UNEXPECTED(reserve > ZSTR_MAX_LEN - prefix_end)) {
        ZSTR_LEN(buf->s) = start_pos;
        return FJ_STRING_SIZE_TOO_LARGE;
    }
    ZSTR_LEN(buf->s) = prefix_end;
    if (UNEXPECTED(!fastjson_string_reserve(buf, reserve))) {
        ZSTR_LEN(buf->s) = start_pos;
        return FJ_STRING_SIZE_OOM;
    }
    char *end = fastjson_write_string_rest(
        ZSTR_VAL(buf->s) + prefix_end, s + pos, tail_len, flags);
    if (UNEXPECTED(end == NULL)) {
        ZSTR_LEN(buf->s) = start_pos;
        return FJ_STRING_SIZE_INVALID_UTF8;
    }
    ZSTR_LEN(buf->s) = (size_t)(end - ZSTR_VAL(buf->s));
    return FJ_STRING_SIZE_OK;
}

/* Out-of-line decimal writer for uint64_t >= 10000 (defined in fastjson.c). */
char *fastjson_write_u64_large(char *dst, uint64_t u);

/* Signed 64-bit decimal writer using division-free reciprocal multiply and a
 * 2-digit table. Caller must ensure >= 24 writable bytes at dst. */
static zend_always_inline char *fastjson_write_i64(char *dst, int64_t val)
{
    uint64_t u;
    if (val < 0) {
        *dst++ = '-';
        u = (uint64_t)(-(val + 1)) + 1u;
    } else {
        u = (uint64_t)val;
    }
    if (EXPECTED(u < 100u)) {
        uint32_t lz = u < 10u;
        memcpy(dst, &fastjson_digit_pairs[u * 2u + lz], 2);
        return dst + 2u - lz;
    }
    if (EXPECTED(u < 10000u)) {
        uint32_t v = (uint32_t)u;
        uint32_t aa = (v * 5243u) >> 19;
        uint32_t bb = v - aa * 100u;
        uint32_t lz = aa < 10u;
        memcpy(dst, &fastjson_digit_pairs[aa * 2u + lz], 2);
        dst += 2u - lz;
        memcpy(dst, &fastjson_digit_pairs[bb * 2u], 2);
        return dst + 2;
    }
    return fastjson_write_u64_large(dst, u);
}

/* Persistent per-thread decode key cache cleanup hooks (fastjson_decode.c). */
void fastjson_key_cache_rinit(void);
void fastjson_key_cache_rshutdown(void);
void fastjson_key_cache_destroy(void *cache);

/* Shared PHP_FUNCTION entry prologue for the decode family, defined in
 * fastjson.c: snapshot the throw-mode error state, then validate $depth
 * exactly as ext/json does. Returns true on success; on $depth failure
 * raises ValueError and returns false, in which case the caller must
 * RETURN_THROWS(). */
bool fastjson_entry_prologue(zend_long flags, zend_long throw_bit,
                             zend_long depth, int depth_argno,
                             bool *throw_mode_out,
                             fastjson_error_state *saved_out);

/* Read a JSON document with a caller-chosen yyjson_alc (used with
 * fastjson_small_alc for short inputs). */
yyjson_doc *fastjson_read_doc_alc(const char *json, size_t json_len,
                                  zend_long flags,
                                  yyjson_read_flag extra_yflags,
                                  const yyjson_alc *alc,
                                  yyjson_read_err *err);

#endif /* PHP_FASTJSON_INTERNAL_H */
