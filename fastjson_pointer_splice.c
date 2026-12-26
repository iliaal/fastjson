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

/* Splice into immutable-tree output to avoid copying a large base document. */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <ctype.h>
#include <math.h>

#include "php.h"
#include "Zend/zend_smart_str.h"
#include "php_fastjson.h"
#include "fastjson_arginfo.h"
#include "yyjson.h"

#define FJ_IMUT_VAL(v) ((yyjson_val *)(v))

typedef struct fj_splice_ctx {
    smart_str          buf;
    zend_long          flags;
    yyjson_write_flag  yflags;
    bool               pretty;
    bool               hex;
    bool               copy_noesc;
    int                indent;
    const fastjson_pointer_repl *replacement;
    const fj_ptr_seg  *segs;
    size_t             nsegs;
    fj_splice_status   status;
    bool               settable;
} fj_splice_ctx;

static zend_always_inline bool fj_splice_reserve(fj_splice_ctx *ctx, size_t add)
{
    size_t cur = ctx->buf.s ? ZSTR_LEN(ctx->buf.s) : 0;
    if (UNEXPECTED(add > ZSTR_MAX_LEN - cur)) {
        ctx->status = FJ_SPLICE_TOO_LARGE;
        return false;
    }
    smart_str_alloc(&ctx->buf, add, 0);
    return true;
}

static bool fj_splice_stack_ok(fj_splice_ctx *ctx)
{
    if (UNEXPECTED(zend_call_stack_overflowed(EG(stack_limit)))) {
        ctx->status = FJ_SPLICE_DEPTH_FAIL;
        return false;
    }
    return true;
}

static inline void fj_splice_newline_indent(fj_splice_ctx *ctx, int level)
{
    fastjson_append_newline_indent(&ctx->buf, level);
}

static bool fj_splice_string_status(fj_splice_ctx *ctx,
                                    fj_string_size_status status)
{
    if (UNEXPECTED(status != FJ_STRING_SIZE_OK)) {
        ctx->status = status == FJ_STRING_SIZE_TOO_LARGE
            ? FJ_SPLICE_TOO_LARGE : FJ_SPLICE_INVALID_UTF8;
        return false;
    }
    return true;
}

/* Finish a string whose opening quote and first pos bytes, which need no
 * escapes, are already in the buffer at start_pos. */
static bool fj_splice_write_escaped_tail(fj_splice_ctx *ctx, size_t start_pos,
                                         const char *s, size_t len, size_t pos)
{
    size_t tail_len = len - pos;
    if (UNEXPECTED(fastjson_hex_tail_needed(s + pos, tail_len, ctx->flags))) {
        return fj_splice_string_status(ctx, fastjson_write_hex_json_string_tail(
            &ctx->buf, s, len, pos, start_pos, ctx->yflags, ctx->flags));
    }
    if (UNEXPECTED(tail_len > (ZSTR_MAX_LEN - 2 - pos) / 6)) {
        ctx->status = FJ_SPLICE_TOO_LARGE;
        return false;
    }
    /* Advance ZSTR_LEN over opening quote + clean prefix so reallocation preserves them. */
    ZSTR_LEN(ctx->buf.s) = start_pos + 1 + pos;
    if (!fj_splice_reserve(ctx, tail_len * 6 + 2)) {
        ZSTR_LEN(ctx->buf.s) = start_pos;
        return false;
    }
    char *at = ZSTR_VAL(ctx->buf.s) + start_pos + pos;
    char saved = *at;
    char *end = yyjson_write_string_to_buf(at, s + pos, tail_len, ctx->yflags);
    *at = saved;
    if (UNEXPECTED(end == NULL)) {
        ZSTR_LEN(ctx->buf.s) = start_pos;
        ctx->status = FJ_SPLICE_INVALID_UTF8;
        return false;
    }
    ZSTR_LEN(ctx->buf.s) = (size_t)(end - ZSTR_VAL(ctx->buf.s));
    return true;
}

static bool fj_splice_write_string(fj_splice_ctx *ctx, const char *s,
                                   size_t len)
{
    size_t start_pos = ctx->buf.s ? ZSTR_LEN(ctx->buf.s) : 0;
    if (UNEXPECTED(fastjson_string_wants_sized_writer(&ctx->buf, len))) {
        bool hex = ctx->hex && fastjson_hex_escape_needed(s, len, ctx->flags);
        return fj_splice_string_status(ctx, hex
            ? fastjson_write_hex_json_string(&ctx->buf, s, len, ctx->yflags,
                                             ctx->flags)
            : fastjson_write_large_json_string(&ctx->buf, s, len, ctx->yflags));
    }

    if (UNEXPECTED(len > ZSTR_MAX_LEN - 2)) {
        ctx->status = FJ_SPLICE_TOO_LARGE;
        return false;
    }
    if (!fj_splice_reserve(ctx, len + 2)) {
        return false;
    }
    char *cur = ZSTR_VAL(ctx->buf.s) + start_pos;
    cur[0] = '"';
    size_t pos = fastjson_copy_unescaped(cur + 1, s, len, ctx->yflags,
                                         ctx->flags);
    if (EXPECTED(pos == len)) {
        cur[len + 1] = '"';
        ZSTR_LEN(ctx->buf.s) = start_pos + len + 2;
        return true;
    }

    return fj_splice_write_escaped_tail(ctx, start_pos, s, len, pos);
}

/* memcpy() for document strings, most of them short: 4 to 16 bytes take two
 * overlapping fixed-size copies, and fewer a byte loop. */
static zend_always_inline void fj_splice_copy(char *dst, const char *src,
                                              size_t len)
{
    if (len > 16) {
        memcpy(dst, src, len);
    } else if (len >= 8) {
        memcpy(dst, src, 8);
        memcpy(dst + len - 8, src + len - 8, 8);
    } else if (len >= 4) {
        memcpy(dst, src, 4);
        memcpy(dst + len - 4, src + len - 4, 4);
    } else {
        for (size_t i = 0; i < len; i++) {
            dst[i] = src[i];
        }
    }
}

/* Write a document string and the separators around it. A string that needs no
 * escapes shares one reserve with them, unless its length sends it to
 * fj_splice_write_string(). */
static zend_always_inline bool fj_splice_write_doc_string(
    fj_splice_ctx *ctx, const yyjson_val *val, bool comma, bool colon)
{
    const char *s = yyjson_get_str(FJ_IMUT_VAL(val));
    size_t len = yyjson_get_len(FJ_IMUT_VAL(val));
    /* yyjson sets YYJSON_SUBTYPE_NOESC when the parsed source string had zero
     * escapes and clean UTF-8, so it can be copied without another scan. */
    bool copy = ctx->copy_noesc
        && yyjson_get_subtype(FJ_IMUT_VAL(val)) == YYJSON_SUBTYPE_NOESC;
    if (UNEXPECTED(!copy && len >= FASTJSON_EXACT_STRING_THRESHOLD)) {
        if (comma) {
            smart_str_appendc(&ctx->buf, ',');
        }
        if (!fj_splice_write_string(ctx, s, len)) {
            return false;
        }
        if (colon) {
            smart_str_appendc(&ctx->buf, ':');
        }
        return true;
    }
    if (!fj_splice_reserve(ctx, len + 4)) {
        return false;
    }
    char *cur = ZSTR_VAL(ctx->buf.s) + ZSTR_LEN(ctx->buf.s);
    if (comma) {
        *cur++ = ',';
    }
    *cur++ = '"';
    if (copy) {
        fj_splice_copy(cur, s, len);
    } else {
        size_t pos = fastjson_copy_unescaped(cur, s, len, ctx->yflags,
                                             ctx->flags);
        if (UNEXPECTED(pos != len)) {
            if (!fj_splice_write_escaped_tail(ctx,
                    (size_t)(cur - ZSTR_VAL(ctx->buf.s)) - 1, s, len, pos)) {
                return false;
            }
            if (colon) {
                smart_str_appendc(&ctx->buf, ':');
            }
            return true;
        }
    }
    cur += len;
    *cur++ = '"';
    if (colon) {
        *cur++ = ':';
    }
    ZSTR_LEN(ctx->buf.s) = (size_t)(cur - ZSTR_VAL(ctx->buf.s));
    return true;
}

/* Write an untouched member name and the separators around it. */
static bool fj_splice_write_key(fj_splice_ctx *ctx, const yyjson_val *key,
                                bool comma)
{
    if (ctx->pretty) {
        if (comma) {
            smart_str_appendc(&ctx->buf, ',');
            comma = false;
        }
        fj_splice_newline_indent(ctx, ctx->indent);
    }
    if (!fj_splice_write_doc_string(ctx, key, comma, true)) {
        return false;
    }
    if (ctx->pretty) {
        smart_str_appendc(&ctx->buf, ' ');
    }
    return true;
}

/* fastjson_pointer_set() reads the document it walks (any non-empty pointer)
 * with YYJSON_READ_NUMBER_AS_RAW, so its numbers reach fj_splice_write_raw()
 * as written, including ones that overflow a double such as 1e309, which that
 * writer rejects. NaN and Infinity literals fail the read instead, with or
 * without FASTJSON_DECODE_RELAXED. The only NUM value written here is an
 * integer replacement from fastjson_pointer_build_replacement(); other numeric
 * replacements arrive pre-encoded. */
static bool fj_splice_write_int(fj_splice_ctx *ctx, const yyjson_val *val)
{
    yyjson_val *v = FJ_IMUT_VAL(val);
    ZEND_ASSERT(yyjson_is_sint(v));
    if (!fj_splice_reserve(ctx, FASTJSON_NUM_INT_WORST)) {
        return false;
    }
    char *cur = ZSTR_VAL(ctx->buf.s) + ZSTR_LEN(ctx->buf.s);
    char *end = fastjson_write_i64(cur, yyjson_get_sint(v));
    ZSTR_LEN(ctx->buf.s) = (size_t)(end - ZSTR_VAL(ctx->buf.s));
    return true;
}

/* Single-pass check whether a raw number lexeme needs zend_strtod() to rule
 * out a non-finite value. Pure integers never need strtod; plain decimal reals
 * with int_digits <= 308 and int_digits + exp <= 308 are bounded below 10^308. */
#define FJ_RAW_EXP_CAP 100000L

static bool fj_raw_number_may_be_non_finite(const char *raw, size_t len)
{
    size_t i = 0;
    if (i < len && raw[i] == '-') {
        i++;
    }
    size_t mantissa_digits = 0;
    while (i < len && raw[i] == '0') {
        i++;
        mantissa_digits++;
    }
    size_t int_digits = 0;
    bool int_overflow = false;
    while (i < len && raw[i] >= '0' && raw[i] <= '9') {
        i++;
        if (++int_digits > 308) {
            int_overflow = true;
        }
    }
    if (EXPECTED(i == len)) {
        /* Plain integer lexeme with no '.', 'e', or 'E': always finite. */
        return false;
    }
    if (int_overflow) {
        return true;
    }
    mantissa_digits += int_digits;
    bool real = false;
    if (raw[i] == '.') {
        real = true;
        i++;
        while (i < len && raw[i] >= '0' && raw[i] <= '9') {
            i++;
            mantissa_digits++;
        }
    }
    if (mantissa_digits == 0) {
        return true;
    }
    long exp = 0;
    if (i < len && (raw[i] == 'e' || raw[i] == 'E')) {
        real = true;
        i++;
        bool neg = false;
        if (i < len && (raw[i] == '+' || raw[i] == '-')) {
            neg = raw[i] == '-';
            i++;
        }
        if (i == len) {
            return true;
        }
        while (i < len && raw[i] >= '0' && raw[i] <= '9') {
            if (exp < FJ_RAW_EXP_CAP) {
                exp = exp * 10 + (raw[i] - '0');
            }
            i++;
        }
        if (neg) {
            exp = -exp;
        }
    }
    if (i != len) {
        /* Unexpected trailing byte (e.g. non-decimal): check if real marker exists. */
        for (; i < len; i++) {
            if (raw[i] == '.' || raw[i] == 'e' || raw[i] == 'E') {
                return true;
            }
        }
        return real;
    }
    if (!real) {
        return false;
    }
    return (long)int_digits + exp > 308;
}

static bool fj_splice_write_raw(fj_splice_ctx *ctx, const yyjson_val *val)
{
    const char *raw = yyjson_get_raw(FJ_IMUT_VAL(val));
    size_t raw_len = yyjson_get_len(FJ_IMUT_VAL(val));
    if (fj_raw_number_may_be_non_finite(raw, raw_len)
            && !isfinite(zend_strtod(raw, NULL))) {
        ctx->status = FJ_SPLICE_INF_OR_NAN;
        return false;
    }
    if (!fj_splice_reserve(ctx, raw_len)) {
        return false;
    }
    smart_str_appendl(&ctx->buf, raw, raw_len);
    return true;
}

static bool fj_splice_write_full(fj_splice_ctx *ctx, const yyjson_val *val,
                                 bool comma, size_t remaining_depth);
static bool fj_splice_write_array_full(fj_splice_ctx *ctx,
                                       const yyjson_val *arr,
                                       size_t remaining_depth);
static bool fj_splice_write_object_full(fj_splice_ctx *ctx,
                                        const yyjson_val *obj,
                                        size_t remaining_depth);
static bool fj_splice_write_array(fj_splice_ctx *ctx, const yyjson_val *arr,
                                  size_t seg_idx, size_t remaining_depth);
static bool fj_splice_write_object(fj_splice_ctx *ctx, const yyjson_val *obj,
                                   size_t seg_idx, size_t remaining_depth);
static bool fj_splice_write_at(fj_splice_ctx *ctx, const yyjson_val *val,
                               size_t seg_idx, size_t remaining_depth);
static bool fj_splice_build_suffix(fj_splice_ctx *ctx, size_t seg_idx,
                                   size_t remaining_depth);
static bool fj_splice_write_replacement(fj_splice_ctx *ctx,
                                        size_t remaining_depth);

static bool fj_splice_depth_fail(fj_splice_ctx *ctx)
{
    ctx->status = FJ_SPLICE_DEPTH_FAIL;
    return false;
}

/* comma asks for a separator before the value. Compact arrays pass it down so
 * that a short string and its separator are written together. */
static bool fj_splice_write_full(fj_splice_ctx *ctx, const yyjson_val *val,
                                 bool comma, size_t remaining_depth)
{
    if (UNEXPECTED(remaining_depth == 0)) {
        return fj_splice_depth_fail(ctx);
    }
    if (UNEXPECTED(fastjson_oom_pending())) {
        ctx->status = FJ_SPLICE_WRITE_FAIL;
        return false;
    }
    if (yyjson_is_str(FJ_IMUT_VAL(val))) {
        return fj_splice_write_doc_string(ctx, val, comma, false);
    }
    if (comma) {
        smart_str_appendc(&ctx->buf, ',');
    }
    switch (yyjson_get_type(FJ_IMUT_VAL(val))) {
    case YYJSON_TYPE_NULL:
        smart_str_appendl(&ctx->buf, "null", 4);
        return true;
    case YYJSON_TYPE_BOOL:
        if (yyjson_get_bool(FJ_IMUT_VAL(val))) {
            smart_str_appendl(&ctx->buf, "true", 4);
        } else {
            smart_str_appendl(&ctx->buf, "false", 5);
        }
        return true;
    case YYJSON_TYPE_NUM:
        return fj_splice_write_int(ctx, val);
    case YYJSON_TYPE_RAW:
        return fj_splice_write_raw(ctx, val);
    case YYJSON_TYPE_ARR:
        if (remaining_depth <= 1) {
            return fj_splice_depth_fail(ctx);
        }
        return fj_splice_write_array_full(ctx, val, remaining_depth);
    case YYJSON_TYPE_OBJ:
        if (remaining_depth <= 1) {
            return fj_splice_depth_fail(ctx);
        }
        return fj_splice_write_object_full(ctx, val, remaining_depth);
    default:
        return false;
    }
}

static bool fj_splice_write_replacement(fj_splice_ctx *ctx,
                                        size_t remaining_depth)
{
    if (ctx->replacement->encoded == NULL) {
        return fj_splice_write_full(ctx, ctx->replacement->repl, false,
                                    remaining_depth);
    }

    zend_string *encoded = ctx->replacement->encoded;
    const char *src = ZSTR_VAL(encoded);
    size_t len = ZSTR_LEN(encoded);
    if (!ctx->pretty || ctx->indent == 0 || memchr(src, '\n', len) == NULL) {
        if (!fj_splice_reserve(ctx, len)) {
            return false;
        }
        smart_str_appendl(&ctx->buf, src, len);
        return true;
    }

    size_t start = 0;
    size_t spaces = (size_t)ctx->indent * 4;
    for (size_t i = 0; i < len; i++) {
        if (src[i] != '\n') {
            continue;
        }
        size_t chunk_len = i + 1 - start;
        if (!fj_splice_reserve(ctx, chunk_len + spaces)) {
            return false;
        }
        smart_str_appendl(&ctx->buf, src + start, chunk_len);
        memset(ZSTR_VAL(ctx->buf.s) + ZSTR_LEN(ctx->buf.s), ' ', spaces);
        ZSTR_LEN(ctx->buf.s) += spaces;
        start = i + 1;
    }
    if (start < len) {
        size_t tail_len = len - start;
        if (!fj_splice_reserve(ctx, tail_len)) {
            return false;
        }
        smart_str_appendl(&ctx->buf, src + start, tail_len);
    }
    return true;
}

/* RFC 6901 array index: a lone "0" or a non-zero run of at most 19 digits
 * (no leading zeros, no overflow). Keep in sync with yyjson's
 * ptr_token_to_idx so pointer_set and pointer_get/_exists agree. */
static bool fj_seg_is_index(const fj_ptr_seg *seg, size_t *out_idx)
{
    if (seg->len == 0 || seg->len > 19) {
        return false;
    }
    if (seg->str[0] == '0') {
        if (seg->len > 1) {
            return false;
        }
        *out_idx = 0;
        return true;
    }
    size_t idx = 0;
    for (size_t i = 0; i < seg->len; i++) {
        unsigned char c = (unsigned char)seg->str[i];
        if (!isdigit(c)) {
            return false;
        }
        /* The 19-digit cap does not prevent size_t overflow on 32-bit builds. */
        size_t digit = (size_t)(c - '0');
        if (idx > ((size_t)-1 - digit) / 10) {
            return false;
        }
        idx = idx * 10 + digit;
    }
    *out_idx = idx;
    return true;
}

static bool fj_seg_key_eq(yyjson_val *key, const fj_ptr_seg *seg,
                          zend_long flags)
{
    if (FASTJSON_HAS_UTF8_HANDLING_FLAG(flags)
            && (yyjson_get_tag(key) & YYJSON_RESERVED_INVALID_UNICODE)) {
        size_t sane_len;
        char *sane = fastjson_sanitize_utf8(yyjson_get_str(key),
            yyjson_get_len(key), flags, FJ_SAN_DECODE, &sane_len);
        bool equal = sane_len == seg->len
            && memcmp(sane, seg->str, seg->len) == 0;
        efree(sane);
        return equal;
    }
    return yyjson_get_len(key) == seg->len
        && memcmp(yyjson_get_str(key), seg->str, seg->len) == 0;
}

static bool fj_splice_write_object_key(fj_splice_ctx *ctx,
                                       const fj_ptr_seg *seg)
{
    return fj_splice_write_string(ctx, seg->str, seg->len);
}

/* Write an untouched array item and the separators before it. */
static zend_always_inline bool fj_splice_write_item(
    fj_splice_ctx *ctx, const yyjson_val *item, bool comma,
    size_t remaining_depth)
{
    if (ctx->pretty) {
        if (comma) {
            smart_str_appendc(&ctx->buf, ',');
            comma = false;
        }
        fj_splice_newline_indent(ctx, ctx->indent);
    }
    return fj_splice_write_full(ctx, item, comma, remaining_depth);
}

static bool fj_splice_write_array_full(fj_splice_ctx *ctx,
                                       const yyjson_val *arr,
                                       size_t remaining_depth)
{
    if (!fj_splice_stack_ok(ctx)) {
        return false;
    }
    bool pretty = ctx->pretty;
    size_t n = yyjson_arr_size(FJ_IMUT_VAL(arr));
    bool empty = n == 0;
    smart_str_appendc(&ctx->buf, '[');
    if (pretty && !empty) {
        ctx->indent++;
    }

    bool first = true;
    yyjson_val *item;
    yyjson_arr_iter iter;
    yyjson_arr_iter_init(FJ_IMUT_VAL(arr), &iter);
    while ((item = yyjson_arr_iter_next(&iter))) {
        if (!fj_splice_write_item(ctx, item, !first, remaining_depth - 1)) {
            return false;
        }
        first = false;
    }

    if (pretty && !empty) {
        ctx->indent--;
        fj_splice_newline_indent(ctx, ctx->indent);
    }
    smart_str_appendc(&ctx->buf, ']');
    return true;
}

static bool fj_splice_write_object_full(fj_splice_ctx *ctx,
                                        const yyjson_val *obj,
                                        size_t remaining_depth)
{
    if (!fj_splice_stack_ok(ctx)) {
        return false;
    }
    bool pretty = ctx->pretty;
    size_t n = yyjson_obj_size(FJ_IMUT_VAL(obj));
    bool empty = n == 0;

    smart_str_appendc(&ctx->buf, '{');
    if (pretty && !empty) {
        ctx->indent++;
    }
    bool first = true;
    yyjson_val *key;
    yyjson_obj_iter iter;
    yyjson_obj_iter_init(FJ_IMUT_VAL(obj), &iter);
    while ((key = yyjson_obj_iter_next(&iter))) {
        yyjson_val *child = yyjson_obj_iter_get_val(key);
        if (!fj_splice_write_key(ctx, key, !first)) {
            return false;
        }
        if (!fj_splice_write_full(ctx, child, false, remaining_depth - 1)) {
            return false;
        }
        first = false;
    }
    if (pretty && !empty) {
        ctx->indent--;
        fj_splice_newline_indent(ctx, ctx->indent);
    }
    smart_str_appendc(&ctx->buf, '}');
    return true;
}

static bool fj_splice_write_array(fj_splice_ctx *ctx, const yyjson_val *arr,
                                  size_t seg_idx, size_t remaining_depth)
{
    if (!fj_splice_stack_ok(ctx)) {
        return false;
    }

    size_t want_idx;
    if (!fj_seg_is_index(&ctx->segs[seg_idx], &want_idx)) {
        ctx->settable = false;
        return false;
    }

    size_t n = yyjson_arr_size(FJ_IMUT_VAL(arr));
    if (want_idx >= n) {
        ctx->settable = false;
        return false;
    }

    bool pretty = ctx->pretty;
    smart_str_appendc(&ctx->buf, '[');
    if (pretty) {
        ctx->indent++;
    }

    size_t cur_idx = 0;
    yyjson_val *item;
    yyjson_arr_iter iter;
    yyjson_arr_iter_init(FJ_IMUT_VAL(arr), &iter);
    while ((item = yyjson_arr_iter_next(&iter))) {
        if (cur_idx != want_idx) {
            if (!fj_splice_write_item(ctx, item, cur_idx != 0,
                                      remaining_depth - 1)) {
                return false;
            }
            cur_idx++;
            continue;
        }
        if (cur_idx != 0) {
            smart_str_appendc(&ctx->buf, ',');
        }
        if (pretty) {
            fj_splice_newline_indent(ctx, ctx->indent);
        }
        if (seg_idx == ctx->nsegs - 1) {
            if (!fj_splice_write_replacement(ctx, remaining_depth - 1)) {
                return false;
            }
        } else if (!fj_splice_write_at(ctx, item, seg_idx + 1,
                                       remaining_depth - 1)) {
            return false;
        }
        cur_idx++;
    }

    if (pretty) {
        ctx->indent--;
        fj_splice_newline_indent(ctx, ctx->indent);
    }
    smart_str_appendc(&ctx->buf, ']');
    return true;
}

static bool fj_splice_write_object(fj_splice_ctx *ctx, const yyjson_val *obj,
                                   size_t seg_idx, size_t remaining_depth)
{
    if (!fj_splice_stack_ok(ctx)) {
        return false;
    }

    const fj_ptr_seg *target = &ctx->segs[seg_idx];
    bool pretty = ctx->pretty;
    bool matched = false;

    smart_str_appendc(&ctx->buf, '{');
    if (pretty) {
        ctx->indent++;
    }

    bool first = true;
    yyjson_val *key;
    yyjson_obj_iter iter;
    yyjson_obj_iter_init(FJ_IMUT_VAL(obj), &iter);
    while ((key = yyjson_obj_iter_next(&iter))) {
        yyjson_val *child = yyjson_obj_iter_get_val(key);
        bool is_target = fj_seg_key_eq(key, target, 0);

        if (is_target) {
            if (matched) {
                ctx->status = FJ_SPLICE_AMBIGUOUS;
                ctx->settable = false;
                return false;
            }
            matched = true;
            if (seg_idx == ctx->nsegs - 1) {
                if (!first) {
                    smart_str_appendc(&ctx->buf, ',');
                }
                if (pretty) {
                    fj_splice_newline_indent(ctx, ctx->indent);
                }
                if (!fj_splice_write_object_key(ctx, target)) {
                    return false;
                }
                smart_str_appendc(&ctx->buf, ':');
                if (pretty) {
                    smart_str_appendc(&ctx->buf, ' ');
                }
                if (!fj_splice_write_replacement(ctx, remaining_depth - 1)) {
                    return false;
                }
                first = false;
                continue;
            }
            if (!yyjson_is_ctn(FJ_IMUT_VAL(child))) {
                ctx->settable = false;
                return false;
            }
        }

        if (!fj_splice_write_key(ctx, key, !first)) {
            return false;
        }
        if (is_target) {
            if (!fj_splice_write_at(ctx, child, seg_idx + 1,
                                    remaining_depth - 1)) {
                return false;
            }
        } else if (!fj_splice_write_full(ctx, child, false, remaining_depth - 1)) {
            return false;
        }
        first = false;
    }

    if (!matched) {
        if (!first) {
            smart_str_appendc(&ctx->buf, ',');
        }
        if (pretty) {
            fj_splice_newline_indent(ctx, ctx->indent);
        }
        if (!fj_splice_write_object_key(ctx, target)) {
            return false;
        }
        smart_str_appendc(&ctx->buf, ':');
        if (pretty) {
            smart_str_appendc(&ctx->buf, ' ');
        }
        if (seg_idx == ctx->nsegs - 1) {
            if (!fj_splice_write_replacement(ctx, remaining_depth - 1)) {
                return false;
            }
        } else if (!fj_splice_build_suffix(ctx, seg_idx,
                                           remaining_depth - 1)) {
            return false;
        }
    }

    if (pretty) {
        ctx->indent--;
        fj_splice_newline_indent(ctx, ctx->indent);
    }
    smart_str_appendc(&ctx->buf, '}');
    return true;
}

/* Build the JSON subtree for pointer suffix segs[seg_idx..] when parent
 * keys through segs[seg_idx-1] already exist but segs[seg_idx] does not. */
static bool fj_splice_build_suffix(fj_splice_ctx *ctx, size_t seg_idx,
                                   size_t remaining_depth)
{
    if (!fj_splice_stack_ok(ctx)) {
        return false;
    }
    if (seg_idx >= ctx->nsegs) {
        return false;
    }
    if (seg_idx == ctx->nsegs - 1) {
        return fj_splice_write_replacement(ctx, remaining_depth);
    }
    if (remaining_depth <= 1) {
        return fj_splice_depth_fail(ctx);
    }

    const fj_ptr_seg *key = &ctx->segs[seg_idx + 1];
    bool pretty = ctx->pretty;
    smart_str_appendc(&ctx->buf, '{');
    if (pretty) {
        ctx->indent++;
        fj_splice_newline_indent(ctx, ctx->indent);
    }
    if (!fj_splice_write_object_key(ctx, key)) {
        return false;
    }
    smart_str_appendc(&ctx->buf, ':');
    if (pretty) {
        smart_str_appendc(&ctx->buf, ' ');
    }
    if (!fj_splice_build_suffix(ctx, seg_idx + 1, remaining_depth - 1)) {
        return false;
    }
    if (pretty) {
        ctx->indent--;
        fj_splice_newline_indent(ctx, ctx->indent);
    }
    smart_str_appendc(&ctx->buf, '}');
    return true;
}

static bool fj_splice_write_at(fj_splice_ctx *ctx, const yyjson_val *val,
                               size_t seg_idx, size_t remaining_depth)
{
    if (remaining_depth <= 1) {
        return fj_splice_depth_fail(ctx);
    }
    if (!fj_splice_stack_ok(ctx)) {
        return false;
    }
    if (seg_idx >= ctx->nsegs) {
        return fj_splice_write_full(ctx, val, false, remaining_depth);
    }
    if (yyjson_is_obj(FJ_IMUT_VAL(val))) {
        return fj_splice_write_object(ctx, val, seg_idx, remaining_depth);
    }
    if (yyjson_is_arr(FJ_IMUT_VAL(val))) {
        return fj_splice_write_array(ctx, val, seg_idx, remaining_depth);
    }
    ctx->settable = false;
    return false;
}

size_t fastjson_pointer_count_segments(const char *ptr, size_t len)
{
    if (len == 0) {
        return 0;
    }
    if (ptr[0] != '/') {
        return 0;
    }
    size_t count = 0;
    for (size_t i = 1; i <= len; i++) {
        if (i == len || ptr[i] == '/') {
            count++;
        }
    }
    return count;
}

static bool fj_pointer_fill_segments(const char *ptr, size_t len,
                                     fj_ptr_seg *segs, size_t nsegs,
                                     char *storage, size_t storage_cap,
                                     size_t *storage_used)
{
    if (len == 0 || nsegs == 0) {
        return true;
    }
    if (ptr[0] != '/') {
        return false;
    }

    size_t si = 0;
    size_t seg_start = 1;
    for (size_t i = 1; i <= len; i++) {
        if (i < len && ptr[i] != '/') {
            continue;
        }
        size_t raw_len = i - seg_start;
        const char *seg_ptr = ptr + seg_start;
        /* Unescaped segments (no '~') borrow directly from `ptr` with zero copies. */
        if (raw_len == 0 || memchr(seg_ptr, '~', raw_len) == NULL) {
            segs[si].str = seg_ptr;
            segs[si].len = raw_len;
            si++;
            seg_start = i + 1;
            continue;
        }
        size_t out_len = 0;
        for (size_t j = 0; j < raw_len; j++) {
            if (seg_ptr[j] == '~') {
                if (j + 1 >= raw_len) {
                    return false;
                }
                unsigned char next = (unsigned char)seg_ptr[j + 1];
                if (next != '0' && next != '1') {
                    return false;
                }
                if (*storage_used + 1 > storage_cap) {
                    return false;
                }
                storage[(*storage_used)++] = (next == '0') ? '~' : '/';
                out_len++;
                j++;
            } else {
                if (*storage_used + 1 > storage_cap) {
                    return false;
                }
                storage[(*storage_used)++] = seg_ptr[j];
                out_len++;
            }
        }
        segs[si].str = storage + (*storage_used) - out_len;
        segs[si].len = out_len;
        si++;
        seg_start = i + 1;
    }
    return si == nsegs;
}

/* Segment-count gate for the plan and resolve paths. The absolute
 * FASTJSON_POINTER_MAX_SEGMENTS cap always applies; the nsegs-vs-depth
 * check applies when depth_limit is nonzero. Both return DEPTH_FAIL so an
 * oversized pointer reports FASTJSON_ERROR_DEPTH, not "absent". */
static bool fj_pointer_nsegs_ok(size_t nsegs, size_t depth_limit,
                                fj_splice_status *status)
{
    if (nsegs > FASTJSON_POINTER_MAX_SEGMENTS) {
        *status = FJ_SPLICE_DEPTH_FAIL;
        return false;
    }
    if (depth_limit > 0 && nsegs >= depth_limit) {
        *status = FJ_SPLICE_DEPTH_FAIL;
        return false;
    }
    return true;
}

static bool fj_pointer_parse(const char *pointer, size_t pointer_len,
                             size_t depth_limit,
                             fastjson_pointer_plan *plan,
                             fj_splice_status *status)
{
    plan->segs = NULL;
    plan->storage = NULL;
    plan->nsegs = 0;
    if (pointer_len == 0) {
        return true;
    }
    if (pointer[0] != '/') {
        return false;
    }

    bool has_tilde = memchr(pointer + 1, '~', pointer_len - 1) != NULL;
    if (EXPECTED(!has_tilde)) {
        /* Plain paths that fit inline need no second separator scan. Keep
         * the same depth check after the final segment has been counted. */
        const char *segment = pointer + 1;
        const char *end = pointer + pointer_len;
        for (size_t i = 0; i < FASTJSON_POINTER_INLINE_SEGS; i++) {
            const char *slash = memchr(segment, '/', (size_t)(end - segment));
            plan->inline_segs[i].str = segment;
            plan->inline_segs[i].len = (size_t)((slash ? slash : end) - segment);
            if (slash == NULL) {
                plan->nsegs = i + 1;
                if (!fj_pointer_nsegs_ok(plan->nsegs, depth_limit, status)) {
                    return false;
                }
                plan->segs = plan->inline_segs;
                return true;
            }
            segment = slash + 1;
        }
    }

    plan->nsegs = fastjson_pointer_count_segments(pointer, pointer_len);
    if (!fj_pointer_nsegs_ok(plan->nsegs, depth_limit, status)) {
        /* Preserve syntax-error precedence without allocating a plan that
         * the segment/depth gate will immediately discard. */
        for (size_t i = 1; i < pointer_len; i++) {
            if (pointer[i] == '~') {
                if (++i == pointer_len
                        || (pointer[i] != '0' && pointer[i] != '1')) {
                    *status = FJ_SPLICE_SETTABLE_FAIL;
                    break;
                }
            }
        }
        return false;
    }
    plan->segs = plan->nsegs <= FASTJSON_POINTER_INLINE_SEGS
        ? plan->inline_segs
        : safe_emalloc(plan->nsegs, sizeof(*plan->segs), 0);
    size_t storage_cap = 0;
    if (has_tilde) {
        if (pointer_len <= FASTJSON_POINTER_INLINE_STORAGE) {
            plan->storage = plan->inline_storage;
            storage_cap = FASTJSON_POINTER_INLINE_STORAGE;
        } else {
            plan->storage = emalloc(pointer_len);
            storage_cap = pointer_len;
        }
    }
    size_t storage_used = 0;
    if (!fj_pointer_fill_segments(pointer, pointer_len, plan->segs,
            plan->nsegs, plan->storage, storage_cap, &storage_used)) {
        fastjson_pointer_plan_destroy(plan);
        return false;
    }
    return true;
}

static bool fj_pointer_walk(yyjson_val *root,
                            const fastjson_pointer_plan *plan,
                            zend_long flags,
                            bool allow_missing_object_suffix,
                            yyjson_val **target,
                            fj_splice_status *status)
{
    yyjson_val *current = root;
    *target = root;
    for (size_t i = 0; i < plan->nsegs; i++) {
        const fj_ptr_seg *seg = &plan->segs[i];
        yyjson_val *child = NULL;

        if (yyjson_is_obj(current)) {
            size_t matches = 0;
            yyjson_val *key;
            yyjson_obj_iter iter;
            yyjson_obj_iter_init(current, &iter);
            while ((key = yyjson_obj_iter_next(&iter))) {
                if (!fj_seg_key_eq(key, seg, flags)) {
                    continue;
                }
                child = yyjson_obj_iter_get_val(key);
                if (++matches > 1) {
                    *status = FJ_SPLICE_AMBIGUOUS;
                    return false;
                }
            }
            if (child == NULL) {
                if (allow_missing_object_suffix) {
                    *target = NULL;
                    return true;
                }
                *status = FJ_SPLICE_SETTABLE_FAIL;
                return false;
            }
        } else if (yyjson_is_arr(current)) {
            size_t index;
            if (!fj_seg_is_index(seg, &index)
                    || index >= yyjson_arr_size(current)) {
                *status = FJ_SPLICE_SETTABLE_FAIL;
                return false;
            }
            child = yyjson_arr_get(current, index);
        } else {
            *status = FJ_SPLICE_SETTABLE_FAIL;
            return false;
        }

        if (i + 1 < plan->nsegs && !yyjson_is_ctn(child)) {
            *status = FJ_SPLICE_SETTABLE_FAIL;
            return false;
        }
        current = child;
        *target = child;
    }
    return true;
}

bool fastjson_pointer_plan_init(yyjson_val *root, const char *pointer,
                                size_t pointer_len, size_t depth_limit,
                                fastjson_pointer_plan *plan,
                                fj_splice_status *status)
{
    *status = FJ_SPLICE_SETTABLE_FAIL;
    if (!fj_pointer_parse(pointer, pointer_len, depth_limit, plan, status)) {
        return false;
    }
    *status = FJ_SPLICE_OK;

    yyjson_val *target;
    if (!fj_pointer_walk(root, plan, 0, true, &target, status)) {
        fastjson_pointer_plan_destroy(plan);
        return false;
    }
    return true;
}

void fastjson_pointer_plan_destroy(fastjson_pointer_plan *plan)
{
    if (plan->segs != NULL && plan->segs != plan->inline_segs) {
        efree(plan->segs);
    }
    if (plan->storage != NULL && plan->storage != plan->inline_storage) {
        efree(plan->storage);
    }
    plan->segs = NULL;
    plan->storage = NULL;
    plan->nsegs = 0;
}

fj_splice_status fastjson_pointer_resolve_limited(yyjson_val *root,
                                                  const char *pointer,
                                                  size_t pointer_len,
                                                  size_t depth_limit,
                                                  zend_long flags,
                                                  yyjson_val **target)
{
    fastjson_pointer_plan plan;
    fj_splice_status status = FJ_SPLICE_SETTABLE_FAIL;
    if (!fj_pointer_parse(pointer, pointer_len, depth_limit,
                           &plan, &status)) {
        *target = NULL;
        return status;
    }
    status = FJ_SPLICE_OK;
    if (!fj_pointer_walk(root, &plan, flags, false, target, &status)) {
        *target = NULL;
    }
    fastjson_pointer_plan_destroy(&plan);
    return status;
}

/* Build a scalar yyjson_val directly when its representation is independent
 * of encode flags. Other values retain the direct writer's byte output so
 * negative zero and other encoder decisions are not lost to a parse/write
 * round trip. */
bool fastjson_pointer_build_replacement(zval *value, zend_long value_flags,
                                        zend_long depth,
                                        fastjson_pointer_repl *out,
                                        fastjson_error_state *error_state)
{
    memset(out, 0, sizeof(*out));
    fastjson_error_state_clear(error_state);
    ZVAL_DEREF(value);

    if (value_flags & (FASTJSON_ENCODE_FORCE_OBJECT
            | FASTJSON_ENCODE_NUMERIC_CHECK
            | FASTJSON_ENCODE_PARTIAL_OUTPUT_ON_ERROR
            | FASTJSON_ENCODE_PRESERVE_ZERO_FRACTION)) {
        goto encode_value;
    }

    switch (Z_TYPE_P(value)) {
    case IS_NULL:
        out->stack_val.tag = YYJSON_TYPE_NULL | YYJSON_SUBTYPE_NONE;
        out->repl = &out->stack_val;
        return true;
    case IS_FALSE:
        out->stack_val.tag = YYJSON_TYPE_BOOL | YYJSON_SUBTYPE_FALSE;
        out->repl = &out->stack_val;
        return true;
    case IS_TRUE:
        out->stack_val.tag = YYJSON_TYPE_BOOL | YYJSON_SUBTYPE_TRUE;
        out->repl = &out->stack_val;
        return true;
    case IS_LONG:
        out->stack_val.tag = (uint64_t)(YYJSON_TYPE_NUM | YYJSON_SUBTYPE_SINT);
        out->stack_val.uni.i64 = (int64_t)Z_LVAL_P(value);
        out->repl = &out->stack_val;
        return true;
    case IS_STRING: {
        zend_string *str = Z_STR_P(value);
        const char *bytes = ZSTR_VAL(str);
        size_t slen = ZSTR_LEN(str);
        if (FASTJSON_HAS_UTF8_HANDLING_FLAG(value_flags)
                && !fastjson_utf8_well_formed(bytes, slen)) {
            size_t sane_len;
            out->owned_str = fastjson_sanitize_utf8(bytes, slen, value_flags,
                                                    FJ_SAN_ENCODE, &sane_len);
            unsafe_yyjson_set_tag(&out->stack_val, YYJSON_TYPE_STR,
                                  YYJSON_SUBTYPE_NONE, sane_len);
            out->stack_val.uni.str = out->owned_str;
            out->repl = &out->stack_val;
            return true;
        }
        unsafe_yyjson_set_tag(&out->stack_val, YYJSON_TYPE_STR,
                              YYJSON_SUBTYPE_NONE, slen);
        out->stack_val.uni.str = bytes;
        out->repl = &out->stack_val;
        return true;
    }
    default:
        break;
    }

encode_value:
    ;
    out->encoded = fastjson_directwrite_encode(value, value_flags, depth,
                                               error_state);
    if (UNEXPECTED(EG(exception))) {
        if (out->encoded != NULL) {
            zend_string_release(out->encoded);
            out->encoded = NULL;
        }
        return false;
    }
    if (out->encoded == NULL) {
        return false;
    }
    return true;
}

zend_string *fastjson_imut_pointer_set_write(yyjson_val *root,
                                             const fastjson_pointer_plan *plan,
                                             const fastjson_pointer_repl *replacement,
                                             zend_long flags,
                                             size_t depth_limit,
                                             size_t hint_len,
                                             fj_splice_status *status)
{
    *status = FJ_SPLICE_OK;

    /* Root replacement with a pre-encoded zend_string can return it directly
     * without copying through an intermediate smart_str. */
    if (plan->nsegs == 0 && replacement->encoded != NULL) {
        return zend_string_copy(replacement->encoded);
    }

    fj_splice_ctx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.flags = flags;
    ctx.yflags = fastjson_translate_write_flags(flags, true);
    ctx.pretty = (flags & FASTJSON_ENCODE_PRETTY_PRINT) != 0;
    ctx.hex = (flags & FASTJSON_ENCODE_HEX_MASK) != 0;
    ctx.copy_noesc = !ctx.hex
        && (ctx.yflags & (YYJSON_WRITE_ESCAPE_SLASHES
                          | YYJSON_WRITE_ESCAPE_UNICODE)) == 0;
    ctx.replacement = replacement;
    ctx.status = FJ_SPLICE_OK;
    size_t init_cap = FASTJSON_SMART_STR_INIT_CAP;
    if (plan->nsegs > 0 && hint_len > init_cap) {
        /* Cap pre-size at 4 MiB so an adversarial input cannot trigger a huge
         * eager allocation before the splice starts; geometric growth handles more. */
        init_cap = hint_len <= ((size_t)4 << 20) ? hint_len : ((size_t)4 << 20);
    }
    smart_str_alloc(&ctx.buf, init_cap, 0);

    bool ok;
    if (plan->nsegs == 0) {
        ok = fj_splice_write_replacement(&ctx, depth_limit);
        if (!ok) {
            smart_str_free(&ctx.buf);
            *status = ctx.status == FJ_SPLICE_OK
                ? FJ_SPLICE_WRITE_FAIL : ctx.status;
            return NULL;
        }
    } else {
        ctx.segs = plan->segs;
        ctx.nsegs = plan->nsegs;
        ctx.settable = true;
        ok = fj_splice_write_at(&ctx, root, 0, depth_limit);
        if (!ok) {
            smart_str_free(&ctx.buf);
            *status = ctx.status != FJ_SPLICE_OK ? ctx.status
                : (ctx.settable ? FJ_SPLICE_WRITE_FAIL : FJ_SPLICE_SETTABLE_FAIL);
            return NULL;
        }
    }

    smart_str_0(&ctx.buf);
    return ctx.buf.s;
}

bool fastjson_hex_escape_needed(const char *s, size_t len, zend_long flags)
{
    size_t i = 0;
#if defined(__SSE2__) || (defined(__aarch64__) \
        && (defined(__ARM_NEON) || defined(__ARM_NEON__)))
    /* An inactive flag compares with 0xFF, a hit the exact check drops. */
    bool tag = (flags & FASTJSON_ENCODE_HEX_TAG) != 0;
    bool amp = (flags & FASTJSON_ENCODE_HEX_AMP) != 0;
    bool apos = (flags & FASTJSON_ENCODE_HEX_APOS) != 0;
    bool quot = (flags & FASTJSON_ENCODE_HEX_QUOT) != 0;
#endif
#if defined(__SSE2__)
    if (len >= 16) {
        const __m128i v_lt = _mm_set1_epi8(tag ? '<' : '\xff');
        const __m128i v_gt = _mm_set1_epi8(tag ? '>' : '\xff');
        const __m128i v_amp = _mm_set1_epi8(amp ? '&' : '\xff');
        const __m128i v_apos = _mm_set1_epi8(apos ? '\'' : '\xff');
        const __m128i v_quot = _mm_set1_epi8(quot ? '"' : '\xff');
        for (;;) {
            __m128i v = _mm_loadu_si128((const __m128i *)(s + i));
            __m128i hit = _mm_cmpeq_epi8(v, v_lt);
            hit = _mm_or_si128(hit, _mm_cmpeq_epi8(v, v_gt));
            hit = _mm_or_si128(hit, _mm_cmpeq_epi8(v, v_amp));
            hit = _mm_or_si128(hit, _mm_cmpeq_epi8(v, v_apos));
            hit = _mm_or_si128(hit, _mm_cmpeq_epi8(v, v_quot));
            if (UNEXPECTED(_mm_movemask_epi8(hit) != 0)) {
                break;
            }
            if (len - i <= 16) {
                return false;
            }
            /* The last block may overlap the one before it. */
            i = len - i < 32 ? len - 16 : i + 16;
        }
    }
#elif defined(__aarch64__) && (defined(__ARM_NEON) || defined(__ARM_NEON__))
    if (len >= 16) {
        const uint8x16_t v_lt = vdupq_n_u8(tag ? '<' : 0xFF);
        const uint8x16_t v_gt = vdupq_n_u8(tag ? '>' : 0xFF);
        const uint8x16_t v_amp = vdupq_n_u8(amp ? '&' : 0xFF);
        const uint8x16_t v_apos = vdupq_n_u8(apos ? '\'' : 0xFF);
        const uint8x16_t v_quot = vdupq_n_u8(quot ? '"' : 0xFF);
        for (;;) {
            uint8x16_t v = vld1q_u8((const uint8_t *)(s + i));
            uint8x16_t hit = vceqq_u8(v, v_lt);
            hit = vorrq_u8(hit, vceqq_u8(v, v_gt));
            hit = vorrq_u8(hit, vceqq_u8(v, v_amp));
            hit = vorrq_u8(hit, vceqq_u8(v, v_apos));
            hit = vorrq_u8(hit, vceqq_u8(v, v_quot));
            if (UNEXPECTED(vmaxvq_u8(hit) != 0)) {
                break;
            }
            if (len - i <= 16) {
                return false;
            }
            /* The last block may overlap the one before it. */
            i = len - i < 32 ? len - 16 : i + 16;
        }
    }
#endif
    /* Exact check from the first block with a hit, or of a short string. */
    unsigned int mask = (unsigned int)(flags & FASTJSON_ENCODE_HEX_MASK) << 2;
    for (; i < len; i++) {
        if ((fastjson_str_esc_tbl[(unsigned char)s[i]] & mask) != 0) {
            return true;
        }
    }
    return false;
}
