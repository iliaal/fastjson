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

/*
 * Template body for the recursive immutable yyjson_val -> zval decode walker.
 * #included with FJ_WALK_NAME set to the function name and FJ_WALK_SANITIZE
 * set to a literal 0 or 1 so the fast (0) instantiation omits sanitize-only
 * code.
 *
 * Ownership / depth notes:
 *  - Every refcounted zval written into `out` is owned by `out`; callers
 *    transfer it into a bucket via zend_hash_*_update or into return_value.
 *  - On failure `out` may be a partial array/object; the caller's
 *    zval_ptr_dtor frees partially built children exactly once.
 *  - remaining_depth follows ext/json's json_decode convention: a top-level
 *    scalar at depth 1 is allowed; a container needs depth >= 2.
 *  - like is NULL or a finished value from the same position in an earlier
 *    sibling. It is owned by the partly built result, only read here, and
 *    predicts keys and string values: a wrong guess costs a comparison.
 */

static zend_always_inline bool FJ_WALK_STR_NAME(yyjson_val *val,
                                                zend_long flags, zval *out)
{
    const char *raw = yyjson_get_str(val);
    size_t raw_len = yyjson_get_len(val);
#if FJ_WALK_SANITIZE
    if (UNEXPECTED(yyjson_get_tag(val) & YYJSON_RESERVED_INVALID_UNICODE)) {
        zend_string *zs = fastjson_sanitize_utf8_zstr(raw, raw_len, flags,
                                                      FJ_SAN_DECODE);
        if (UNEXPECTED(zs == NULL)) {
            ZVAL_NULL(out);
            return false;
        }
        ZVAL_STR(out, zs);
        return true;
    }
#else
    (void)flags;
#endif
    /* Avoid ZVAL_STRINGL_FAST: PHP 8.4.28+ routes zend_string_init_fast()
     * through zend_string_finit() -> _safe_emalloc(len, 1, 32), which adds
     * +8 B to 7/8 of allocated strings compared to zend_string_init(). */
    if (EXPECTED(raw_len > 1)) {
        ZVAL_STRINGL(out, raw, raw_len);
    } else if (raw_len == 0) {
        ZVAL_EMPTY_STRING(out);
    } else {
        ZVAL_INTERNED_STR(out, ZSTR_CHAR((unsigned char)raw[0]));
    }
    return true;
}

static zend_always_inline bool FJ_WALK_LEAF_NAME(const fj_walk_ctx *wctx,
                                                 yyjson_val *val,
                                                 zend_long remaining_depth,
                                                 const zval *like, zval *out)
{
    switch (yyjson_get_type(val)) {
    case YYJSON_TYPE_NULL:
        ZVAL_NULL(out);
        return true;
    case YYJSON_TYPE_BOOL:
        ZVAL_BOOL(out, yyjson_get_bool(val));
        return true;
    case YYJSON_TYPE_NUM:
        fj_num_to_zval(val, wctx->flags, out);
        return true;
    case YYJSON_TYPE_STR:
#if !FJ_WALK_SANITIZE
        /* Matching siblings are already retained by the output. Reuse a
         * medium-sized string only after checking its length and all bytes. */
        if (like != NULL && Z_TYPE_P(like) == IS_STRING && wctx->share != NULL) {
            size_t len = yyjson_get_len(val);
            if (len >= 4 && len <= 128 && len == Z_STRLEN_P(like)
                    && memcmp(Z_STRVAL_P(like), yyjson_get_str(val), len) == 0) {
                ZVAL_STR_COPY(out, Z_STR_P(like));
                return true;
            }
        }
#endif
        return FJ_WALK_STR_NAME(val, wctx->flags, out);
    case YYJSON_TYPE_RAW:
        fj_raw_to_zval(val, out);
        return true;
    default:
        return FJ_WALK_NAME(wctx, val, remaining_depth, like, out);
    }
}

static bool FJ_WALK_NAME(const fj_walk_ctx *wctx, yyjson_val *val,
                         zend_long remaining_depth, const zval *like,
                         zval *out)
{
    if (UNEXPECTED(remaining_depth <= 0)) {
        fastjson_set_error_code(FASTJSON_ERROR_DEPTH,
                                "Maximum stack depth exceeded");
        ZVAL_NULL(out);
        return false;
    }

    yyjson_type t = yyjson_get_type(val);

    switch (t) {
    case YYJSON_TYPE_NULL:
        ZVAL_NULL(out);
        return true;

    case YYJSON_TYPE_BOOL:
        ZVAL_BOOL(out, yyjson_get_bool(val));
        return true;

    case YYJSON_TYPE_NUM:
        fj_num_to_zval(val, wctx->flags, out);
        return true;

    case YYJSON_TYPE_RAW:
        fj_raw_to_zval(val, out);
        return true;

    case YYJSON_TYPE_STR:
        return FJ_WALK_STR_NAME(val, wctx->flags, out);

    case YYJSON_TYPE_ARR: {
        if (UNEXPECTED(zend_call_stack_overflowed(EG(stack_limit)))) {
            fastjson_set_error_code(FASTJSON_ERROR_DEPTH,
                                    "Maximum stack depth exceeded");
            ZVAL_NULL(out);
            return false;
        }
        if (UNEXPECTED(remaining_depth <= 1)) {
            fastjson_set_error_code(FASTJSON_ERROR_DEPTH,
                                    "Maximum stack depth exceeded");
            ZVAL_NULL(out);
            return false;
        }
        size_t n = yyjson_arr_size(val);
        if (n == 0) {
            ZVAL_EMPTY_ARRAY(out);
            return true;
        }
        array_init_size(out, (uint32_t)n);
        zend_hash_real_init_packed(Z_ARRVAL_P(out));
        yyjson_val *first = yyjson_arr_get_first(val);
#if !FJ_WALK_SANITIZE
        /* Sample a grouped or alternating column before using result-owned
         * strings. Flat layout is required for direct element addresses. */
        if (n >= 16
                && (yyjson_is_str(first) || yyjson_is_str(first + 1))
                && unsafe_yyjson_arr_is_flat(val)) {
            /* Missing readings do not disprove a repeated string pattern.
             * Sample at most eight cells, stopping at any other type. */
            /* yyjson_get_len(NULL) is zero, so missing sample cells
             * cannot pass the nonzero width checks below. */
            yyjson_val *sample[4] = {NULL};
            size_t sampled = 0;
            for (size_t i = 0; i < 8 && sampled < 4; i++) {
                yyjson_val *item = first + i;
                if (yyjson_is_str(item)) {
                    sample[sampled++] = item;
                } else if (!yyjson_is_null(item)) {
                    break;
                }
            }
            size_t width = yyjson_get_len(sample[0]);
            if (width >= 4 && width <= 128 && yyjson_get_len(sample[1]) == width) {
                const char *a = yyjson_get_str(sample[0]);
                const char *b = yyjson_get_str(sample[1]);
                bool grouped = memcmp(a, b, width) == 0;
                bool alternating = !grouped
                    && yyjson_get_len(sample[2]) == width && yyjson_get_len(sample[3]) == width
                    && memcmp(a, yyjson_get_str(sample[2]), width) == 0
                    && memcmp(b, yyjson_get_str(sample[3]), width) == 0;
                if (grouped || alternating) {
                    zend_string *last = NULL; /* borrowed from the packed output */
                    zend_string *previous = NULL;
                    /* The sampled width predicts the cache, not the whole
                     * column. Retain the generic walk's immediate predictor
                     * for other widths and the first value of a sibling. */
                    zval adjacent;
                    ZVAL_UNDEF(&adjacent);
                    fj_like_first_item(like, &adjacent);
                    bool fill_ok = true;
                    ZEND_HASH_FILL_PACKED(Z_ARRVAL_P(out)) {
                        for (size_t i = 0; i < n; i++) {
                            if (UNEXPECTED(fastjson_oom_pending())) {
                                fill_ok = false;
                                break;
                            }
                            yyjson_val *item = first + i;
                            zval child;
                            bool sampled_width = yyjson_is_str(item)
                                && yyjson_get_len(item) == width;
                            if (sampled_width && last != NULL
                                    && memcmp(ZSTR_VAL(last), yyjson_get_str(item), width) == 0) {
                                ZVAL_STR_COPY(&child, last);
                            } else if (sampled_width && previous != NULL
                                    && memcmp(ZSTR_VAL(previous), yyjson_get_str(item), width) == 0) {
                                ZVAL_STR_COPY(&child, previous);
                            } else {
                                if (UNEXPECTED(!FJ_WALK_LEAF_NAME(wctx, item,
                                                                   remaining_depth - 1,
                                                                   &adjacent, &child))) {
                                    zval_ptr_dtor(&child);
                                    fill_ok = false;
                                    break;
                                }
                                if (sampled_width) {
                                    if (alternating) previous = last;
                                    last = Z_STR(child);
                                }
                            }
                            ZVAL_COPY_VALUE(&adjacent, &child);
                            ZEND_HASH_FILL_ADD(&child);
                        }
                    } ZEND_HASH_FILL_END();
                    return fill_ok;
                }
            }
        }
#endif
        /* A flat array has one yyjson_val per element, including empty
         * containers. Sample four direct-fill scalar types (NULL, BOOL, NUM,
         * contiguous in yyjson's type tags) instead of requiring the same
         * type: nullable metric and availability columns often mix them. */
        bool scalar_prefix = false;
        if (n >= 16 && unsafe_yyjson_arr_is_flat(val)) {
            scalar_prefix = true;
            for (size_t i = 0; i < 4; i++) {
                yyjson_type type = unsafe_yyjson_get_type(first + i);
                if (type < YYJSON_TYPE_NULL || type > YYJSON_TYPE_NUM) {
                    scalar_prefix = false;
                    break;
                }
            }
        }
        if (scalar_prefix) {
            yyjson_val *item = first;
            bool fill_ok = true;
#if !FJ_WALK_SANITIZE
            /* The prefix is scalar, but later strings may repeat. Preserve
             * the generic walk's immediately preceding string predictor. */
            zval previous_string;
            ZVAL_UNDEF(&previous_string);
#endif
            ZEND_HASH_FILL_PACKED(Z_ARRVAL_P(out)) {
                for (size_t i = 0; i < n; i++, item++) {
                    if (UNEXPECTED(fastjson_oom_pending())) {
                        fill_ok = false;
                        break;
                    }
                    /* Fill packed scalar values directly where possible. */
                    uint8_t tag = unsafe_yyjson_get_tag(item);
                    if (tag == (YYJSON_TYPE_NUM | YYJSON_SUBTYPE_REAL)) {
                        ZEND_HASH_FILL_SET_DOUBLE(unsafe_yyjson_get_real(item));
                        ZEND_HASH_FILL_NEXT();
                        continue;
                    }
                    if (tag == (YYJSON_TYPE_NUM | YYJSON_SUBTYPE_UINT)) {
                        uint64_t u = unsafe_yyjson_get_uint(item);
                        if (EXPECTED(u <= (uint64_t)ZEND_LONG_MAX)) {
                            ZEND_HASH_FILL_SET_LONG((zend_long)u);
                            ZEND_HASH_FILL_NEXT();
                            continue;
                        }
                    } else if (tag == (YYJSON_TYPE_NUM | YYJSON_SUBTYPE_SINT)) {
                        int64_t s = unsafe_yyjson_get_sint(item);
#if SIZEOF_ZEND_LONG >= 8
                        ZEND_HASH_FILL_SET_LONG((zend_long)s);
                        ZEND_HASH_FILL_NEXT();
                        continue;
#else
                        if (EXPECTED(s >= ZEND_LONG_MIN)) {
                            ZEND_HASH_FILL_SET_LONG((zend_long)s);
                            ZEND_HASH_FILL_NEXT();
                            continue;
                        }
#endif
                    }
                    if ((tag & YYJSON_TYPE_MASK) == YYJSON_TYPE_BOOL) {
                        zval literal = {0};
                        ZVAL_BOOL(&literal, unsafe_yyjson_get_bool(item));
                        ZEND_HASH_FILL_ADD(&literal);
                        continue;
                    }
                    if (tag == YYJSON_TYPE_NULL) {
                        ZEND_HASH_FILL_SET_NULL();
                        ZEND_HASH_FILL_NEXT();
                        continue;
                    }
                    zval child;
                    const zval *like_item = NULL;
#if !FJ_WALK_SANITIZE
                    if (i > 0 && yyjson_is_str(item - 1)) {
                        like_item = &previous_string;
                    }
#endif
                    if (UNEXPECTED(!FJ_WALK_LEAF_NAME(wctx, item,
                                                     remaining_depth - 1,
                                                     like_item, &child))) {
                        zval_ptr_dtor(&child);
                        fill_ok = false;
                        break;
                    }
#if !FJ_WALK_SANITIZE
                    if (yyjson_is_str(item)) {
                        ZVAL_COPY_VALUE(&previous_string, &child);
                    }
#endif
                    ZEND_HASH_FILL_ADD(&child);
                }
            } ZEND_HASH_FILL_END();
            return fill_ok;
        }
        yyjson_val *item;
        yyjson_arr_iter iter;
        yyjson_arr_iter_init(val, &iter);
        zend_long child_depth = remaining_depth - 1;
        bool fill_ok = true;
        /* Borrowed copy of the item before the current one. */
        zval previous;
        ZVAL_UNDEF(&previous);
        fj_like_first_item(like, &previous);
        ZEND_HASH_FILL_PACKED(Z_ARRVAL_P(out)) {
            while ((item = yyjson_arr_iter_next(&iter))) {
                if (UNEXPECTED(fastjson_oom_pending())) {
                    fill_ok = false;
                    break;
                }
                zval child;
                if (UNEXPECTED(!FJ_WALK_LEAF_NAME(wctx, item, child_depth,
                                                  &previous, &child))) {
                    zval_ptr_dtor(&child);
                    fill_ok = false;
                    break;
                }
                ZVAL_COPY_VALUE(&previous, &child);
                ZEND_HASH_FILL_ADD(&child);
            }
        } ZEND_HASH_FILL_END();
        return fill_ok;
    }

    case YYJSON_TYPE_OBJ: {
        if (UNEXPECTED(zend_call_stack_overflowed(EG(stack_limit)))) {
            fastjson_set_error_code(FASTJSON_ERROR_DEPTH,
                                    "Maximum stack depth exceeded");
            ZVAL_NULL(out);
            return false;
        }
        if (UNEXPECTED(remaining_depth <= 1)) {
            fastjson_set_error_code(FASTJSON_ERROR_DEPTH,
                                    "Maximum stack depth exceeded");
            ZVAL_NULL(out);
            return false;
        }
        size_t n = yyjson_obj_size(val);
        bool assoc = wctx->assoc;
        if (n == 0) {
            if (assoc) {
                ZVAL_EMPTY_ARRAY(out);
            } else {
                object_init(out);
            }
            return true;
        }
        HashTable *ht;
        if (assoc) {
            array_init_size(out, (uint32_t)n);
            ht = Z_ARRVAL_P(out);
        } else {
            object_init(out);
            ht = zend_new_array((uint32_t)n);
            zend_hash_real_init_mixed(ht);
            Z_OBJ_P(out)->properties = ht;
        }
        /* Skip key sharing on wide map-like objects (n > 64) whose keys are
         * typically unique; avoids polluting the cache and saves probe work. */
        fj_key_cache *obj_share = (n <= 64 && wctx->share != NULL
                                   && !wctx->share->off)
            ? wctx->share : NULL;
        zend_long child_depth = remaining_depth - 1;
        const Bucket *twin_next, *twin_end;
        fj_like_members(like, &twin_next, &twin_end);
        yyjson_val *key;
        yyjson_obj_iter iter;
        yyjson_obj_iter_init(val, &iter);
        while ((key = yyjson_obj_iter_next(&iter))) {
            if (UNEXPECTED(fastjson_oom_pending())) {
                return false;
            }
            yyjson_val *vval = yyjson_obj_iter_get_val(key);
            const char *kstr = yyjson_get_str(key);
            size_t klen = yyjson_get_len(key);
            const char *use_key = kstr;
            size_t use_klen = klen;
#if FJ_WALK_SANITIZE
            bool key_owned = false;
            if (UNEXPECTED(yyjson_get_tag(key) & YYJSON_RESERVED_INVALID_UNICODE)) {
                use_key = fastjson_sanitize_utf8(kstr, klen, wctx->flags,
                                                 FJ_SAN_DECODE, &use_klen);
                if (UNEXPECTED(fastjson_oom_pending())) {
                    efree((char *)use_key);
                    return false;
                }
                key_owned = true;
            }
#endif
            /* While the members repeat the sibling's names in its order, no
             * name can be a duplicate, so they need no hashing or lookup. */
            const Bucket *twin = NULL;
            if (twin_next != twin_end) {
                if (twin_next->key != NULL
                        && ZSTR_LEN(twin_next->key) == use_klen
                        && memcmp(ZSTR_VAL(twin_next->key), use_key, use_klen) == 0) {
                    twin = twin_next++;
                } else {
                    twin_next = twin_end;
                }
            }
            zval child;
            if (UNEXPECTED(!FJ_WALK_LEAF_NAME(wctx, vval, child_depth,
                                              twin != NULL ? &twin->val : NULL,
                                              &child))) {
#if FJ_WALK_SANITIZE
                if (key_owned) efree((char *)use_key);
#endif
                zval_ptr_dtor(&child);
                return false;
            }
            if (twin != NULL) {
                /* The table was sized for every member of this object. */
                if (HT_FLAGS(ht) & HASH_FLAG_UNINITIALIZED) {
                    zend_hash_real_init_mixed(ht);
                }
                _zend_hash_append(ht, twin->key, &child);
#if FJ_WALK_SANITIZE
                if (key_owned) efree((char *)use_key);
#endif
                continue;
            }
            /* After the value, as ext/json's parser adds a member only once
             * its value is parsed: a depth error inside the value wins. */
            if (!assoc && UNEXPECTED(use_klen > 0 && use_key[0] == '\0')) {
#if FJ_WALK_SANITIZE
                if (key_owned) efree((char *)use_key);
#endif
                zval_ptr_dtor(&child);
                fastjson_set_error_code(FASTJSON_ERROR_INVALID_PROPERTY_NAME,
                    "The decoded property name is invalid");
                return false;
            }
            fj_insert_obj_member(ht, obj_share, assoc, use_key, use_klen,
                                 &child);
#if FJ_WALK_SANITIZE
            if (key_owned) efree((char *)use_key);
#endif
        }
        return true;
    }

    default:
        ZVAL_NULL(out);
        return true;
    }
}
