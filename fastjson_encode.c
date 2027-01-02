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

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "php.h"
#include "php_streams.h"
#include "ext/standard/file.h"
#include "Zend/zend_exceptions.h"
#include "php_fastjson.h"
#include "fastjson_arginfo.h"

/* Run direct-write encode and publish encode_err under the throw contract.
 * Returns the encoded string, or NULL on failure. When EG(exception) is
 * set (userland throw or JsonException in throw_mode), the caller must
 * RETURN_THROWS(); otherwise RETURN_FALSE. */
static zend_string *fastjson_do_encode(
    zval *value, zend_long flags, zend_long depth,
    bool throw_mode, const fastjson_error_state *saved_err,
    fastjson_error_state *encode_err, const char *throw_fallback)
{
    zend_string *zs = fastjson_directwrite_encode(value, flags, depth,
                                                   encode_err);
    if (UNEXPECTED(EG(exception))) {
        if (zs != NULL) {
            zend_string_release(zs);
        }
        if (!throw_mode) {
            fastjson_restore_error_state(encode_err);
        }
        return NULL;
    }
    /* Publish this invocation's outcome so nested userland encodes cannot
     * leak their error state: non-throw reports the invocation result,
     * throw-mode restores the entry state on success (failures throw with
     * the entry state restored by fastjson_throw_error). */
    fastjson_restore_error_state(throw_mode ? saved_err : encode_err);
    /* The final writer allocation can queue OOM yet return complete bytes.
     * Do not hand those bytes to the stream-opening path. */
    if (UNEXPECTED(fastjson_oom_pending())) {
        if (zs != NULL) zend_string_release(zs);
        return NULL;
    }
    if (zs != NULL) {
        return zs;
    }
    if (throw_mode && !fastjson_oom_pending()) {
        fastjson_throw_error(encode_err->code, encode_err->msg,
                             throw_fallback, saved_err);
    }
    return NULL;
}

/* The encoder stores $depth as an int, so a wider value would silently
 * narrow to an unrelated limit. Rejected before any error state is touched,
 * matching json_encode(). In-range values, including 0 and negatives, keep
 * failing at the first container instead. */
static bool fastjson_encode_depth_in_range(zend_long depth, uint32_t argno)
{
    if (UNEXPECTED(!fastjson_depth_fits_int(depth))) {
        zend_argument_value_error(argno, "must be between %d and %d",
                                  INT_MIN, INT_MAX);
        return false;
    }
    return true;
}

PHP_FUNCTION(fastjson_encode)
{
    zval *value;
    zend_long flags = 0;
    zend_long depth = 512;

    ZEND_PARSE_PARAMETERS_START(1, 3)
        Z_PARAM_ZVAL(value)
        Z_PARAM_OPTIONAL
        Z_PARAM_LONG(flags)
        Z_PARAM_LONG(depth)
    ZEND_PARSE_PARAMETERS_END();

    if (!fastjson_encode_depth_in_range(depth, 3)) {
        RETURN_THROWS();
    }

    bool throw_mode = (flags & FASTJSON_ENCODE_THROW_ON_ERROR) != 0
        && !(flags & FASTJSON_ENCODE_PARTIAL_OUTPUT_ON_ERROR);
    fastjson_error_state saved_err;
    fastjson_throw_mode_init(throw_mode, &saved_err);

    fastjson_error_state encode_err;
    zend_string *zs = fastjson_do_encode(value, flags, depth, throw_mode,
                                         &saved_err, &encode_err,
                                         "fastjson_encode failed");
    if (zs == NULL) {
        if (EG(exception)) {
            RETURN_THROWS();
        }
        RETURN_FALSE;
    }
    RETURN_STR(zs);
}

/* Stream open can invoke a user wrapper or a filter constructor. Release the
 * already encoded bytes and restore the outer state if the callback bails. */
static php_stream *fastjson_open_encode_stream(const char *path,
                                               php_stream_context *context,
                                               zend_string *zs,
                                               const fastjson_error_state *operation_err)
{
    php_stream *stream = NULL;
    zend_try {
        stream = php_stream_open_wrapper_ex(path, "wb", 0, NULL, context);
    } zend_catch {
        zend_string_release(zs);
        fastjson_restore_error_state(operation_err);
        zend_bailout();
    } zend_end_try();
    return stream;
}

/* Closing can call a wrapper or flush a filter, even after a write bailout. */
static int fastjson_close_encode_stream(php_stream *stream, volatile bool *bailed)
{
    volatile int result = -1;
    zend_try {
        result = php_stream_close(stream);
    } zend_catch {
        *bailed = true;
    } zend_end_try();
    return result;
}

PHP_FUNCTION(fastjson_file_encode)
{
    char *path;
    size_t path_len;
    zval *value;
    zend_long flags = 0;
    zend_long depth = 512;

    ZEND_PARSE_PARAMETERS_START(2, 4)
        Z_PARAM_PATH(path, path_len)
        Z_PARAM_ZVAL(value)
        Z_PARAM_OPTIONAL
        Z_PARAM_LONG(flags)
        Z_PARAM_LONG(depth)
    ZEND_PARSE_PARAMETERS_END();

    if (!fastjson_encode_depth_in_range(depth, 4)) {
        RETURN_THROWS();
    }

    bool throw_mode = (flags & FASTJSON_ENCODE_THROW_ON_ERROR) != 0
        && !(flags & FASTJSON_ENCODE_PARTIAL_OUTPUT_ON_ERROR);
    fastjson_error_state saved_err;
    fastjson_throw_mode_init(throw_mode, &saved_err);

    /* Encode first; only touch the filesystem once we have bytes to write. */
    fastjson_error_state encode_err;
    zend_string *zs = fastjson_do_encode(value, flags, depth, throw_mode,
                                         &saved_err, &encode_err,
                                         "fastjson_file_encode failed");
    if (zs == NULL) {
        if (EG(exception)) {
            RETURN_THROWS();
        }
        RETURN_FALSE;
    }

    /* Omit REPORT_ERRORS; open_basedir warnings still come from the wrapper.
     * I/O failures return false and set last_error without a JsonException. */
    php_stream_context *context = php_stream_context_from_zval(NULL, 0);
    const fastjson_error_state *operation_err = throw_mode ? &saved_err : &encode_err;
    php_stream *stream = fastjson_open_encode_stream(path, context, zs, operation_err);
    if (stream == NULL) {
        zend_string_release(zs);
        /* A userspace stream wrapper's open() may have thrown; propagate
         * that rather than masking it (and never RETURN_FALSE with an
         * exception still pending). */
        if (EG(exception)) {
            fastjson_restore_error_state(throw_mode ? &saved_err : &encode_err);
            RETURN_THROWS();
        }
        fastjson_set_error_code(FASTJSON_ERROR_SYNTAX,
                                "Failed to open file for writing");
        RETURN_FALSE;
    }
    /* Resource references and NO_FCLOSE do not block pclose(). Defer stream
     * destruction during callbacks until the owned close below. */
    stream->in_free = 1;
    uint32_t no_fclose = stream->flags & PHP_STREAM_FLAG_NO_FCLOSE;
    stream->flags |= PHP_STREAM_FLAG_NO_FCLOSE;
    bool wrote_all = false;
    int flush_res = 0;
    volatile bool bailed = false;
    zend_try {
        /* php_stream_write may short-write (userspace wrappers report any
         * count), so loop to completion; a <= 0 return means no progress. */
        size_t total = ZSTR_LEN(zs);
        size_t done = 0;
        while (done < total) {
            ssize_t n = php_stream_write(stream, ZSTR_VAL(zs) + done,
                                         total - done);
            if (n <= 0) {
                break;
            }
            if ((size_t)n >= total - done) {
                done = total;
                break;
            }
            done += (size_t)n;
        }
        wrote_all = (done == total);
        /* Closing a stream flushes it, but older PHP versions discard that
         * flush result. Check it explicitly before close so buffered write
         * failures cannot be reported as successful file encodes. */
        bool can_flush = true;
        if (php_stream_is(stream, PHP_STREAM_IS_USERSPACE)
                && Z_TYPE(stream->wrapperdata) == IS_OBJECT) {
            zend_class_entry *ce = Z_OBJCE(stream->wrapperdata);
            /* stream_flush is optional. PHP reports its absence as a flush
             * failure too; magic __call implementations still need checking. */
            can_flush = ce->__call != NULL || zend_hash_str_exists(
                &ce->function_table, "stream_flush", sizeof("stream_flush") - 1);
        }
        if (wrote_all && can_flush && !EG(exception)) {
            flush_res = php_stream_flush(stream);
        }
    } zend_catch {
        bailed = true;
    } zend_end_try();
    stream->flags = (stream->flags & ~PHP_STREAM_FLAG_NO_FCLOSE) | no_fclose;
    stream->in_free = 0;
    if (bailed) {
        fastjson_restore_error_state(operation_err);
    }
    int close_res = fastjson_close_encode_stream(stream, &bailed);
    zend_string_release(zs);
    if (bailed) {
        fastjson_restore_error_state(operation_err);
        zend_bailout();
    }
    if (EG(exception)) {
        fastjson_restore_error_state(throw_mode ? &saved_err : &encode_err);
        RETURN_THROWS();
    }
    if (!wrote_all || flush_res != 0 || close_res != 0) {
        fastjson_set_error_code(FASTJSON_ERROR_SYNTAX,
                                "Failed to write file");
        RETURN_FALSE;
    }
    fastjson_restore_error_state(throw_mode ? &saved_err : &encode_err);
    RETURN_TRUE;
}
