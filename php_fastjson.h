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

#ifndef PHP_FASTJSON_H
#define PHP_FASTJSON_H

#define PHP_FASTJSON_VERSION "0.12.0"

extern zend_module_entry fastjson_module_entry;
#define phpext_fastjson_ptr &fastjson_module_entry

#include "php.h"
#include "Zend/zend_smart_str.h"

/* Native stack checks require PHP 8.3+ and detectable platform stack bounds. */
#if PHP_VERSION_ID >= 80300 && defined(ZEND_CHECK_STACK_LIMIT)
#include "Zend/zend_call_stack.h"
#define FASTJSON_HAVE_NATIVE_STACK_LIMIT 1
#else
#define zend_call_stack_overflowed(limit) (0)
#define FASTJSON_HAVE_NATIVE_STACK_LIMIT 0
#endif

/* Match ext/json's error values without registering its constant names. */
#define FASTJSON_ERROR_NONE              0
#define FASTJSON_ERROR_DEPTH             1
#define FASTJSON_ERROR_STATE_MISMATCH    2
#define FASTJSON_ERROR_CTRL_CHAR         3
#define FASTJSON_ERROR_SYNTAX            4
#define FASTJSON_ERROR_UTF8              5
#define FASTJSON_ERROR_RECURSION         6
#define FASTJSON_ERROR_INF_OR_NAN        7
#define FASTJSON_ERROR_UNSUPPORTED_TYPE  8
#define FASTJSON_ERROR_INVALID_PROPERTY_NAME 9
#define FASTJSON_ERROR_UTF16             10
#define FASTJSON_ERROR_NON_BACKED_ENUM   11

/* Encode and decode share ext/json's UTF-8 flag bits. */
#define FASTJSON_INVALID_UTF8_IGNORE          (1 << 20)
#define FASTJSON_INVALID_UTF8_SUBSTITUTE      (1 << 21)

/* Flag values match ext/json's JSON_* constants. */
#define FASTJSON_ENCODE_HEX_TAG               (1 << 0)
#define FASTJSON_ENCODE_HEX_AMP               (1 << 1)
#define FASTJSON_ENCODE_HEX_APOS              (1 << 2)
#define FASTJSON_ENCODE_HEX_QUOT              (1 << 3)
#define FASTJSON_ENCODE_FORCE_OBJECT          (1 << 4)
#define FASTJSON_ENCODE_NUMERIC_CHECK         (1 << 5)
#define FASTJSON_ENCODE_UNESCAPED_SLASHES     (1 << 6)
#define FASTJSON_ENCODE_PRETTY_PRINT          (1 << 7)
#define FASTJSON_ENCODE_UNESCAPED_UNICODE     (1 << 8)
#define FASTJSON_ENCODE_PARTIAL_OUTPUT_ON_ERROR (1 << 9)
#define FASTJSON_ENCODE_PRESERVE_ZERO_FRACTION (1 << 10)
#define FASTJSON_ENCODE_INVALID_UTF8_IGNORE   FASTJSON_INVALID_UTF8_IGNORE
#define FASTJSON_ENCODE_INVALID_UTF8_SUBSTITUTE FASTJSON_INVALID_UTF8_SUBSTITUTE
#define FASTJSON_ENCODE_THROW_ON_ERROR        (1 << 22)

#define FASTJSON_DECODE_OBJECT_AS_ARRAY       (1 << 0)
#define FASTJSON_DECODE_BIGINT_AS_STRING      (1 << 1)
#define FASTJSON_DECODE_INVALID_UTF8_IGNORE   FASTJSON_INVALID_UTF8_IGNORE
#define FASTJSON_DECODE_INVALID_UTF8_SUBSTITUTE FASTJSON_INVALID_UTF8_SUBSTITUTE
#define FASTJSON_DECODE_THROW_ON_ERROR        (1 << 22)
/* JSONC comments, trailing commas, and a leading UTF-8 BOM; outside ext/json's bits. */
#define FASTJSON_DECODE_RELAXED               (1 << 23)

/* Without ext/json, use Fastjson\JsonException and leave JsonSerializable NULL. */
extern zend_class_entry *fastjson_json_exception_ce;
extern zend_class_entry *fastjson_json_serializable_ce;
extern zend_string *fastjson_jsonserialize_str;

ZEND_BEGIN_MODULE_GLOBALS(fastjson)
    zend_long last_err_code;
    /* Borrowed string literal; NULL reports "No error". */
    const char *last_err_msg;
    /* Byte offset (-1 = unavailable), then 1-based line/column (0 = unknown). */
    zend_long last_err_pos;
    zend_long last_err_line;
    zend_long last_err_col;
    /* Request-scoped decode key cache, cleared lazily via its used-slot list. */
    void *key_cache;
    bool key_cache_in_use;
ZEND_END_MODULE_GLOBALS(fastjson)

ZEND_EXTERN_MODULE_GLOBALS(fastjson)

#define FASTJSON_G(v) ZEND_MODULE_GLOBALS_ACCESSOR(fastjson, v)

#if defined(ZTS) && defined(COMPILE_DL_FASTJSON)
ZEND_TSRMLS_CACHE_EXTERN()
#endif

/* Engines that define ZEND_HAS_OOM() (PHP 8.2.35+, 8.3.36+, 8.4.27+, 8.5.12+,
 * and 8.6) do not bail out of the allocation that
 * crosses memory_limit: it succeeds, the error is queued, and the engine
 * raises it once the internal call returns. A loop that keeps allocating
 * after that reaches the hard limit (twice memory_limit by default), where
 * the engine ends the process with _exit() and no shutdown. Loops that grow
 * with the input stop on this check; any error they report is replaced by
 * the memory-limit fatal error. */
static zend_always_inline bool fastjson_oom_pending(void)
{
#ifdef ZEND_HAS_OOM
    return ZEND_HAS_OOM();
#else
    return false;
#endif
}

#include "yyjson.h"

typedef struct {
    zend_long code;
    const char *msg;
    zend_long pos;
    zend_long line;
    zend_long col;
} fastjson_error_state;

static zend_always_inline void fastjson_error_state_clear(
    fastjson_error_state *state)
{
    state->code = FASTJSON_ERROR_NONE;
    state->msg = NULL;
    state->pos = -1;
    state->line = 0;
    state->col = 0;
}

static zend_always_inline void fastjson_error_state_set(
    fastjson_error_state *state, zend_long code, const char *msg)
{
    state->code = code;
    state->msg = msg;
    state->pos = -1;
    state->line = 0;
    state->col = 0;
}

/* Direct-write encoder entry point (fastjson_directwrite.c).
 * Returns the encoded zend_string on success (caller owns it), or NULL on
 * unrecoverable error. `error_state` receives this invocation's outcome so
 * nested callbacks cannot replace the outer operation's final error. */
zend_string *fastjson_directwrite_encode(zval *value, zend_long flags,
                                         zend_long depth,
                                         fastjson_error_state *error_state);

/* Translate a yyjson read code into the matching ext/json JSON_ERROR_*
 * int. SUCCESS -> NONE; INVALID_STRING -> UTF8 (yyjson's signal for bad
 * UTF-8 inside a JSON string); everything else -> SYNTAX. */
zend_long fastjson_translate_read_code(yyjson_read_code yy);

/* Translate fastjson encode $flags to yyjson write flags: escape
 * slashes/unicode unless the UNESCAPED_* bits are set. When with_pretty
 * is true, PRETTY_PRINT maps to YYJSON_WRITE_PRETTY (yyjson-writer
 * callers); the direct-write encoder passes false and emits pretty
 * output itself. Defined in fastjson_directwrite.c; shared so
 * fastjson_pointer_set does not re-derive the mapping. */
yyjson_write_flag fastjson_translate_write_flags(zend_long php_flags,
                                                 bool with_pretty);

static zend_always_inline void fastjson_clear_error(void)
{
    FASTJSON_G(last_err_code) = FASTJSON_ERROR_NONE;
    FASTJSON_G(last_err_msg) = NULL;
    FASTJSON_G(last_err_pos) = -1;
    FASTJSON_G(last_err_line) = 0;
    FASTJSON_G(last_err_col) = 0;
}

/* Record a FASTJSON_ERROR_* code directly (no read-code translation). msg is
 * NULL or a string literal and is never freed. Clears the source-location
 * fields because the errors recorded here have no source byte offset. Every
 * caller (git grep fastjson_set_error_code) records one of: depth errors
 * (nesting limit or C stack limit) and invalid property names from the decode
 * walker in fastjson_walk.inc, built as fastjson_yyval_to_zval() and
 * fastjson_yyval_to_zval_sanitize(); file open, read or write failures in
 * fastjson_file_decode() and fastjson_file_encode(); encode errors from the
 * direct writer; depth errors from fastjson_validate() and
 * fastjson_merge_patch(); invalid property names in fastjson_merge_patch();
 * the fj_splice_errors entries and the "fastjson_pointer_set write failed"
 * fallback of the JSON Pointer functions; the "fastjson_merge_patch failed"
 * fallback; and the yyjson read error in fastjson_file_decode() when the
 * file cannot be rewound for the exact-location retry. */
static zend_always_inline void fastjson_set_error_code(zend_long code,
                                                       const char *msg)
{
    FASTJSON_G(last_err_code) = code;
    FASTJSON_G(last_err_msg) = msg;
    FASTJSON_G(last_err_pos) = -1;
    FASTJSON_G(last_err_line) = 0;
    FASTJSON_G(last_err_col) = 0;
}

static zend_always_inline void fastjson_save_error_state(
    fastjson_error_state *state)
{
    state->code = FASTJSON_G(last_err_code);
    state->msg = FASTJSON_G(last_err_msg);
    state->pos = FASTJSON_G(last_err_pos);
    state->line = FASTJSON_G(last_err_line);
    state->col = FASTJSON_G(last_err_col);
}

static zend_always_inline void fastjson_restore_error_state(
    const fastjson_error_state *state)
{
    FASTJSON_G(last_err_code) = state->code;
    FASTJSON_G(last_err_msg) = state->msg;
    FASTJSON_G(last_err_pos) = state->pos;
    FASTJSON_G(last_err_line) = state->line;
    FASTJSON_G(last_err_col) = state->col;
}

/* Non-throw argument-validation failures must leave last_error as NONE. */
static zend_always_inline void fastjson_throw_mode_init(
    bool throw_mode, fastjson_error_state *saved)
{
    fastjson_save_error_state(saved);
    if (!throw_mode) {
        fastjson_clear_error();
    }
}

void fastjson_throw_error(zend_long code, const char *msg,
                          const char *fallback_msg,
                          const fastjson_error_state *saved_err);
void fastjson_throw_current_error(const char *fallback_msg,
                                  const fastjson_error_state *saved_err);
void fastjson_throw_read_error(const yyjson_read_err *err,
                               const fastjson_error_state *saved_err);

/* Record a yyjson read error with its translated code, verbatim message,
 * err->pos, and the 1-based line/column yyjson_locate_pos maps it to over
 * [json, json_len). Use at read-error sites that still have the source
 * buffer, so fastjson_last_error_pos/info can report the location. */
void fastjson_set_read_error(const char *json, size_t json_len,
                             const yyjson_read_err *err);

/* Returns true if `s` contains an unquoted Inf, Infinity, or NaN
 * literal token (case-insensitive). The overflow-retry parse uses it to
 * reject inputs that mix overflow with a literal ext/json rejects. */
bool fastjson_input_has_inf_nan_literal(const char *s, size_t len,
                                        bool allow_comments);

/* Returns true if the bytes starting at s[pos] form a valid UTF-8
 * sequence: ASCII, or a complete and well-formed 2/3/4-byte
 * sequence with no overlong, surrogate, or out-of-range encodings.
 * Gates the parse-error UTF-8 reclassification: yyjson reports any
 * unexpected character as a syntax error, but ext/json distinguishes
 * valid-UTF-8-but-not-JSON (SYNTAX) from malformed UTF-8 (UTF8). */
bool fastjson_byte_is_valid_utf8_start(const char *s, size_t len, size_t pos);

/* Side selector for fastjson_sanitize_utf8. ext/json's encoder and
 * decoder differ in two compatibility-relevant ways:
 *
 *   FJ_SAN_ENCODE: matches json_encode. When IGNORE and SUBSTITUTE
 *     are both set, IGNORE wins (invalid bytes dropped). On
 *     SUBSTITUTE alone, the advance-on-invalid count follows
 *     php_next_utf8_char's maximal-ill-formed-subpart rule (UTR-36
 *     strategy 2), so a malformed 4-byte sequence like F0 80 80 A
 *     produces ONE U+FFFD.
 *
 *   FJ_SAN_DECODE: matches json_decode. When IGNORE and SUBSTITUTE
 *     are both set, SUBSTITUTE wins. On SUBSTITUTE, every invalid
 *     byte that breaks the UTF-8 state machine produces ONE U+FFFD
 *     (so F0 80 80 yields THREE U+FFFDs).
 *
 * The asymmetry is ext/json's; fastjson mirrors it byte-for-byte. */
typedef enum {
    FJ_SAN_ENCODE,
    FJ_SAN_DECODE,
} fj_sanitize_mode;

/* Sanitize a byte string under JSON_INVALID_UTF8_IGNORE /
 * JSON_INVALID_UTF8_SUBSTITUTE semantics. Returns a newly-emalloc'd
 * NUL-terminated buffer; the caller must efree() it. The resulting
 * length, excluding the terminator, is written to *out_len. Returns NULL
 * when a deferred memory-limit error prevents repair. */
char *fastjson_sanitize_utf8(const char *s, size_t len, zend_long flags,
                             fj_sanitize_mode mode, size_t *out_len);

/* Direct zend_string* variant for decode-side sanitization; returns NULL when
 * a pending OOM aborts allocation. */
zend_string *fastjson_sanitize_utf8_zstr(const char *s, size_t len,
                                         zend_long flags,
                                         fj_sanitize_mode mode);

/* Returns true if `s[0..len)` is well-formed UTF-8 by the same
 * per-codepoint rules fastjson_sanitize_utf8 uses to detect bad bytes
 * (no overlongs, no surrogates, no out-of-range, no truncated trails).
 * Single pass, no allocation. The IGNORE / SUBSTITUTE decode path uses it
 * to skip the sanitize alloc+copy on clean input, the common case. */
bool fastjson_utf8_well_formed(const char *s, size_t len);

#if PHP_VERSION_ID >= 80400
/* A frameless handler receives compiled variables by pointer. Coercing one
 * argument can run userland (__toString, an error handler) that reassigns
 * another argument's variable, so when any argument needs coercion, pin all
 * of them before coercing any. `pin` must be true unless every argument
 * already has the exact type its parser takes; those run no user code and
 * stay borrowed. */
#define FJ_FLF_PIN(pin, arg_num, tmp) \
    zval tmp; \
    if (UNEXPECTED(pin)) { \
        ZVAL_COPY(&tmp, arg ## arg_num); \
        arg ## arg_num = &tmp; \
    }
#define FJ_FLF_STR(arg_num, dest) \
    if (UNEXPECTED(!zend_parse_arg_str_ex(arg ## arg_num, &dest, \
            /* null_check */ false, arg_num, /* frameless */ true))) { \
        zend_wrong_parameter_type_error(arg_num, Z_EXPECTED_STRING, \
                                        arg ## arg_num); \
        goto flf_clean; \
    }
#endif

#include "fastjson_internal.h"

/* Bound adversarial pointer walks even without a caller-supplied depth limit. */
#define FASTJSON_POINTER_MAX_SEGMENTS 4096

/* Resolve a pointer, failing with FJ_SPLICE_DEPTH_FAIL when a nonzero
 * depth_limit is reached (the gate fastjson_pointer_plan_init applies).
 * Always enforce FASTJSON_POINTER_MAX_SEGMENTS. pointer_get passes $depth;
 * pointer_exists passes 0 to apply only the cap. Keys use decode-side UTF-8
 * flags when matching segments. */
fj_splice_status fastjson_pointer_resolve_limited(yyjson_val *root,
                                                  const char *pointer,
                                                  size_t pointer_len,
                                                  size_t depth_limit,
                                                  zend_long flags,
                                                  yyjson_val **target);

#endif /* PHP_FASTJSON_H */
