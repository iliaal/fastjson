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

/* Write zvals directly to smart_str to avoid per-value yyjson_mut_doc allocation. */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <math.h>

#include "php.h"
#include "main/php_main.h"
#include "Zend/zend_enum.h"
#include "Zend/zend_exceptions.h"
#include "Zend/zend_interfaces.h"
#include "Zend/zend_smart_str.h"
#include "php_fastjson.h"
#include "fastjson_arginfo.h"
#include "fastjson_alloc.h"
#include "yyjson.h"

typedef struct fastjson_dw_ctx {
    smart_str       buf;
    zend_long       flags;
    yyjson_write_flag yflags;
    int             serialize_precision;
    bool            partial_output;
    bool            pretty_print;
    bool            hard_error;
    /* Prevent enclosing containers from restarting discard after a hard stop. */
    bool            discard_aborted;
    fastjson_error_state error;
    uint32_t        call_depth;
    int             indent_level;
    zend_class_entry *last_js_ce;
    zend_function    *last_js_fn;
} fastjson_dw_ctx;

static bool dw_encode_zval(fastjson_dw_ctx *ctx, zval *zv,
                           zend_long remaining_depth);
static bool dw_emit_object_props(fastjson_dw_ctx *ctx, zval *zv,
                                 zend_long remaining_depth);
static bool dw_discard_string(fastjson_dw_ctx *ctx,
                              const char *s, size_t len);
static bool dw_discard_zval(fastjson_dw_ctx *ctx, zval *zv,
                            zend_long remaining_depth);
static bool dw_discard_object_props(fastjson_dw_ctx *ctx, zval *zv,
                                    zend_long remaining_depth);
static bool dw_discard_array_range(fastjson_dw_ctx *ctx, HashTable *ht,
                                   uint32_t from,
                                   zend_long remaining_depth,
                                   bool as_list);
static bool dw_discard_object_props_range(fastjson_dw_ctx *ctx,
                                          zend_object *obj,
                                          HashTable *props,
                                          uint32_t from,
                                          zend_long remaining_depth);

typedef struct {
#if PHP_VERSION_ID >= 80300
    uint32_t *value;
#else
    HashTable *value;
#endif
} fastjson_dw_json_guard;

static bool dw_json_guard_is_recursive(fastjson_dw_json_guard *guard,
                                       zval *zv)
{
#if PHP_VERSION_ID >= 80300
    guard->value = zend_get_recursion_guard(Z_OBJ_P(zv));
    return ZEND_GUARD_IS_RECURSIVE(guard->value, JSON);
#else
    guard->value = Z_OBJPROP_P(zv);
    return guard->value != NULL && GC_IS_RECURSIVE(guard->value);
#endif
}

static void dw_json_guard_protect(fastjson_dw_json_guard *guard)
{
#if PHP_VERSION_ID >= 80300
    ZEND_GUARD_PROTECT_RECURSION(guard->value, JSON);
#else
    if (guard->value != NULL) GC_TRY_PROTECT_RECURSION(guard->value);
#endif
}

static void dw_json_guard_unprotect(fastjson_dw_json_guard *guard)
{
#if PHP_VERSION_ID >= 80300
    ZEND_GUARD_UNPROTECT_RECURSION(guard->value, JSON);
#else
    if (guard->value != NULL) GC_TRY_UNPROTECT_RECURSION(guard->value);
#endif
}

static void dw_set_error(fastjson_dw_ctx *ctx, zend_long code,
                         const char *msg)
{
    fastjson_error_state_set(&ctx->error, code, msg);
    fastjson_set_error_code(code, msg);
}

static bool dw_fail_oom(fastjson_dw_ctx *ctx)
{
    ctx->hard_error = true;
    ctx->discard_aborted = true;
    return false;
}

static bool dw_fail_too_large(fastjson_dw_ctx *ctx)
{
    dw_set_error(ctx, FASTJSON_ERROR_UNSUPPORTED_TYPE,
                 "Encoded JSON string is too large");
    return false;
}

static zend_always_inline bool dw_reserve(fastjson_dw_ctx *ctx, size_t add_len)
{
    size_t cur_len = ctx->buf.s ? ZSTR_LEN(ctx->buf.s) : 0;
    if (UNEXPECTED(add_len > ZSTR_MAX_LEN - cur_len)) {
        return dw_fail_too_large(ctx);
    }
    fastjson_output_reserve(&ctx->buf, add_len);
    return true;
}

static bool dw_reserve_string(fastjson_dw_ctx *ctx, size_t len)
{
    if (UNEXPECTED(len > (ZSTR_MAX_LEN - 2) / 6)) {
        return dw_fail_too_large(ctx);
    }
    return dw_reserve(ctx, len * 6 + 2);
}

yyjson_write_flag fastjson_translate_write_flags(zend_long php_flags,
                                                 bool with_pretty)
{
    yyjson_write_flag yf = 0;
    if (!(php_flags & FASTJSON_ENCODE_UNESCAPED_SLASHES)) {
        yf |= YYJSON_WRITE_ESCAPE_SLASHES;
    }
    if (!(php_flags & FASTJSON_ENCODE_UNESCAPED_UNICODE)) {
        yf |= YYJSON_WRITE_ESCAPE_UNICODE;
    }
    /* ext/json writes \uXXXX with lowercase hex. 0.13 selects that
     * table with this flag, including control-character escapes. */
    yf |= YYJSON_WRITE_LOWERCASE_HEX;
    if (with_pretty && (php_flags & FASTJSON_ENCODE_PRETTY_PRINT)) {
        yf |= YYJSON_WRITE_PRETTY;
    }
    /* Sanitize IGNORE/SUBSTITUTE ourselves; yyjson's invalid-Unicode mode
     * does not match ext/json's strip-or-substitute semantics. */
    return yf;
}

/* Separate a member or item from the one before it. */
static zend_always_inline void dw_emit_separator(fastjson_dw_ctx *ctx,
                                                 bool pretty, bool first)
{
    if (pretty) {
        fastjson_append_line(&ctx->buf, !first, ctx->indent_level, 0);
    } else if (!first) {
        smart_str_appendc(&ctx->buf, ',');
    }
}

static zend_always_inline bool dw_needs_hex_writer(const fastjson_dw_ctx *ctx,
                                                   const char *s, size_t len)
{
    return UNEXPECTED((ctx->flags & FASTJSON_ENCODE_HEX_MASK) != 0)
        && fastjson_hex_escape_needed(s, len, ctx->flags);
}

/* Handle UTF-8 sanitization / partial-output substitution / hard error after
 * the string writer rejects s[0..len). ZSTR_LEN(ctx->buf.s) must already be
 * back at the string's start. */
static zend_never_inline bool dw_emit_string_invalid_utf8(
    fastjson_dw_ctx *ctx, const char *s, size_t len, bool is_key)
{
    /* Allocate a sanitized copy only after the writer rejects the input. */
    if (FASTJSON_HAS_UTF8_HANDLING_FLAG(ctx->flags)) {
        size_t sane_len;
        char *sane = fastjson_sanitize_utf8(s, len, ctx->flags,
                                            FJ_SAN_ENCODE, &sane_len);
        if (UNEXPECTED(sane == NULL)) {
            return dw_fail_oom(ctx);
        }
        fj_string_size_status sane_status = FJ_STRING_SIZE_OK;
        bool sane_hex = dw_needs_hex_writer(ctx, sane, sane_len);
        bool sane_sized = sane_hex || fastjson_string_wants_sized_writer(
            &ctx->buf, sane_len);
        char *end;
        if (sane_sized) {
            sane_status = sane_hex
                ? fastjson_write_hex_json_string(
                    &ctx->buf, sane, sane_len, ctx->yflags, ctx->flags)
                : fastjson_write_large_json_string(
                    &ctx->buf, sane, sane_len, ctx->yflags);
            end = sane_status == FJ_STRING_SIZE_OK
                ? ZSTR_VAL(ctx->buf.s) + ZSTR_LEN(ctx->buf.s) : NULL;
        } else if (dw_reserve_string(ctx, sane_len)) {
            char *cur = ZSTR_VAL(ctx->buf.s) + ZSTR_LEN(ctx->buf.s);
            end = yyjson_write_string_to_buf(
                cur, sane, sane_len, ctx->yflags);
        } else {
            sane_status = FJ_STRING_SIZE_TOO_LARGE;
            end = NULL;
        }
        efree(sane);
        if (EXPECTED(end != NULL)) {
            if (!sane_sized) {
                ZSTR_LEN(ctx->buf.s) = (size_t)(end - ZSTR_VAL(ctx->buf.s));
            }
            return true;
        }
        if (sane_status == FJ_STRING_SIZE_OOM) {
            return dw_fail_oom(ctx);
        }
        if (sane_status == FJ_STRING_SIZE_TOO_LARGE) {
            return dw_fail_too_large(ctx);
        }
    }
    dw_set_error(ctx, FASTJSON_ERROR_UTF8,
        "Malformed UTF-8 characters, possibly incorrectly encoded");
    if (ctx->partial_output) {
        if (is_key) {
            /* ext/json substitutes an empty quoted key here. */
            smart_str_appendl(&ctx->buf, "\"\"", 2);
        } else {
            smart_str_appendl(&ctx->buf, "null", 4);
        }
        return true;
    }
    return false;
}

/* Finish writing a string whose opening '"' and clean ASCII prefix s[0..pos)
 * are already copied at ZSTR_VAL(ctx->buf.s) + start_pos. */
static zend_never_inline bool dw_emit_string_tail(
    fastjson_dw_ctx *ctx, const char *s, size_t len, size_t pos,
    size_t start_pos, bool is_key)
{
    fj_string_size_status status = fastjson_write_escaped_string_tail(
        &ctx->buf, s, len, pos, start_pos, ctx->yflags, ctx->flags);
    if (status == FJ_STRING_SIZE_OK) {
        return true;
    }
    if (status == FJ_STRING_SIZE_OOM) {
        return dw_fail_oom(ctx);
    }
    if (status == FJ_STRING_SIZE_TOO_LARGE) {
        return dw_fail_too_large(ctx);
    }
    return dw_emit_string_invalid_utf8(ctx, s, len, is_key);
}

/* Partial output substitutes an empty string for invalid keys, null for values. */
static bool dw_emit_string_ex(fastjson_dw_ctx *ctx, const char *s, size_t len,
                              bool is_key)
{
    size_t start_pos = ctx->buf.s ? ZSTR_LEN(ctx->buf.s) : 0;
    if (UNEXPECTED(fastjson_string_wants_sized_writer(&ctx->buf, len))) {
        fj_string_size_status status = dw_needs_hex_writer(ctx, s, len)
            ? fastjson_write_hex_json_string(&ctx->buf, s, len, ctx->yflags,
                                             ctx->flags)
            : fastjson_write_large_json_string(&ctx->buf, s, len, ctx->yflags);
        if (status == FJ_STRING_SIZE_OK) {
            return true;
        }
        if (status == FJ_STRING_SIZE_OOM) {
            return dw_fail_oom(ctx);
        }
        if (status == FJ_STRING_SIZE_TOO_LARGE) {
            return dw_fail_too_large(ctx);
        }
        return dw_emit_string_invalid_utf8(ctx, s, len, is_key);
    }
    if (UNEXPECTED(len > ZSTR_MAX_LEN - 2) || !dw_reserve(ctx, len + 2)) {
        if (len > ZSTR_MAX_LEN - 2) {
            return dw_fail_too_large(ctx);
        }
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
    return dw_emit_string_tail(ctx, s, len, pos, start_pos, is_key);
}

/* Emit a string with optional leading ',' and trailing ':' (or ': ' when
 * pretty_print is active). Short clean ASCII strings write delimiters and
 * bytes in one reserve; escapes resume from pos via
 * dw_emit_string_tail() without rescanning the clean prefix. */
static zend_always_inline bool dw_emit_string_wrapped(
    fastjson_dw_ctx *ctx, const char *s, size_t len,
    bool leading_comma, bool is_key)
{
    if (EXPECTED(len < FASTJSON_EXACT_STRING_THRESHOLD)) {
        size_t extra = (leading_comma ? 1u : 0u) + 2u
            + (is_key ? (ctx->pretty_print ? 2u : 1u) : 0u);
        size_t orig_pos = ZSTR_LEN(ctx->buf.s);
        if (EXPECTED(len + extra <= ZSTR_MAX_LEN - orig_pos)) {
            fastjson_output_reserve(&ctx->buf, len + extra);
            char *base = ZSTR_VAL(ctx->buf.s);
            char *out = base + orig_pos;
            if (leading_comma) {
                *out++ = ',';
            }
            size_t str_start = (size_t)(out - base);
            *out++ = '"';
            size_t pos = fastjson_copy_unescaped(out, s, len, ctx->yflags,
                                                 ctx->flags);
            if (EXPECTED(pos == len)) {
                out += len;
                *out++ = '"';
                if (is_key) {
                    *out++ = ':';
                    if (UNEXPECTED(ctx->pretty_print)) {
                        *out++ = ' ';
                    }
                }
                ZSTR_LEN(ctx->buf.s) = (size_t)(out - base);
                return true;
            }
            if (UNEXPECTED(!dw_emit_string_tail(ctx, s, len, pos,
                                                str_start, is_key))) {
                return false;
            }
            if (is_key) {
                if (UNEXPECTED(ctx->pretty_print)) {
                    smart_str_appendl(&ctx->buf, ": ", 2);
                } else {
                    smart_str_appendc(&ctx->buf, ':');
                }
            }
            return true;
        }
    }
    if (leading_comma) {
        smart_str_appendc(&ctx->buf, ',');
    }
    if (UNEXPECTED(!dw_emit_string_ex(ctx, s, len, is_key))) {
        return false;
    }
    if (is_key) {
        if (UNEXPECTED(ctx->pretty_print)) {
            smart_str_appendl(&ctx->buf, ": ", 2);
        } else {
            smart_str_appendc(&ctx->buf, ':');
        }
    }
    return true;
}

static zend_always_inline bool dw_emit_string(fastjson_dw_ctx *ctx,
                                              const char *s, size_t len)
{
    return dw_emit_string_ex(ctx, s, len, false);
}

static zend_always_inline void dw_emit_long(fastjson_dw_ctx *ctx, zend_long n)
{
    fastjson_output_reserve(&ctx->buf, FASTJSON_NUM_INT_WORST);
    char *cur = ZSTR_VAL(ctx->buf.s) + ZSTR_LEN(ctx->buf.s);
    char *end = fastjson_write_i64(cur, (int64_t)n);
    ZSTR_LEN(ctx->buf.s) = (size_t)(end - ZSTR_VAL(ctx->buf.s));
}

static bool dw_emit_double(fastjson_dw_ctx *ctx, double d)
{
    if (UNEXPECTED(!isfinite(d))) {
        dw_set_error(ctx, FASTJSON_ERROR_INF_OR_NAN,
            "Inf and NaN cannot be JSON encoded");
        if (ctx->partial_output) {
            /* ext/json substitutes JSON `0` for INF/NaN (inf_nan_error.phpt). */
            smart_str_appendc(&ctx->buf, '0');
            return true;
        }
        ctx->hard_error = true;
        smart_str_free(&ctx->buf);
        return false;
    }
    /* Cached per encode; refreshed around every userland callback/hook. */
    int precision = ctx->serialize_precision;
    if (UNEXPECTED(precision != -1)) {
        char num[ZEND_DOUBLE_MAX_LENGTH];
        php_gcvt(d, precision, '.', 'e', num);
        size_t len = strlen(num);
        if ((ctx->flags & FASTJSON_ENCODE_PRESERVE_ZERO_FRACTION)
                && strchr(num, '.') == NULL
                && len < ZEND_DOUBLE_MAX_LENGTH - 2) {
            num[len++] = '.';
            num[len++] = '0';
            num[len] = '\0';
        }
        smart_str_appendl(&ctx->buf, num, len);
        return true;
    }

    /* At default precision, ext/json emits "-0", or "-0.0" with
     * PRESERVE_ZERO_FRACTION. The long shortcut would drop the sign
     * and yyjson always emits "-0.0". */
    if (UNEXPECTED(d == 0.0 && signbit(d))) {
        if (ctx->flags & FASTJSON_ENCODE_PRESERVE_ZERO_FRACTION) {
            smart_str_appendl(&ctx->buf, "-0.0", 4);
        } else {
            smart_str_appendl(&ctx->buf, "-0", 2);
        }
        return true;
    }

    bool preserve_fraction = (ctx->flags & FASTJSON_ENCODE_PRESERVE_ZERO_FRACTION) != 0;
    /* Up to 2^53-1 yyjson writes integral doubles as exact decimal digits
     * followed by .0. Keep the existing wider shortcut without the flag. */
#if SIZEOF_ZEND_LONG >= 8
    if (fabs(d) < (preserve_fraction ? 9007199254740992.0 : 1e17)) {
#else
    if (fabs(d) <= (double)ZEND_LONG_MAX) {
#endif
        zend_long l = (zend_long)d;
        if ((double)l == d) {
            if (!preserve_fraction) {
                dw_emit_long(ctx, l);
            } else {
                fastjson_output_reserve(&ctx->buf, FASTJSON_NUM_INT_WORST + 2);
                char *start = ZSTR_VAL(ctx->buf.s);
                char *end = fastjson_write_i64(start + ZSTR_LEN(ctx->buf.s), (int64_t)l);
                *end++ = '.';
                *end++ = '0';
                ZSTR_LEN(ctx->buf.s) = (size_t)(end - start);
            }
            return true;
        }
    }
    fastjson_output_reserve(&ctx->buf, FASTJSON_NUM_REAL_WORST);
    yyjson_val v;
    v.tag = (uint64_t)(YYJSON_TYPE_NUM | YYJSON_SUBTYPE_REAL);
    v.uni.f64 = d;
    char *cur = ZSTR_VAL(ctx->buf.s) + ZSTR_LEN(ctx->buf.s);
    char *end = yyjson_write_number(&v, cur);
    if (UNEXPECTED(end == NULL)) {
        /* Should be unreachable since we filtered !isfinite above. */
        dw_set_error(ctx, FASTJSON_ERROR_INF_OR_NAN,
            "Inf and NaN cannot be JSON encoded");
        if (ctx->partial_output) {
            smart_str_appendc(&ctx->buf, '0');
            return true;
        }
        return false;
    }
    ZSTR_LEN(ctx->buf.s) = (size_t)(end - ZSTR_VAL(ctx->buf.s));
    return true;
}

static bool dw_partial_or_fail(fastjson_dw_ctx *ctx,
                               int error_code,
                               const char *error_msg,
                               bool emit_zero_not_null)
{
    dw_set_error(ctx, error_code, error_msg);
    if (ctx->partial_output) {
        if (emit_zero_not_null) {
            smart_str_appendc(&ctx->buf, '0');
        } else {
            smart_str_appendl(&ctx->buf, "null", 4);
        }
        return true;
    }
    return false;
}

/* Emit an object key followed by ':'. Object keys are always strings
 * in JSON; for integer keys we stringify the long. NUMERIC_CHECK
 * doesn't apply to keys (ext/json only honors it for values).
 * Returns false if the caller should abort the encode (non-partial
 * UTF-8 failure on a string key). */
static zend_always_inline bool dw_emit_object_key_sep(fastjson_dw_ctx *ctx,
                                                      zend_string *key,
                                                      zend_ulong index,
                                                      bool leading_comma)
{
    if (EXPECTED(key != NULL)) {
        return dw_emit_string_wrapped(ctx, ZSTR_VAL(key), ZSTR_LEN(key),
                                      leading_comma, true);
    }
    /* Integer keys need no escaping; write optional ',' + quotes + digits + ':' in one reserve. */
    if (UNEXPECTED(!dw_reserve(ctx, FASTJSON_NUM_INT_WORST + 5))) {
        return false;
    }
    char *cur = ZSTR_VAL(ctx->buf.s) + ZSTR_LEN(ctx->buf.s);
    if (leading_comma) {
        *cur++ = ',';
    }
    *cur++ = '"';
    cur = fastjson_write_i64(cur, (int64_t)(zend_long)index);
    *cur++ = '"';
    *cur++ = ':';
    if (UNEXPECTED(ctx->pretty_print)) {
        *cur++ = ' ';
    }
    ZSTR_LEN(ctx->buf.s) = (size_t)(cur - ZSTR_VAL(ctx->buf.s));
    return true;
}

static zend_always_inline bool dw_emit_object_key(fastjson_dw_ctx *ctx,
                                                  zend_string *key,
                                                  zend_ulong index)
{
    return dw_emit_object_key_sep(ctx, key, index, false);
}

static bool dw_discard_declared_props_range(fastjson_dw_ctx *ctx,
                                            zend_class_entry *ce,
                                            zval *ptbl, int from_pi,
                                            zend_long remaining_depth)
{
    int pc = ce->default_properties_count;
    zend_property_info **infos = ce->properties_info_table;
    for (int pi = from_pi; pi < pc; pi++) {
        zend_property_info *info = infos[pi];
        if (info == NULL || !(info->flags & ZEND_ACC_PUBLIC)) {
            continue;
        }
        zval *item = &ptbl[pi];
        if (Z_ISUNDEF_P(item)) {
            continue;
        }
        if (!dw_discard_string(ctx, ZSTR_VAL(info->name), ZSTR_LEN(info->name))) {
            return false;
        }
        ZVAL_DEREF(item);
        if (!dw_discard_zval(ctx, item, remaining_depth)) {
            return false;
        }
    }
    return true;
}

static zend_never_inline bool dw_array_fail(fastjson_dw_ctx *ctx, HashTable *ht,
                                            uint32_t from,
                                            zend_long child_depth,
                                            bool as_list,
                                            bool need_recursion_guard)
{
    if (ctx->hard_error && !ctx->discard_aborted) {
        if (!dw_discard_array_range(ctx, ht, from, child_depth, as_list)) {
            ctx->discard_aborted = true;
        }
    }
    if (need_recursion_guard) {
        GC_UNPROTECT_RECURSION(ht);
    }
    return false;
}

#if FASTJSON_HAVE_NATIVE_STACK_LIMIT
/* These scalars cannot call userland or consume container depth. */
static zend_always_inline bool dw_try_emit_simple_scalar(fastjson_dw_ctx *ctx, zval *item)
{
    switch (Z_TYPE_P(item)) {
        case IS_LONG:
            if (UNEXPECTED(fastjson_oom_pending())) return false;
            dw_emit_long(ctx, Z_LVAL_P(item));
            return true;
        case IS_NULL:
            if (UNEXPECTED(fastjson_oom_pending())) return false;
            smart_str_appendl(&ctx->buf, "null", 4);
            return true;
        case IS_TRUE:
            if (UNEXPECTED(fastjson_oom_pending())) return false;
            smart_str_appendl(&ctx->buf, "true", 4);
            return true;
        case IS_FALSE:
            if (UNEXPECTED(fastjson_oom_pending())) return false;
            smart_str_appendl(&ctx->buf, "false", 5);
            return true;
        default:
            return false;
    }
}
#define DW_TRY_SIMPLE_SCALAR(ctx, item) dw_try_emit_simple_scalar(ctx, item)
#else
#define DW_TRY_SIMPLE_SCALAR(ctx, item) false
#endif

static zend_never_inline bool dw_emit_array_slow(fastjson_dw_ctx *ctx,
                                                 HashTable *ht,
                                                 zend_long remaining_depth,
                                                 bool as_list,
                                                 bool need_recursion_guard)
{
    bool pretty = ctx->pretty_print;
    zend_long child_depth = remaining_depth - 1;
    smart_str_appendc(&ctx->buf, as_list ? '[' : '{');
    if (pretty) {
        ctx->indent_level++;
    }

    bool first = true;
    if (as_list) {
        zval *item;
        ZEND_HASH_FOREACH_VAL(ht, item) {
            ZVAL_DEREF(item);
            dw_emit_separator(ctx, pretty, first);
#if FASTJSON_HAVE_NATIVE_STACK_LIMIT
            if (Z_TYPE_P(item) == IS_STRING
                    && !(ctx->flags & FASTJSON_ENCODE_NUMERIC_CHECK)
                    && EXPECTED(!fastjson_oom_pending())) {
                if (UNEXPECTED(!dw_emit_string_wrapped(ctx, Z_STRVAL_P(item),
                                                       Z_STRLEN_P(item),
                                                       false, false))) {
#if PHP_VERSION_ID < 80200
                    uint32_t from = (uint32_t)((_p + 1) - __ht->arData);
#else
                    uint32_t from = HT_IS_PACKED(__ht)
                        ? (uint32_t)((_z + 1) - __ht->arPacked)
                        : (uint32_t)(((Bucket *)_z + 1) - __ht->arData);
#endif
                    if (pretty) ctx->indent_level--;
                    return dw_array_fail(ctx, ht, from, child_depth, true,
                                         need_recursion_guard);
                }
                first = false;
                continue;
            }
#endif
            if (DW_TRY_SIMPLE_SCALAR(ctx, item)) {
                first = false;
                continue;
            }
            if (UNEXPECTED(!dw_encode_zval(ctx, item, child_depth))) {
#if PHP_VERSION_ID < 80200
                uint32_t from = (uint32_t)((_p + 1) - __ht->arData);
#else
                uint32_t from = HT_IS_PACKED(__ht)
                    ? (uint32_t)((_z + 1) - __ht->arPacked)
                    : (uint32_t)(((Bucket *)_z + 1) - __ht->arData);
#endif
                if (pretty) ctx->indent_level--;
                return dw_array_fail(ctx, ht, from, child_depth, true,
                                     need_recursion_guard);
            }
            first = false;
        } ZEND_HASH_FOREACH_END();
    } else {
        zend_string *key;
        zend_ulong index;
        zval *item;
        ZEND_HASH_FOREACH_KEY_VAL(ht, index, key, item) {
            ZVAL_DEREF(item);
            dw_emit_separator(ctx, pretty, first);
            bool item_ok = false;
            if (EXPECTED(dw_emit_object_key(ctx, key, index))) {
#if FASTJSON_HAVE_NATIVE_STACK_LIMIT
                if (Z_TYPE_P(item) == IS_STRING
                        && !(ctx->flags & FASTJSON_ENCODE_NUMERIC_CHECK)
                        && EXPECTED(!fastjson_oom_pending())) {
                    item_ok = dw_emit_string_wrapped(ctx, Z_STRVAL_P(item),
                                                     Z_STRLEN_P(item),
                                                     false, false);
                } else if (DW_TRY_SIMPLE_SCALAR(ctx, item)) {
                    item_ok = true;
                } else {
                    item_ok = dw_encode_zval(ctx, item, child_depth);
                }
#else
                item_ok = dw_encode_zval(ctx, item, child_depth);
#endif
            }
            if (UNEXPECTED(!item_ok)) {
#if PHP_VERSION_ID < 80200
                uint32_t from = (uint32_t)((_p + 1) - __ht->arData);
#else
                uint32_t from = HT_IS_PACKED(__ht)
                    ? (uint32_t)(__z - __ht->arPacked)
                    : (uint32_t)((Bucket *)__z - __ht->arData);
#endif
                if (pretty) ctx->indent_level--;
                return dw_array_fail(ctx, ht, from, child_depth, false,
                                     need_recursion_guard);
            }
            first = false;
        } ZEND_HASH_FOREACH_END();
    }
    if (pretty) {
        fastjson_append_line(&ctx->buf, false, --ctx->indent_level,
                             as_list ? ']' : '}');
    } else {
        smart_str_appendc(&ctx->buf, as_list ? ']' : '}');
    }

    if (need_recursion_guard) GC_UNPROTECT_RECURSION(ht);
    return true;
}

/* ext/json checks $depth when a container closes, after encoding its
 * members, so a hard error inside an over-deep container wins over the depth
 * error. Without partial output, walk the over-deep container in encode order
 * and record the first error ext/json would stop at: a member string's
 * UTF-8, a recursive container, an unsupported type, a non-backed enum, or,
 * once the walk enters a nested container, that container's own result.
 * INF and NaN are skipped because the depth error replaces them. The walk
 * stops with the depth error at a JsonSerializable object or an object with
 * custom property handlers, hooks or laziness, so it runs no user code.
 * Always returns false with the error recorded. */
static bool dw_probe_depth_ht(fastjson_dw_ctx *ctx, HashTable *ht,
                              zend_refcounted *recursion_rc,
                              bool skip_mangled);

static bool dw_probe_depth_fail(fastjson_dw_ctx *ctx)
{
    dw_set_error(ctx, FASTJSON_ERROR_DEPTH, "Maximum stack depth exceeded");
    return false;
}

/* json_encode() stops at a malformed member name from PHP 8.4.28, 8.5.13 and
 * 8.6.0 on, the first releases with php-src de6ffebd1a2. Earlier releases
 * record the UTF-8 error and keep walking, so the next hard error, or the
 * depth error when the container closes, replaces it. The check reads the
 * running PHP, which can be a newer patch than the headers fastjson was
 * built against. */
static bool dw_native_stops_at_bad_key(void)
{
#if PHP_VERSION_ID < 80400
    return false;
#elif PHP_VERSION_ID < 80600
    unsigned int v = php_version_id();
    return v >= 80513 || (v >= 80428 && v < 80500);
#else
    return true;
#endif
}

/* A member name inside the over-deep subtree; see dw_native_stops_at_bad_key(). */
static zend_always_inline bool dw_probe_depth_key(fastjson_dw_ctx *ctx,
                                                  const char *s, size_t len)
{
    if (EXPECTED(dw_discard_string(ctx, s, len))) {
        return true;
    }
    return ctx->error.code == FASTJSON_ERROR_UTF8 && !dw_native_stops_at_bad_key();
}

static bool dw_probe_depth_object(fastjson_dw_ctx *ctx, zend_object *obj,
                                  bool serializable_this);

static bool dw_probe_depth_member_inner(fastjson_dw_ctx *ctx, zval *zv);

/* Returns true to continue with the next member, false with the error set. */
static bool dw_probe_depth_member(fastjson_dw_ctx *ctx, zval *zv)
{
    ZVAL_DEREF(zv);
    if (Z_TYPE_P(zv) != IS_ARRAY && Z_TYPE_P(zv) != IS_OBJECT) {
        return dw_probe_depth_member_inner(ctx, zv);
    }
    if (UNEXPECTED(zend_call_stack_overflowed(EG(stack_limit)))) {
        return dw_probe_depth_fail(ctx);
    }
#if !FASTJSON_HAVE_NATIVE_STACK_LIMIT
    if (ctx->call_depth >= 1024) {
        return dw_probe_depth_fail(ctx);
    }
    ctx->call_depth++;
    bool ok = dw_probe_depth_member_inner(ctx, zv);
    ctx->call_depth--;
    return ok;
#else
    return dw_probe_depth_member_inner(ctx, zv);
#endif
}

static bool dw_probe_depth_member_inner(fastjson_dw_ctx *ctx, zval *zv)
{
    ZVAL_DEREF(zv);
    switch (Z_TYPE_P(zv)) {
    case IS_NULL:
    case IS_TRUE:
    case IS_FALSE:
    case IS_LONG:
    case IS_DOUBLE:
        return true;
    case IS_STRING:
        /* A JSON_NUMERIC_CHECK numeric string is ASCII, so it passes too. */
        return dw_discard_string(ctx, Z_STRVAL_P(zv), Z_STRLEN_P(zv));
    case IS_ARRAY:
        return dw_probe_depth_ht(ctx, Z_ARRVAL_P(zv),
                                 (zend_refcounted *)Z_ARRVAL_P(zv), false);
    case IS_OBJECT: {
        zend_object *obj = Z_OBJ_P(zv);
        zend_class_entry *ce = obj->ce;
        if (ce->ce_flags & ZEND_ACC_ENUM) {
            if (ce->num_interfaces != 0
                    && fastjson_json_serializable_ce != NULL
                    && instanceof_function(ce, fastjson_json_serializable_ce)) {
                return dw_probe_depth_fail(ctx);
            }
            if (ce->enum_backing_type == IS_UNDEF) {
                dw_set_error(ctx, FASTJSON_ERROR_NON_BACKED_ENUM,
                    "Non-backed enums have no default serialization");
                return false;
            }
            return dw_probe_depth_member(ctx, zend_enum_fetch_case_value(obj));
        }
        return dw_probe_depth_object(ctx, obj, false);
    }
    default:
        dw_set_error(ctx, FASTJSON_ERROR_UNSUPPORTED_TYPE,
            "Type is not supported");
        return false;
    }
}

static bool dw_probe_depth_ht(fastjson_dw_ctx *ctx, HashTable *ht,
                              zend_refcounted *recursion_rc,
                              bool skip_mangled)
{
    bool guard = !(GC_FLAGS(recursion_rc) & GC_IMMUTABLE);
    if (guard) {
        if (GC_IS_RECURSIVE(recursion_rc)) {
            dw_set_error(ctx, FASTJSON_ERROR_RECURSION, "Recursion detected");
            return false;
        }
        GC_PROTECT_RECURSION(recursion_rc);
    }
    bool member_failed = false;
    zend_string *key;
    zval *item;
    ZEND_HASH_FOREACH_STR_KEY_VAL(ht, key, item) {
        if (skip_mangled && key && ZSTR_LEN(key) > 0
                && ZSTR_VAL(key)[0] == '\0') {
            continue;
        }
        if (Z_TYPE_P(item) == IS_INDIRECT) {
            item = Z_INDIRECT_P(item);
            if (Z_ISUNDEF_P(item)) {
                continue;
            }
        }
        if (key && !dw_probe_depth_key(ctx, ZSTR_VAL(key), ZSTR_LEN(key))) {
            member_failed = true;
            break;
        }
        if (!dw_probe_depth_member(ctx, item)) {
            member_failed = true;
            break;
        }
    } ZEND_HASH_FOREACH_END();
    if (guard) {
        GC_UNPROTECT_RECURSION(recursion_rc);
    }
    return member_failed ? false : dw_probe_depth_fail(ctx);
}

/* serializable_this: obj is the $this that its jsonSerialize() returned, so
 * ext/json walks its properties instead of calling jsonSerialize() again. */
static bool dw_probe_depth_object(fastjson_dw_ctx *ctx, zend_object *obj,
                                  bool serializable_this)
{
    zend_class_entry *ce = obj->ce;
    if ((!serializable_this && ce->num_interfaces != 0
                && fastjson_json_serializable_ce != NULL
                && instanceof_function(ce, fastjson_json_serializable_ce))
            || obj->handlers->get_properties != zend_std_get_properties
            || obj->handlers->get_properties_for != NULL
#if PHP_VERSION_ID >= 80400
            || ce->num_hooked_props != 0
            || zend_object_is_lazy(obj)
#endif
            ) {
        return dw_probe_depth_fail(ctx);
    }
    if (obj->properties != NULL) {
        return dw_probe_depth_ht(ctx, obj->properties,
                                 (zend_refcounted *)obj->properties, true);
    }
    /* Declared properties only, as in the emit fast path. */
    if (GC_IS_RECURSIVE(obj)) {
        dw_set_error(ctx, FASTJSON_ERROR_RECURSION, "Recursion detected");
        return false;
    }
    GC_PROTECT_RECURSION(obj);
    bool member_failed = false;
    zend_property_info **infos = ce->properties_info_table;
    for (int pi = 0; pi < ce->default_properties_count; pi++) {
        zend_property_info *info = infos[pi];
        if (info == NULL || !(info->flags & ZEND_ACC_PUBLIC)) {
            continue;
        }
        zval *item = &obj->properties_table[pi];
        if (Z_ISUNDEF_P(item)) {
            continue;
        }
        if (!dw_probe_depth_key(ctx, ZSTR_VAL(info->name), ZSTR_LEN(info->name))
                || !dw_probe_depth_member(ctx, item)) {
            member_failed = true;
            break;
        }
    }
    GC_UNPROTECT_RECURSION(obj);
    return member_failed ? false : dw_probe_depth_fail(ctx);
}

/* $depth ran out at this container. Partial output keeps truncating the
 * subtree to null (a documented divergence); otherwise report the error
 * ext/json would stop at. */
static zend_never_inline ZEND_COLD bool dw_depth_exceeded(
        fastjson_dw_ctx *ctx, zval *container, bool serializable_this)
{
    if (ctx->partial_output) {
        return dw_partial_or_fail(ctx, FASTJSON_ERROR_DEPTH,
            "Maximum stack depth exceeded", false);
    }
    if (serializable_this) {
        return dw_probe_depth_object(ctx, Z_OBJ_P(container), true);
    }
    return dw_probe_depth_member(ctx, container);
}

/* Arrays build their zval here so the hot emit loop keeps no address-taken
 * local. */
static zend_never_inline ZEND_COLD bool dw_depth_exceeded_ht(
        fastjson_dw_ctx *ctx, HashTable *ht)
{
    zval container;
    ZVAL_ARR(&container, ht);
    return dw_depth_exceeded(ctx, &container, false);
}

/* Keep the error-only discard and pretty-print paths out of the common
 * encoder's register allocation. */
static zend_never_inline bool dw_emit_array(fastjson_dw_ctx *ctx, HashTable *ht,
                                            zend_long remaining_depth,
                                            bool force_object)
{
    if (UNEXPECTED(zend_call_stack_overflowed(EG(stack_limit)))) {
        return dw_partial_or_fail(ctx, FASTJSON_ERROR_DEPTH,
            "Maximum stack depth exceeded", false);
    }
    if (UNEXPECTED(remaining_depth <= 0)) {
        return dw_depth_exceeded_ht(ctx, ht);
    }

    if (ht->nNumOfElements == 0) {
        smart_str_appendl(&ctx->buf, force_object ? "{}" : "[]", 2);
        return true;
    }

    /* Empty arrays are usually the GC_IMMUTABLE singleton; don't flip
     * recursion bits on read-only memory. Immutables cannot be cyclic. */
    bool need_recursion_guard = !(GC_FLAGS(ht) & GC_IMMUTABLE);
    if (need_recursion_guard) {
        if (UNEXPECTED(GC_IS_RECURSIVE(ht))) {
            return dw_partial_or_fail(ctx, FASTJSON_ERROR_RECURSION,
                "Recursion detected", false);
        }
        GC_PROTECT_RECURSION(ht);
    }

    bool as_list = !force_object && zend_array_is_list(ht);
    if (UNEXPECTED(ctx->pretty_print)) {
        return dw_emit_array_slow(ctx, ht, remaining_depth, as_list,
                                  need_recursion_guard);
    }

    zend_long child_depth = remaining_depth - 1;
    if (as_list) {
#if PHP_VERSION_ID >= 80200
        if (UNEXPECTED(!HT_IS_PACKED(ht))) {
            return dw_emit_array_slow(ctx, ht, remaining_depth, true,
                                      need_recursion_guard);
        }
        smart_str_appendc(&ctx->buf, '[');
        zval *p = ht->arPacked;
        zval *end = p + ht->nNumUsed;
        bool first = true;
#if FASTJSON_HAVE_NATIVE_STACK_LIMIT
        /* Packed availability columns often contain only true/false/null.
         * Validate and reserve complete blocks before writing any cells;
         * neither a reference nor an indirect/other value enters the run. */
        while (end - p >= 64) {
            size_t bytes = 0;
            unsigned i = 0;
            for (; i < 64; i++) {
                uint8_t type = Z_TYPE_P(p + i);
                if (type != IS_NULL && type != IS_FALSE && type != IS_TRUE) break;
                bytes += type == IS_FALSE ? 6 : 5; /* comma + literal */
            }
            if (i != 64) break;
            if (UNEXPECTED(fastjson_oom_pending())) {
                ctx->hard_error = true;
                ctx->discard_aborted = true;
                return dw_array_fail(ctx, ht, (uint32_t)(p - ht->arPacked),
                                     child_depth, true, need_recursion_guard);
            }
            fastjson_output_reserve(&ctx->buf, bytes - first);
            if (UNEXPECTED(fastjson_oom_pending())) {
                ctx->hard_error = true;
                ctx->discard_aborted = true;
                return dw_array_fail(ctx, ht, (uint32_t)(p - ht->arPacked),
                                     child_depth, true, need_recursion_guard);
            }
            char *out = ZSTR_VAL(ctx->buf.s) + ZSTR_LEN(ctx->buf.s);
            for (i = 0; i < 64; i++) {
                if (!first) *out++ = ',';
                uint8_t type = Z_TYPE_P(p + i);
                if (type == IS_FALSE) {
                    memcpy(out, "false", 5);
                    out += 5;
                } else {
                    memcpy(out, type == IS_TRUE ? "true" : "null", 4);
                    out += 4;
                }
                first = false;
            }
            ZSTR_LEN(ctx->buf.s) = (size_t)(out - ZSTR_VAL(ctx->buf.s));
            p += 64;
        }
#endif
        for (; p < end; p++) {
            if (UNEXPECTED(Z_TYPE_P(p) == IS_UNDEF)) continue;
            zval *item = p;
            ZVAL_DEREF(item);
#if FASTJSON_HAVE_NATIVE_STACK_LIMIT
            if (Z_TYPE_P(item) == IS_LONG) {
                if (UNEXPECTED(fastjson_oom_pending())) {
                    ctx->hard_error = true;
                    ctx->discard_aborted = true;
                    return dw_array_fail(ctx, ht, (uint32_t)((p + 1) - ht->arPacked),
                                         child_depth, true, need_recursion_guard);
                }
                fastjson_output_reserve(&ctx->buf, FASTJSON_NUM_INT_WORST + 1);
                char *out = ZSTR_VAL(ctx->buf.s) + ZSTR_LEN(ctx->buf.s);
                if (!first) *out++ = ',';
                char *end_num = fastjson_write_i64(out, (int64_t)Z_LVAL_P(item));
                ZSTR_LEN(ctx->buf.s) = (size_t)(end_num - ZSTR_VAL(ctx->buf.s));
                first = false;
                continue;
            }
            if (Z_TYPE_P(item) == IS_STRING
                    && !(ctx->flags & FASTJSON_ENCODE_NUMERIC_CHECK)
                    && EXPECTED(!fastjson_oom_pending())) {
                if (UNEXPECTED(!dw_emit_string_wrapped(ctx, Z_STRVAL_P(item),
                                                       Z_STRLEN_P(item),
                                                       !first, false))) {
                    return dw_array_fail(ctx, ht, (uint32_t)((p + 1) - ht->arPacked),
                                         child_depth, true, need_recursion_guard);
                }
                first = false;
                continue;
            }
#endif
            if (!first) smart_str_appendc(&ctx->buf, ',');
#if FASTJSON_HAVE_NATIVE_STACK_LIMIT
            if (dw_try_emit_simple_scalar(ctx, item)) {
                first = false;
                continue;
            }
#endif
            if (UNEXPECTED(!dw_encode_zval(ctx, item, child_depth))) {
                return dw_array_fail(ctx, ht, (uint32_t)((p + 1) - ht->arPacked),
                                     child_depth, true, need_recursion_guard);
            }
            first = false;
        }
#else
        smart_str_appendc(&ctx->buf, '[');
        Bucket *b = ht->arData;
        Bucket *end = b + ht->nNumUsed;
        bool first = true;
        for (; b < end; b++) {
            if (UNEXPECTED(Z_TYPE(b->val) == IS_UNDEF)) continue;
            zval *item = &b->val;
            ZVAL_DEREF(item);
            if (!first) smart_str_appendc(&ctx->buf, ',');
            if (UNEXPECTED(!dw_encode_zval(ctx, item, child_depth))) {
                return dw_array_fail(ctx, ht, (uint32_t)((b + 1) - ht->arData),
                                     child_depth, true, need_recursion_guard);
            }
            first = false;
        }
#endif
        smart_str_appendc(&ctx->buf, ']');
    } else {
#if PHP_VERSION_ID >= 80200
        if (UNEXPECTED(HT_IS_PACKED(ht))) {
            return dw_emit_array_slow(ctx, ht, remaining_depth, false,
                                      need_recursion_guard);
        }
#endif
        smart_str_appendc(&ctx->buf, '{');
        Bucket *b = ht->arData;
        Bucket *end = b + ht->nNumUsed;
        bool first = true;
        for (; b < end; b++) {
            if (UNEXPECTED(Z_TYPE(b->val) == IS_UNDEF)) continue;
            zval *item = &b->val;
            ZVAL_DEREF(item);
            if (UNEXPECTED(!dw_emit_object_key_sep(ctx, b->key, b->h, !first))) {
                return dw_array_fail(ctx, ht, (uint32_t)((b + 1) - ht->arData),
                                     child_depth, false, need_recursion_guard);
            }
#if FASTJSON_HAVE_NATIVE_STACK_LIMIT
            if (Z_TYPE_P(item) == IS_STRING) {
                if (!(ctx->flags & FASTJSON_ENCODE_NUMERIC_CHECK)
                        && EXPECTED(!fastjson_oom_pending())) {
                    if (UNEXPECTED(!dw_emit_string_wrapped(ctx, Z_STRVAL_P(item),
                                                           Z_STRLEN_P(item),
                                                           false, false))) {
                        return dw_array_fail(ctx, ht, (uint32_t)((b + 1) - ht->arData),
                                             child_depth, false, need_recursion_guard);
                    }
                    first = false;
                    continue;
                }
            } else if (dw_try_emit_simple_scalar(ctx, item)) {
                first = false;
                continue;
            }
#endif
            if (UNEXPECTED(!dw_encode_zval(ctx, item, child_depth))) {
                return dw_array_fail(ctx, ht, (uint32_t)((b + 1) - ht->arData),
                                     child_depth, false, need_recursion_guard);
            }
            first = false;
        }
        smart_str_appendc(&ctx->buf, '}');
    }

    if (need_recursion_guard) GC_UNPROTECT_RECURSION(ht);
    return true;
}

static bool dw_emit_jsonserializable(fastjson_dw_ctx *ctx, zval *zv,
                                     zend_long remaining_depth)
{
    /* Capture the stable object pointer before entering userland. */
    zend_object *obj = Z_OBJ_P(zv);
    fastjson_dw_json_guard guard;
    if (dw_json_guard_is_recursive(&guard, zv)) {
        return dw_partial_or_fail(ctx, FASTJSON_ERROR_RECURSION,
            "Recursion detected", false);
    }
    /* jsonSerialize() can drop every other reference to obj (bug77843). */
    GC_ADDREF(obj);
    dw_json_guard_protect(&guard);

    zend_class_entry *ce = obj->ce;
    zend_function *fn;
    if (EXPECTED(ctx->last_js_ce == ce)) {
        fn = ctx->last_js_fn;
    } else {
        fn = zend_hash_find_ptr(&ce->function_table, fastjson_jsonserialize_str);
        ctx->last_js_ce = ce;
        ctx->last_js_fn = fn;
    }

    zval retval;
    ZVAL_UNDEF(&retval);
    if (EXPECTED(fn != NULL)) {
        zend_call_known_instance_method_with_0_params(fn, obj, &retval);
    } else {
        zend_call_method_with_0_params(obj, ce, NULL, "jsonserialize", &retval);
    }
    ctx->serialize_precision = (int)PG(serialize_precision);
    if (EG(exception)) {
        dw_json_guard_unprotect(&guard);
        zval_ptr_dtor(&retval);
        OBJ_RELEASE(obj);
        return false;
    }

    /* jsonSerialize() adds no container level; its result keeps the object's depth.
     * A $this result emits properties without re-entering jsonSerialize();
     * the property walker supplies its own recursion guard. */
    if (Z_TYPE(retval) == IS_OBJECT && Z_OBJ(retval) == obj) {
        dw_json_guard_unprotect(&guard);
        bool ok;
        if (remaining_depth <= 0) {
            ok = dw_depth_exceeded(ctx, &retval, true);
        } else {
            ok = dw_emit_object_props(ctx, &retval, remaining_depth);
        }
        zval_ptr_dtor(&retval);
        OBJ_RELEASE(obj);
        ctx->serialize_precision = (int)PG(serialize_precision);
        return ok;
    }

    bool ok = dw_encode_zval(ctx, &retval, remaining_depth);
    dw_json_guard_unprotect(&guard);
    zval_ptr_dtor(&retval);
    OBJ_RELEASE(obj);
    ctx->serialize_precision = (int)PG(serialize_precision);
    return ok;
}

static bool dw_emit_object(fastjson_dw_ctx *ctx, zval *zv,
                           zend_long remaining_depth)
{
    if (UNEXPECTED(zend_call_stack_overflowed(EG(stack_limit)))) {
        return dw_partial_or_fail(ctx, FASTJSON_ERROR_DEPTH,
            "Maximum stack depth exceeded", false);
    }
    zend_object *obj = Z_OBJ_P(zv);
    zend_class_entry *ce = obj->ce;
    if (UNEXPECTED(ce->num_interfaces != 0
            && fastjson_json_serializable_ce != NULL
            && instanceof_function(ce, fastjson_json_serializable_ce))) {
        return dw_emit_jsonserializable(ctx, zv, remaining_depth);
    }

    /* JsonSerializable takes precedence even for enums, matching ext/json. */
    if (UNEXPECTED(ce->ce_flags & ZEND_ACC_ENUM)) {
        if (ce->enum_backing_type == IS_UNDEF) {
            return dw_partial_or_fail(ctx, FASTJSON_ERROR_NON_BACKED_ENUM,
                "Non-backed enums have no default serialization", true);
        }
        zval *backing = zend_enum_fetch_case_value(obj);
        return dw_encode_zval(ctx, backing, remaining_depth);
    }

    /* JsonSerializable and backed enums dispatch first because scalar
     * results do not add a container level. */
    if (UNEXPECTED(remaining_depth <= 0)) {
        return dw_depth_exceeded(ctx, zv, false);
    }

    /* Property hooks and nested serializers can detach the walked object. */
    GC_ADDREF(obj);
    zval obj_zv;
    ZVAL_OBJ(&obj_zv, obj);
    bool ok = dw_emit_object_props(ctx, &obj_zv, remaining_depth);
    OBJ_RELEASE(obj);
    ctx->serialize_precision = (int)PG(serialize_precision);
    return ok;
}

/* A lazy proxy's property view points into its real instance, which user code
 * can release mid-walk by resetting the proxy. Call right after
 * zend_get_properties_for(); pair with dw_release_properties(). */
static zend_always_inline zend_object *dw_hold_proxy_instance(zend_object *obj)
{
#if PHP_VERSION_ID >= 80400
    if (UNEXPECTED(zend_object_is_lazy_proxy(obj)
            && zend_lazy_object_initialized(obj) && !EG(exception))) {
        /* Returns the instance without running userland once initialized. */
        zend_object *instance = zend_lazy_object_init(obj);
        if (instance != NULL) {
            GC_ADDREF(instance);
        }
        return instance;
    }
#else
    (void)obj;
#endif
    return NULL;
}

static zend_always_inline void dw_release_properties(HashTable *props,
                                                     zend_object *instance)
{
    zend_release_properties(props);
    if (UNEXPECTED(instance != NULL)) {
        OBJ_RELEASE(instance);
    }
}

/* Encode an object's JSON property view as a `{...}` body, skipping the
 * JsonSerializable / enum dispatch dw_emit_object does up front. Called
 * directly for the jsonSerialize()-returns-$this case, which must emit
 * properties rather than re-invoke jsonSerialize(). */
static bool dw_emit_object_props(fastjson_dw_ctx *ctx, zval *zv,
                                 zend_long remaining_depth)
{
    zend_object *obj = Z_OBJ_P(zv);

    /* Declared-property DTO fast path: avoid materializing obj->properties
     * when the object uses default property storage with no hooks or laziness. */
    if (obj->properties == NULL
            && EXPECTED(obj->handlers->get_properties == zend_std_get_properties)
            && EXPECTED(obj->handlers->get_properties_for == NULL)
#if PHP_VERSION_ID >= 80400
            && EXPECTED(obj->ce->num_hooked_props == 0)
            && EXPECTED(!zend_object_is_lazy(obj))
#endif
        ) {
        if (UNEXPECTED(GC_IS_RECURSIVE(obj))) {
            return dw_partial_or_fail(ctx, FASTJSON_ERROR_RECURSION,
                "Recursion detected", false);
        }
        zend_class_entry *ce = obj->ce;
        int pc = ce->default_properties_count;
        if (pc == 0) {
            smart_str_appendl(&ctx->buf, "{}", 2);
            return true;
        }
        GC_PROTECT_RECURSION(obj);
        bool pretty = ctx->pretty_print;
        zend_long child_depth = remaining_depth - 1;
        smart_str_appendc(&ctx->buf, '{');
        bool first = true;
        bool body_open = false;
        zend_property_info **infos = ce->properties_info_table;
        zval *ptbl = obj->properties_table;
        for (int pi = 0; pi < pc; pi++) {
            zend_property_info *info = infos[pi];
            if (info == NULL || !(info->flags & ZEND_ACC_PUBLIC)) {
                continue;
            }
            zval *item = &ptbl[pi];
            if (Z_ISUNDEF_P(item)) {
                continue;
            }
            ZVAL_DEREF(item);
            if (UNEXPECTED(pretty) && !body_open) {
                ctx->indent_level++;
                body_open = true;
            }
            bool key_ok;
            if (UNEXPECTED(pretty)) {
                dw_emit_separator(ctx, true, first);
                key_ok = dw_emit_object_key(ctx, info->name, 0);
            } else {
                key_ok = dw_emit_object_key_sep(ctx, info->name, 0, !first);
            }
            bool val_ok = false;
            if (EXPECTED(key_ok)) {
#if FASTJSON_HAVE_NATIVE_STACK_LIMIT
                if (Z_TYPE_P(item) == IS_STRING
                        && !(ctx->flags & FASTJSON_ENCODE_NUMERIC_CHECK)
                        && EXPECTED(!fastjson_oom_pending())) {
                    val_ok = dw_emit_string_wrapped(ctx, Z_STRVAL_P(item),
                                                    Z_STRLEN_P(item),
                                                    false, false);
                } else if (dw_try_emit_simple_scalar(ctx, item)) {
                    val_ok = true;
                } else {
                    val_ok = dw_encode_zval(ctx, item, child_depth);
                }
#else
                val_ok = dw_encode_zval(ctx, item, child_depth);
#endif
            }
            if (UNEXPECTED(!val_ok)) {
                if (ctx->hard_error && !ctx->discard_aborted) {
                    if (!dw_discard_declared_props_range(
                            ctx, ce, ptbl, pi + 1, child_depth)) {
                        ctx->discard_aborted = true;
                    }
                }
                GC_UNPROTECT_RECURSION(obj);
                if (body_open) ctx->indent_level--;
                return false;
            }
            first = false;
        }
        if (UNEXPECTED(body_open)) {
            fastjson_append_line(&ctx->buf, false, --ctx->indent_level, '}');
        } else {
            smart_str_appendc(&ctx->buf, '}');
        }
        GC_UNPROTECT_RECURSION(obj);
        return true;
    }

    /* Catch recursion if the object was entered via the fast path and a nested
     * hook later materialized obj->properties before revisiting obj. */
    if (UNEXPECTED(GC_IS_RECURSIVE(obj))) {
        return dw_partial_or_fail(ctx, FASTJSON_ERROR_RECURSION,
            "Recursion detected", false);
    }

    bool custom_props = obj->handlers->get_properties != zend_std_get_properties
        || obj->handlers->get_properties_for != NULL;
#if PHP_VERSION_ID >= 80400
    /* Fetching properties can initialize a ghost and clear its lazy flag. */
    custom_props = custom_props || zend_object_is_lazy(obj);
#endif
    /* The JSON-purpose property view gives engine objects (DateTime,
     * ArrayObject) the property set ext/json sees. Pair it with
     * zend_release_properties() on every exit path. */
    HashTable *props = zend_get_properties_for(zv, ZEND_PROP_PURPOSE_JSON);
    if (UNEXPECTED(custom_props)) {
        ctx->serialize_precision = (int)PG(serialize_precision);
    }
    if (props == NULL) {
        if (EG(exception)) {
            return false;
        }
        smart_str_appendl(&ctx->buf, "{}", 2);
        return true;
    }
    zend_object *instance = dw_hold_proxy_instance(obj);

    zend_refcounted *recursion_rc = (zend_refcounted *)props;
#if PHP_VERSION_ID >= 80400
    if (obj->ce->num_hooked_props != 0) {
        recursion_rc = (zend_refcounted *)obj;
    }
#endif
    bool need_recursion_guard = !(GC_FLAGS(recursion_rc) & GC_IMMUTABLE);
    if (need_recursion_guard) {
        if (GC_IS_RECURSIVE(recursion_rc)) {
            dw_release_properties(props, instance);
            return dw_partial_or_fail(ctx, FASTJSON_ERROR_RECURSION,
                "Recursion detected", false);
        }
        GC_PROTECT_RECURSION(recursion_rc);
    }

    bool pretty = ctx->pretty_print;
    /* Hidden, uninitialized, and hookless virtual properties count but emit
     * nothing. Delay pretty indentation until the first emitted property. */
    smart_str_appendc(&ctx->buf, '{');

    bool first = true;
    bool body_open = false;
    zend_string *key;
    zend_ulong index;
    zval *item;
    ZEND_HASH_FOREACH_KEY_VAL(props, index, key, item) {
        /* Custom property handlers may return mangled private/protected keys. */
        if (key && ZSTR_VAL(key)[0] == '\0' && ZSTR_LEN(key) > 0) {
            continue;
        }
        /* Declared properties use indirect zvals into the object's property table. */
        if (Z_TYPE_P(item) == IS_INDIRECT) {
            item = Z_INDIRECT_P(item);
        }
        /* PHP 8.4 represents hooks as IS_PTR property metadata; retain hook_rv
         * until its value has been encoded. */
        zval hook_rv;
        bool release_hook_rv = false;
        if (Z_TYPE_P(item) == IS_PTR) {
            zend_property_info *info = Z_PTR_P(item);
#if PHP_VERSION_ID >= 80400
            /* ext/json skips virtual properties without a get hook; reading
             * them would return undef or throw. */
            if ((info->flags & ZEND_ACC_VIRTUAL)
                    && (!info->hooks || !info->hooks[ZEND_PROPERTY_HOOK_GET])) {
                continue;
            }
#endif
            ZVAL_UNDEF(&hook_rv);
            zval *hooked = zend_read_property_ex(info->ce, obj,
                                                 info->name, true, &hook_rv);
            ctx->serialize_precision = (int)PG(serialize_precision);
            if (EG(exception)) {
                /* A throwing hook may still own a refcounted hook_rv. */
                zval_ptr_dtor(&hook_rv);
                if (need_recursion_guard) GC_UNPROTECT_RECURSION(recursion_rc);
                if (body_open) ctx->indent_level--;
                dw_release_properties(props, instance);
                return false;
            }
            item = hooked;
            release_hook_rv = true;
        }
        if (Z_ISUNDEF_P(item)) {
            if (release_hook_rv) {
                zval_ptr_dtor(&hook_rv);
                ctx->serialize_precision = (int)PG(serialize_precision);
            }
            continue;
        }
        ZVAL_DEREF(item);
        if (pretty && !body_open) { ctx->indent_level++; body_open = true; }
        dw_emit_separator(ctx, pretty, first);
        if (UNEXPECTED(!dw_emit_object_key(ctx, key, index)
                || !dw_encode_zval(ctx, item, remaining_depth - 1))) {
            if (ctx->hard_error && !ctx->discard_aborted) {
                /* `__z` is pre-advanced by ZEND_HASH_FOREACH_FROM, so it
                 * already names the next element; no +1 here. */
#if PHP_VERSION_ID < 80200
                uint32_t from = (uint32_t)((_p + 1) - __ht->arData);
#else
                uint32_t from = HT_IS_PACKED(__ht)
                    ? (uint32_t)(__z - __ht->arPacked)
                    : (uint32_t)((Bucket *)__z - __ht->arData);
#endif
                if (release_hook_rv) {
                    zval_ptr_dtor(&hook_rv);
                    release_hook_rv = false;
                }
                if (!dw_discard_object_props_range(ctx, obj, props, from,
                        remaining_depth - 1)) {
                    ctx->discard_aborted = true;
                }
            }
            if (release_hook_rv) zval_ptr_dtor(&hook_rv);
            if (need_recursion_guard) GC_UNPROTECT_RECURSION(recursion_rc);
            if (body_open) ctx->indent_level--;
            dw_release_properties(props, instance);
            ctx->serialize_precision = (int)PG(serialize_precision);
            return false;
        }
        if (release_hook_rv) {
            zval_ptr_dtor(&hook_rv);
            ctx->serialize_precision = (int)PG(serialize_precision);
        }
        first = false;
    } ZEND_HASH_FOREACH_END();
    if (body_open) {
        fastjson_append_line(&ctx->buf, false, --ctx->indent_level, '}');
    } else {
        smart_str_appendc(&ctx->buf, '}');
    }

    if (need_recursion_guard) GC_UNPROTECT_RECURSION(recursion_rc);
    dw_release_properties(props, instance);
    return true;
}

static bool dw_discard_string(fastjson_dw_ctx *ctx,
                              const char *s, size_t len)
{
    if (UNEXPECTED(len > (ZSTR_MAX_LEN - 2) / 6)) {
        return dw_fail_too_large(ctx);
    }
    if (FASTJSON_HAS_UTF8_HANDLING_FLAG(ctx->flags)
            || fastjson_utf8_well_formed(s, len)) {
        return true;
    }
    dw_set_error(ctx, FASTJSON_ERROR_UTF8,
        "Malformed UTF-8 characters, possibly incorrectly encoded");
    return false;
}

static bool dw_discard_array_range(fastjson_dw_ctx *ctx, HashTable *ht,
                                   uint32_t from,
                                   zend_long remaining_depth,
                                   bool as_list)
{
    if (from >= ht->nNumUsed) {
        return true;
    }

    if (as_list) {
        ZEND_HASH_FOREACH_FROM(ht, 0, from) {
            zval *item = _z;
            ZVAL_DEREF(item);
            if (!dw_discard_zval(ctx, item, remaining_depth)) {
                return false;
            }
        } ZEND_HASH_FOREACH_END();
    } else {
        zend_string *key;
        zval *item;
        ZEND_HASH_FOREACH_STR_KEY_VAL_FROM(ht, key, item, from) {
            if (key && !dw_discard_string(
                    ctx, ZSTR_VAL(key), ZSTR_LEN(key))) {
                return false;
            }
            ZVAL_DEREF(item);
            if (!dw_discard_zval(ctx, item, remaining_depth)) {
                return false;
            }
        } ZEND_HASH_FOREACH_END();
    }
    return true;
}

static bool dw_discard_array(fastjson_dw_ctx *ctx, HashTable *ht,
                             zend_long remaining_depth, bool force_object)
{
    if (UNEXPECTED(zend_call_stack_overflowed(EG(stack_limit)))) {
        return dw_partial_or_fail(ctx, FASTJSON_ERROR_DEPTH,
            "Maximum stack depth exceeded", false);
    }
    if (remaining_depth <= 0) {
        return dw_depth_exceeded_ht(ctx, ht);
    }

    bool need_recursion_guard = !(GC_FLAGS(ht) & GC_IMMUTABLE);
    if (need_recursion_guard) {
        if (GC_IS_RECURSIVE(ht)) {
            return dw_partial_or_fail(ctx, FASTJSON_ERROR_RECURSION,
                "Recursion detected", false);
        }
        GC_PROTECT_RECURSION(ht);
    }

    bool as_list = !force_object && zend_array_is_list(ht);
    bool ok = dw_discard_array_range(
        ctx, ht, 0, remaining_depth - 1, as_list);
    if (need_recursion_guard) GC_UNPROTECT_RECURSION(ht);
    return ok;
}

static bool dw_discard_object_property(fastjson_dw_ctx *ctx,
                                       zend_object *obj,
                                       zend_string *key,
                                       zval *item,
                                       zend_long remaining_depth)
{
    (void)obj;
    if (key && ZSTR_LEN(key) > 0 && ZSTR_VAL(key)[0] == '\0') {
        return true;
    }
    if (Z_TYPE_P(item) == IS_INDIRECT) {
        item = Z_INDIRECT_P(item);
    }

    /* Re-entering getters could repeat side effects or mask the hard error. */
    if (Z_TYPE_P(item) == IS_PTR) {
        return true;
    }

    if (Z_ISUNDEF_P(item)) {
        return true;
    }
    if (key && !dw_discard_string(ctx, ZSTR_VAL(key), ZSTR_LEN(key))) {
        return false;
    }

    ZVAL_DEREF(item);
    return dw_discard_zval(ctx, item, remaining_depth);
}

static bool dw_discard_object_props_range(fastjson_dw_ctx *ctx,
                                          zend_object *obj,
                                          HashTable *props,
                                          uint32_t from,
                                          zend_long remaining_depth)
{
    if (from >= props->nNumUsed) {
        return true;
    }
    zend_string *key;
    zval *item;
    ZEND_HASH_FOREACH_STR_KEY_VAL_FROM(props, key, item, from) {
        if (!dw_discard_object_property(
                ctx, obj, key, item, remaining_depth)) {
            return false;
        }
    } ZEND_HASH_FOREACH_END();
    return true;
}

static bool dw_discard_object_props(fastjson_dw_ctx *ctx, zval *zv,
                                    zend_long remaining_depth)
{
    zend_object *obj = Z_OBJ_P(zv);
    if (UNEXPECTED(GC_IS_RECURSIVE(obj))) {
        return dw_partial_or_fail(ctx, FASTJSON_ERROR_RECURSION,
            "Recursion detected", false);
    }
    HashTable *props = zend_get_properties_for(zv, ZEND_PROP_PURPOSE_JSON);
    if (props == NULL) {
        return !EG(exception);
    }
    zend_object *instance = dw_hold_proxy_instance(obj);

    zend_refcounted *recursion_rc = (zend_refcounted *)props;
#if PHP_VERSION_ID >= 80400
    if (obj->ce->num_hooked_props != 0) {
        recursion_rc = (zend_refcounted *)obj;
    }
#endif
    bool need_recursion_guard = !(GC_FLAGS(recursion_rc) & GC_IMMUTABLE);
    if (need_recursion_guard) {
        if (GC_IS_RECURSIVE(recursion_rc)) {
            dw_release_properties(props, instance);
            return dw_partial_or_fail(ctx, FASTJSON_ERROR_RECURSION,
                "Recursion detected", false);
        }
        GC_PROTECT_RECURSION(recursion_rc);
    }

    bool ok = dw_discard_object_props_range(
        ctx, obj, props, 0, remaining_depth - 1);
    if (need_recursion_guard) GC_UNPROTECT_RECURSION(recursion_rc);
    dw_release_properties(props, instance);
    return ok;
}

static bool dw_discard_jsonserializable(fastjson_dw_ctx *ctx, zval *zv,
                                        zend_long remaining_depth)
{
    /* Do not re-enter serializers during discard: side effects or exceptions
     * could replace the recorded error. */
    (void)ctx;
    (void)zv;
    (void)remaining_depth;
    return true;
}

static bool dw_discard_object(fastjson_dw_ctx *ctx, zval *zv,
                              zend_long remaining_depth)
{
    if (UNEXPECTED(zend_call_stack_overflowed(EG(stack_limit)))) {
        return dw_partial_or_fail(ctx, FASTJSON_ERROR_DEPTH,
            "Maximum stack depth exceeded", false);
    }
    if (fastjson_json_serializable_ce != NULL
            && instanceof_function(Z_OBJCE_P(zv),
                                   fastjson_json_serializable_ce)) {
        return dw_discard_jsonserializable(ctx, zv, remaining_depth);
    }
    if (Z_OBJCE_P(zv)->ce_flags & ZEND_ACC_ENUM) {
        if (Z_OBJCE_P(zv)->enum_backing_type == IS_UNDEF) {
            return dw_partial_or_fail(ctx, FASTJSON_ERROR_NON_BACKED_ENUM,
                "Non-backed enums have no default serialization", true);
        }
        zval *backing = zend_enum_fetch_case_value(Z_OBJ_P(zv));
        return dw_discard_zval(ctx, backing, remaining_depth);
    }
    if (remaining_depth <= 0) {
        return dw_depth_exceeded(ctx, zv, false);
    }
    /* A lazy-object initializer can drop the last reference to the object. */
    zend_object *obj = Z_OBJ_P(zv);
    GC_ADDREF(obj);
    zval obj_zv;
    ZVAL_OBJ(&obj_zv, obj);
    bool ok = dw_discard_object_props(ctx, &obj_zv, remaining_depth);
    OBJ_RELEASE(obj);
    return ok;
}

static bool dw_discard_zval_inner(fastjson_dw_ctx *ctx, zval *zv,
                                  zend_long remaining_depth)
{
    switch (Z_TYPE_P(zv)) {
    case IS_NULL:
    case IS_TRUE:
    case IS_FALSE:
    case IS_LONG:
        return true;
    case IS_DOUBLE:
        /* Discard-found INF must not overwrite the recorded hard error. */
        if (!isfinite(Z_DVAL_P(zv)) && !ctx->hard_error) {
            dw_set_error(ctx, FASTJSON_ERROR_INF_OR_NAN,
                "Inf and NaN cannot be JSON encoded");
        }
        return true;
    case IS_STRING: {
        if (ctx->flags & FASTJSON_ENCODE_NUMERIC_CHECK) {
            const char *s = Z_STRVAL_P(zv);
            size_t slen = Z_STRLEN_P(zv);
            if (slen > 0) {
                unsigned char c0 = (unsigned char)s[0];
                if (!isspace(c0) && c0 != '-' && c0 != '+'
                        && c0 != '.' && !isdigit(c0)) {
                    goto discard_string;
                }
            }
            zend_long lval;
            double dval;
            uint8_t t = is_numeric_string(s, slen, &lval, &dval, 0);
            if (t == IS_LONG || (t == IS_DOUBLE && isfinite(dval))) {
                return true;
            }
        }
discard_string:
        return dw_discard_string(ctx, Z_STRVAL_P(zv), Z_STRLEN_P(zv));
    }
    case IS_ARRAY: {
        bool force_object = (ctx->flags & FASTJSON_ENCODE_FORCE_OBJECT) != 0;
        zval arr_copy;
        ZVAL_COPY(&arr_copy, zv);
        bool ok = dw_discard_array(ctx, Z_ARRVAL(arr_copy), remaining_depth,
                                   force_object);
        zval_ptr_dtor_nogc(&arr_copy);
        return ok;
    }
    case IS_OBJECT:
        return dw_discard_object(ctx, zv, remaining_depth);
    case IS_REFERENCE:
        ZVAL_DEREF(zv);
        return dw_discard_zval(ctx, zv, remaining_depth);
    default:
        return dw_partial_or_fail(ctx, FASTJSON_ERROR_UNSUPPORTED_TYPE,
            "Type is not supported", false);
    }
}

static bool dw_discard_zval(fastjson_dw_ctx *ctx, zval *zv,
                            zend_long remaining_depth)
{
#if !FASTJSON_HAVE_NATIVE_STACK_LIMIT
    if (ctx->call_depth >= 1024) {
        return dw_partial_or_fail(ctx, FASTJSON_ERROR_DEPTH,
            "Maximum stack depth exceeded", false);
    }
    ctx->call_depth++;
    bool ok = dw_discard_zval_inner(ctx, zv, remaining_depth);
    ctx->call_depth--;
    return ok;
#else
    return dw_discard_zval_inner(ctx, zv, remaining_depth);
#endif
}

static bool dw_encode_zval_inner(fastjson_dw_ctx *ctx, zval *zv,
                                 zend_long remaining_depth)
{
    switch (Z_TYPE_P(zv)) {
    case IS_NULL:
        smart_str_appendl(&ctx->buf, "null", 4);
        return true;
    case IS_TRUE:
        smart_str_appendl(&ctx->buf, "true", 4);
        return true;
    case IS_FALSE:
        smart_str_appendl(&ctx->buf, "false", 5);
        return true;
    case IS_LONG:
        dw_emit_long(ctx, Z_LVAL_P(zv));
        return true;
    case IS_DOUBLE:
        return dw_emit_double(ctx, Z_DVAL_P(zv));
    case IS_STRING: {
        /* Overflow-to-INF remains a string under NUMERIC_CHECK (bug64695). */
        if (ctx->flags & FASTJSON_ENCODE_NUMERIC_CHECK) {
            const char *s = Z_STRVAL_P(zv);
            size_t slen = Z_STRLEN_P(zv);
            if (slen > 0) {
                unsigned char c0 = (unsigned char)s[0];
                /* is_numeric_string() accepts leading whitespace. */
                if (!isspace(c0) && c0 != '-' && c0 != '+'
                        && c0 != '.' && !isdigit(c0)) {
                    goto emit_string;
                }
            }
            zend_long lval;
            double dval;
            uint8_t t = is_numeric_string(s, slen, &lval, &dval, 0);
            if (t == IS_LONG) {
                dw_emit_long(ctx, lval);
                return true;
            }
            if (t == IS_DOUBLE && isfinite(dval)) {
                return dw_emit_double(ctx, dval);
            }
            /* fall through to string emission */
        }
emit_string:
        return dw_emit_string(ctx, Z_STRVAL_P(zv), Z_STRLEN_P(zv));
    }
    case IS_ARRAY: {
        bool force_object = (ctx->flags & FASTJSON_ENCODE_FORCE_OBJECT) != 0;
        /* Force copy-on-write if a nested serializer mutates this array through
         * an alias; in-place reallocation would invalidate the hash cursor. */
        HashTable *ht = Z_ARRVAL_P(zv);
        bool immutable = (GC_FLAGS(ht) & GC_IMMUTABLE) != 0;
        if (!immutable) GC_ADDREF(ht);
        bool ok = dw_emit_array(ctx, ht, remaining_depth, force_object);
        if (!immutable && !GC_DELREF(ht)) {
            zend_array_destroy(ht);
            ctx->serialize_precision = (int)PG(serialize_precision);
        }
        return ok;
    }
    case IS_OBJECT:
        return dw_emit_object(ctx, zv, remaining_depth);
    case IS_REFERENCE:
        ZVAL_DEREF(zv);
        return dw_encode_zval(ctx, zv, remaining_depth);
    default:
        return dw_partial_or_fail(ctx, FASTJSON_ERROR_UNSUPPORTED_TYPE,
            "Type is not supported", false);
    }
}

static bool dw_encode_zval(fastjson_dw_ctx *ctx, zval *zv,
                           zend_long remaining_depth)
{
    if (UNEXPECTED(fastjson_oom_pending())) {
        /* Stop without partial output or the discard walk. */
        ctx->hard_error = true;
        ctx->discard_aborted = true;
        return false;
    }
#if !FASTJSON_HAVE_NATIVE_STACK_LIMIT
    /* JsonSerializable and reference chains can recurse without consuming
     * JSON container depth. Keep those paths bounded on PHP/platforms where
     * Zend cannot report the native stack limit. */
    if (ctx->call_depth >= 1024) {
        return dw_partial_or_fail(ctx, FASTJSON_ERROR_DEPTH,
            "Maximum stack depth exceeded", false);
    }
    ctx->call_depth++;
    bool ok = dw_encode_zval_inner(ctx, zv, remaining_depth);
    ctx->call_depth--;
    return ok;
#else
    return dw_encode_zval_inner(ctx, zv, remaining_depth);
#endif
}

zend_string *fastjson_directwrite_encode(zval *value, zend_long flags,
                                         zend_long depth,
                                         fastjson_error_state *error_state)
{
    /* Entry points reject a $depth outside the int range with ValueError. */
    ZEND_ASSERT(fastjson_depth_fits_int(depth));
    switch (Z_TYPE_P(value)) {
    case IS_NULL:
        fastjson_error_state_clear(error_state);
        return ZSTR_KNOWN(ZEND_STR_NULL_LOWERCASE);
    case IS_FALSE:
        fastjson_error_state_clear(error_state);
        return ZSTR_KNOWN(ZEND_STR_FALSE);
    case IS_TRUE:
        fastjson_error_state_clear(error_state);
#if PHP_VERSION_ID >= 80200
        return ZSTR_KNOWN(ZEND_STR_TRUE);
#else
        return zend_string_init("true", 4, 0);
#endif
    case IS_LONG:
        fastjson_error_state_clear(error_state);
        return zend_long_to_str(Z_LVAL_P(value));
    default:
        break;
    }

    fastjson_dw_ctx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.flags = flags;
    ctx.yflags = fastjson_translate_write_flags(flags, false);
    ctx.serialize_precision = (int)PG(serialize_precision);
    ctx.partial_output = (flags & FASTJSON_ENCODE_PARTIAL_OUTPUT_ON_ERROR) != 0;
    ctx.pretty_print = (flags & FASTJSON_ENCODE_PRETTY_PRINT) != 0;
    fastjson_error_state_clear(&ctx.error);

    smart_str_alloc(&ctx.buf, FASTJSON_SMART_STR_INIT_CAP, 0);

    bool ok = dw_encode_zval(&ctx, value, depth);
    *error_state = ctx.error;

    if (!ok || ctx.hard_error) {
        smart_str_free(&ctx.buf);
        return NULL;
    }

    return fastjson_finish_output(&ctx.buf);
}
