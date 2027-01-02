// --------------------------------------------------
//   Project: ProX Programming Language (ProXPL)
//   Author:  ProgrammerKR
//   Created: 2025-12-25  |  Upgraded: 2026-04-27
//   Copyright © 2025. ProXentix India Pvt. Ltd.  All rights reserved.
// --------------------------------------------------

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <limits.h>

#include "../../include/common.h"
#include "../../include/vm.h"
#include "../../include/value.h"
#include "../../include/object.h"
#include "../../include/memory.h"

extern VM vm;

static void defineModuleFn(ObjModule* module, const char* name, NativeFn fn) {
    ObjString* nameObj = copyString(name, (int)strlen(name));
    push(&vm, OBJ_VAL(nameObj));
    push(&vm, OBJ_VAL(newNative(fn)));
    tableSet(&module->exports, nameObj, peek(&vm, 0));
    pop(&vm);
    pop(&vm);
}

// Helper: push list item (avoids GC race)
static void list_append(ObjList* list, Value val) {
    if (list->capacity < list->count + 1) {
        int old = list->capacity;
        list->capacity = GROW_CAPACITY(old);
        list->items = GROW_ARRAY(&vm, Value, list->items, old, list->capacity);
    }
    list->items[list->count++] = val;
}

// ---------- map(list, fn) ----------

// Generic sequence accessors (defined with the global zip /
// enumerate / sorted section below; declared here so the
// callback-based natives above can share them).
static int seqLen(Value coll);
static bool seqElement(Value coll, int i, Value* out);

// Calls fn(args) whether fn is a native function or a ProXPL
// closure. (Earlier versions only invoked natives and silently
// skipped closures, so map/filter/any/all/reduce returned
// identity/passthrough results for user functions.) Returns 1 on
// success (*out set), 0 when fn is not callable at all (callers
// keep their legacy fallback), -1 when the call itself failed
// (the error has been raised; the caller bails out). Stack
// height is restored on every path.
static int callProxFn(Value fn, int argCount, Value* args, Value* out) {
    if (IS_NATIVE(fn)) {
        *out = AS_NATIVE(fn)(argCount, args);
        return 1;
    }
    if (!IS_CLOSURE(fn)) return 0;
    // Drive the VM synchronously until the closure frame returns
    // (callValue alone only pushes a frame for the run loop).
    return vmCallSync(&vm, fn, argCount, args, out) ? 1 : -1;
}

static Value native_col_map(int argCount, Value* args) {
    if (argCount < 2) return NIL_VAL;
    int n = seqLen(args[0]);
    if (n < 0) return NIL_VAL;
    Value fn = args[1];

    ObjList* result = newList();
    push(&vm, OBJ_VAL(result));

    for (int i = 0; i < n; i++) {
        Value item = NIL_VAL;
        seqElement(args[0], i, &item);
        Value mapped = item;
        int cr = callProxFn(fn, 1, &item, &mapped);
        if (cr < 0) { if (!vm.exceptionUnwoundOuter) pop(&vm); return NIL_VAL; }
        list_append(result, mapped);
    }

    return pop(&vm);
}

// ---------- filter(list, fn) ----------
static Value native_col_filter(int argCount, Value* args) {
    if (argCount < 2) return NIL_VAL;
    int n = seqLen(args[0]);
    if (n < 0) return NIL_VAL;
    Value fn = args[1];

    ObjList* result = newList();
    push(&vm, OBJ_VAL(result));

    for (int i = 0; i < n; i++) {
        Value item = NIL_VAL;
        seqElement(args[0], i, &item);
        Value r;
        int cr = callProxFn(fn, 1, &item, &r);
        if (cr < 0) { if (!vm.exceptionUnwoundOuter) pop(&vm); return NIL_VAL; }
        bool keep = (cr == 0) ? true : !isFalsey(r);
        if (keep) list_append(result, item);
    }

    return pop(&vm);
}

// ---------- reduce(list, fn, initial) ----------
static Value native_col_reduce(int argCount, Value* args) {
    if (argCount < 3) return NIL_VAL;
    int n = seqLen(args[0]);
    if (n < 0) return NIL_VAL;
    Value fn  = args[1];
    Value acc = args[2];

    push(&vm, acc); // root the accumulator across callbacks
    for (int i = 0; i < n; i++) {
        Value item = NIL_VAL;
        seqElement(args[0], i, &item);
        Value pair[2] = { acc, item };
        Value next;
        int cr = callProxFn(fn, 2, pair, &next);
        if (cr < 0) { if (!vm.exceptionUnwoundOuter) pop(&vm); return NIL_VAL; }
        if (cr == 1) {
            acc = next;
            vm.stackTop[-1] = acc;
        }
    }

    return pop(&vm);
}

// ---------- flatten(list) ----------
static Value native_col_flatten(int argCount, Value* args) {
    if (argCount < 1 || !IS_LIST(args[0])) return NIL_VAL;
    ObjList* result = newList();
    push(&vm, OBJ_VAL(result));

    ObjList* src = AS_LIST(args[0]);
    for (int i = 0; i < src->count; i++) {
        Value item = src->items[i];
        if (IS_LIST(item)) {
            ObjList* inner = AS_LIST(item);
            for (int j = 0; j < inner->count; j++) {
                list_append(result, inner->items[j]);
            }
        } else {
            list_append(result, item);
        }
    }

    return pop(&vm);
}

// ---------- zip(a, b) -> list of [a[i], b[i]] ----------
static Value native_col_zip(int argCount, Value* args) {
    if (argCount < 2 || !IS_LIST(args[0]) || !IS_LIST(args[1])) return NIL_VAL;
    ObjList* a = AS_LIST(args[0]);
    ObjList* b = AS_LIST(args[1]);
    int n = a->count < b->count ? a->count : b->count;

    ObjList* result = newList();
    push(&vm, OBJ_VAL(result));

    for (int i = 0; i < n; i++) {
        ObjList* pair = newList();
        push(&vm, OBJ_VAL(pair));
        list_append(pair, a->items[i]);
        list_append(pair, b->items[i]);
        list_append(result, OBJ_VAL(pair));
        pop(&vm); // pair
    }

    return pop(&vm);
}

// ---------- range(start, stop, step) ----------
Value native_col_range(int argCount, Value* args) {
    double start = 0, stop = 0, step = 1;
    if (argCount == 1 && IS_NUMBER(args[0])) {
        stop = AS_NUMBER(args[0]);
    } else if (argCount >= 2 && IS_NUMBER(args[0]) && IS_NUMBER(args[1])) {
        start = AS_NUMBER(args[0]);
        stop  = AS_NUMBER(args[1]);
        if (argCount >= 3 && IS_NUMBER(args[2])) step = AS_NUMBER(args[2]);
    } else {
        return NIL_VAL;
    }
    if (!isfinite(start) || !isfinite(stop) || !isfinite(step) || step == 0.0) {
        return NIL_VAL;
    }

    ObjList* result = newList();
    push(&vm, OBJ_VAL(result));

    const int maxSteps = 10000000;
    int steps = 0;
    if (step > 0) {
        for (double v = start; v < stop && steps < maxSteps; steps++) {
            list_append(result, NUMBER_VAL(v));
            double next = v + step;
            if (next <= v) break;
            v = next;
        }
    } else {
        for (double v = start; v > stop && steps < maxSteps; steps++) {
            list_append(result, NUMBER_VAL(v));
            double next = v + step;
            if (next >= v) break;
            v = next;
        }
    }

    return pop(&vm);
}

// ---------- slice(list, start, end) ----------
static Value native_col_slice(int argCount, Value* args) {
    if (argCount < 3 || !IS_LIST(args[0]) || !IS_NUMBER(args[1]) || !IS_NUMBER(args[2])) return NIL_VAL;
    ObjList* src = AS_LIST(args[0]);
    double rawStart = AS_NUMBER(args[1]);
    double rawEnd   = AS_NUMBER(args[2]);
    int start = (rawStart <= 0.0) ? 0 : (rawStart >= (double)src->count ? src->count : (int)rawStart);
    int end   = (rawEnd <= 0.0)   ? 0 : (rawEnd >= (double)src->count   ? src->count : (int)rawEnd);
    if (end < start) end = start;

    ObjList* result = newList();
    push(&vm, OBJ_VAL(result));
    for (int i = start; i < end; i++) list_append(result, src->items[i]);
    return pop(&vm);
}

// ---------- concat(a, b) ----------
static Value native_col_concat(int argCount, Value* args) {
    if (argCount < 2 || !IS_LIST(args[0]) || !IS_LIST(args[1])) return NIL_VAL;
    ObjList* a = AS_LIST(args[0]);
    ObjList* b = AS_LIST(args[1]);

    ObjList* result = newList();
    push(&vm, OBJ_VAL(result));
    for (int i = 0; i < a->count; i++) list_append(result, a->items[i]);
    for (int i = 0; i < b->count; i++) list_append(result, b->items[i]);
    return pop(&vm);
}

// ---------- sum(list) ----------
static Value native_col_sum(int argCount, Value* args) {
    if (argCount < 1) return NUMBER_VAL(0);
    if (IS_TENSOR(args[0])) {
        ObjTensor* tensor = AS_TENSOR(args[0]);
        double tensorTotal = 0;
        if (tensor->data != NULL) {
            for (int i = 0; i < tensor->size; i++) tensorTotal += tensor->data[i];
        }
        return NUMBER_VAL(tensorTotal);
    }
    if (!IS_LIST(args[0])) return NUMBER_VAL(0);
    ObjList* list = AS_LIST(args[0]);
    double total = 0;
    for (int i = 0; i < list->count; i++) {
        if (IS_NUMBER(list->items[i])) total += AS_NUMBER(list->items[i]);
    }
    return NUMBER_VAL(total);
}

// ---------- any(list, fn) ----------
static Value native_col_any(int argCount, Value* args) {
    if (argCount < 2) return BOOL_VAL(false);
    int n = seqLen(args[0]);
    if (n < 0) return BOOL_VAL(false);
    Value fn = args[1];
    for (int i = 0; i < n; i++) {
        Value item = NIL_VAL;
        seqElement(args[0], i, &item);
        Value r;
        int cr = callProxFn(fn, 1, &item, &r);
        if (cr < 0) return BOOL_VAL(false);
        if (cr == 1 && !isFalsey(r)) return BOOL_VAL(true);
    }
    return BOOL_VAL(false);
}

// ---------- all(list, fn) ----------
static Value native_col_all(int argCount, Value* args) {
    if (argCount < 2) return BOOL_VAL(false);
    int n = seqLen(args[0]);
    if (n < 0) return BOOL_VAL(false);
    Value fn = args[1];
    for (int i = 0; i < n; i++) {
        Value item = NIL_VAL;
        seqElement(args[0], i, &item);
        Value r;
        int cr = callProxFn(fn, 1, &item, &r);
        if (cr < 0) return BOOL_VAL(false);
        if (cr == 1 && isFalsey(r)) return BOOL_VAL(false);
    }
    return BOOL_VAL(true);
}

// ---------- first(list) / last(list) ----------
static Value native_col_first(int argCount, Value* args) {
    if (argCount < 1 || !IS_LIST(args[0])) return NIL_VAL;
    ObjList* l = AS_LIST(args[0]);
    return l->count > 0 ? l->items[0] : NIL_VAL;
}

static Value native_col_last(int argCount, Value* args) {
    if (argCount < 1 || !IS_LIST(args[0])) return NIL_VAL;
    ObjList* l = AS_LIST(args[0]);
    return l->count > 0 ? l->items[l->count - 1] : NIL_VAL;
}

// ---------- count(list, val) ----------
static Value native_col_count(int argCount, Value* args) {
    if (argCount < 2 || !IS_LIST(args[0])) return NUMBER_VAL(0);
    ObjList* list = AS_LIST(args[0]);
    Value target = args[1];
    int count = 0;
    for (int i = 0; i < list->count; i++) {
        Value item = list->items[i];
        bool eq = false;
        if (IS_NUMBER(item) && IS_NUMBER(target)) eq = AS_NUMBER(item) == AS_NUMBER(target);
        else if (IS_BOOL(item) && IS_BOOL(target)) eq = AS_BOOL(item) == AS_BOOL(target);
        else if (IS_NIL(item) && IS_NIL(target)) eq = true;
        else if (IS_STRING(item) && IS_STRING(target)) {
            ObjString* sa = AS_STRING(item);
            ObjString* sb = AS_STRING(target);
            eq = (sa->length == sb->length) && (memcmp(sa->chars, sb->chars, (size_t)sa->length) == 0);
        }
        if (eq) count++;
    }
    return NUMBER_VAL((double)count);
}


// ---------- sort(list) ----------
// In-place ascending sort with a deterministic total order over values:
// null < false < true < numbers (NaN last) < strings (lexicographic)
// < all other objects (by identity).
// Recovered from PR #27, which added a native qsort-backed sort to
// replace the O(n^2) bubble sort in std/lib/collections.prox.

static int proxValueRank(Value v) {
    if (IS_NULL(v)) return 0;
    if (IS_BOOL(v)) return 1;
    if (IS_NUMBER(v)) return 2;
    if (IS_STRING(v)) return 3;
    return 4;
}

static int compareProxValues(const void* a, const void* b) {
    Value va = *(const Value*)a;
    Value vb = *(const Value*)b;
    int rankA = proxValueRank(va);
    int rankB = proxValueRank(vb);
    if (rankA != rankB) return rankA < rankB ? -1 : 1;

    switch (rankA) {
        case 0:
            return 0;
        case 1:
            return (AS_BOOL(va) == AS_BOOL(vb)) ? 0 : (AS_BOOL(va) ? 1 : -1);
        case 2: {
            double na = AS_NUMBER(va);
            double nb = AS_NUMBER(vb);
            bool aIsNaN = isnan(na);
            bool bIsNaN = isnan(nb);
            if (aIsNaN || bIsNaN) return (aIsNaN == bIsNaN) ? 0 : (aIsNaN ? 1 : -1);
            if (na < nb) return -1;
            if (na > nb) return 1;
            return 0;
        }
        case 3: {
            ObjString* sa = AS_STRING(va);
            ObjString* sb = AS_STRING(vb);
            int minLen = sa->length < sb->length ? sa->length : sb->length;
            int cmp = memcmp(sa->chars, sb->chars, (size_t)minLen);
            if (cmp != 0) return cmp;
            if (sa->length == sb->length) return 0;
            return sa->length < sb->length ? -1 : 1;
        }
        default: {
            uintptr_t pa = (uintptr_t)AS_OBJ(va);
            uintptr_t pb = (uintptr_t)AS_OBJ(vb);
            if (pa == pb) return 0;
            return pa < pb ? -1 : 1;
        }
    }
}

static int compareDoubles(const void* a, const void* b) {
    double na = *(const double*)a;
    double nb = *(const double*)b;
    bool aIsNaN = isnan(na);
    bool bIsNaN = isnan(nb);
    if (aIsNaN || bIsNaN) return (aIsNaN == bIsNaN) ? 0 : (aIsNaN ? 1 : -1);
    if (na < nb) return -1;
    if (na > nb) return 1;
    return 0;
}

static Value native_col_sort(int argCount, Value* args) {
    if (argCount < 1) return NIL_VAL;
    // ProXPL numeric literals ([3, 1, 2]) are tensors, not lists, so
    // accept both containers: lists sort by the value total order,
    // tensors sort their flattened numeric data ascending.
    if (IS_LIST(args[0])) {
        ObjList* list = AS_LIST(args[0]);
        if (list->count > 1) {
            qsort(list->items, (size_t)list->count, sizeof(Value), compareProxValues);
        }
        return args[0];
    }
    if (IS_TENSOR(args[0])) {
        ObjTensor* tensor = AS_TENSOR(args[0]);
        if (tensor->data != NULL && tensor->size > 1) {
            qsort(tensor->data, (size_t)tensor->size, sizeof(double), compareDoubles);
        }
        return args[0];
    }
    return NIL_VAL;
}



// Stable merge-sort permutation shared by sortBy/sortWith (and the
// keyed global sorted). vals[0..n) is permuted in place. When keys
// is non-NULL, keys[i] is the sort key for vals[i]; otherwise
// cmpFn(a, b) decides (negative/zero/positive), falling back to
// the value total order when cmpFn is not callable or returns a
// non-number. Returns false when a callback call failed (the
// error has already been raised). Elements and keys must stay
// GC-rooted by the caller for the duration of the call.
static bool sortValuesStable(Value* vals, int n, Value* keys, Value cmpFn) {
    if (n < 2) return true;
    int* idx = (int*)malloc(sizeof(int) * (size_t)n);
    int* tmp = (int*)malloc(sizeof(int) * (size_t)n);
    if (idx == NULL || tmp == NULL) { free(idx); free(tmp); return false; }
    for (int i = 0; i < n; i++) idx[i] = i;
    bool ok = true;
    for (int width = 1; width < n && ok; width *= 2) {
        for (int lo = 0; lo < n; lo += 2 * width) {
            int mid = lo + width < n ? lo + width : n;
            int hi = lo + 2 * width < n ? lo + 2 * width : n;
            if (mid >= hi) continue;
            int i = lo, j = mid, k = lo;
            while (i < mid && j < hi) {
                int c;
                if (keys != NULL) {
                    c = compareProxValues(&keys[idx[i]], &keys[idx[j]]);
                } else {
                    Value pair[2] = { vals[idx[i]], vals[idx[j]] };
                    Value r;
                    int cr = callProxFn(cmpFn, 2, pair, &r);
                    if (cr < 0) { ok = false; break; }
                    if (cr == 1 && IS_NUMBER(r)) {
                        double d = AS_NUMBER(r);
                        c = d < 0.0 ? -1 : (d > 0.0 ? 1 : 0);
                    } else {
                        c = compareProxValues(&vals[idx[i]], &vals[idx[j]]);
                    }
                }
                if (c <= 0) tmp[k++] = idx[i++];
                else tmp[k++] = idx[j++];
            }
            if (!ok) break;
            while (i < mid) tmp[k++] = idx[i++];
            while (j < hi) tmp[k++] = idx[j++];
            memcpy(idx + lo, tmp + lo, sizeof(int) * (size_t)(hi - lo));
        }
    }
    if (ok) {
        Value* perm = (Value*)malloc(sizeof(Value) * (size_t)n);
        if (perm == NULL) {
            ok = false;
        } else {
            for (int i = 0; i < n; i++) perm[i] = vals[idx[i]];
            memcpy(vals, perm, sizeof(Value) * (size_t)n);
            free(perm);
        }
    }
    free(idx);
    free(tmp);
    return ok;
}

// Writes permuted vals back into coll: lists and tensors are
// updated in place and returned; strings are immutable, so a new
// sorted string is built and returned.
static Value writeBackSorted(Value coll, Value* vals, int n) {
    if (IS_LIST(coll)) {
        ObjList* list = AS_LIST(coll);
        for (int i = 0; i < n; i++) list->items[i] = vals[i];
        return coll;
    }
    if (IS_TENSOR(coll)) {
        ObjTensor* tensor = AS_TENSOR(coll);
        if (tensor->data == NULL) return coll;
        for (int i = 0; i < n; i++) tensor->data[i] = AS_NUMBER(vals[i]);
        return coll;
    }
    if (IS_STRING(coll)) {
        char* buf = (char*)malloc((size_t)n + 1);
        if (buf == NULL) return NIL_VAL;
        for (int i = 0; i < n; i++) {
            ObjString* ch = AS_STRING(vals[i]);
            buf[i] = ch->length > 0 ? ch->chars[0] : '?';
        }
        buf[n] = '\0';
        ObjString* s = copyString(buf, n);
        free(buf);
        return OBJ_VAL(s);
    }
    return NIL_VAL;
}

// Snapshots the elements of coll into a fresh array (caller
// frees). Values stay GC-rooted through the source collection.
static Value* snapshotElements(Value coll, int n) {
    Value* vals = (Value*)malloc(sizeof(Value) * (size_t)(n > 0 ? n : 1));
    if (vals == NULL) return NULL;
    for (int i = 0; i < n; i++) {
        vals[i] = NIL_VAL;
        seqElement(coll, i, &vals[i]);
    }
    return vals;
}

// ---------- sortBy(list, keyFn) / sortWith(list, cmpFn) ----------
// Stable, in place (a new string is returned for string input,
// which is immutable). sortBy falls back to identity keys and
// sortWith to the total order when the argument is not callable.
static Value native_col_sort_by(int argCount, Value* args) {
    if (argCount < 2) return NIL_VAL;
    int n = seqLen(args[0]);
    if (n < 0) return NIL_VAL;
    if (n < 2) return args[0];
    Value* vals = snapshotElements(args[0], n);
    if (vals == NULL) return NIL_VAL;
    ObjList* keysList = newList();
    push(&vm, OBJ_VAL(keysList));
    bool ok = true;
    for (int i = 0; i < n; i++) {
        Value key = vals[i];
        Value computed;
        int cr = callProxFn(args[1], 1, &vals[i], &computed);
        if (cr < 0) { ok = false; break; }
        if (cr == 1) key = computed;
        push(&vm, key);
        list_append(keysList, key);
        pop(&vm);
    }
    Value result = NIL_VAL;
    if (ok && sortValuesStable(vals, n, keysList->items, NIL_VAL)) {
        result = writeBackSorted(args[0], vals, n);
    }
    free(vals);
    if (!vm.exceptionUnwoundOuter) pop(&vm); // keysList
    return result;
}

static Value native_col_sort_with(int argCount, Value* args) {
    if (argCount < 2) return NIL_VAL;
    int n = seqLen(args[0]);
    if (n < 0) return NIL_VAL;
    if (n < 2) return args[0];
    Value* vals = snapshotElements(args[0], n);
    if (vals == NULL) return NIL_VAL;
    Value result = NIL_VAL;
    if (sortValuesStable(vals, n, NULL, args[1])) {
        result = writeBackSorted(args[0], vals, n);
    }
    free(vals);
    return result;
}

// ---- Global sequence builtins (zip / enumerate / sorted) ----
// Generic over lists, tensors, and strings via indexed access;
// registered as globals in stdlib_core.c alongside range().

static int seqLen(Value coll) {
    if (IS_LIST(coll)) return AS_LIST(coll)->count;
    if (IS_STRING(coll)) return AS_STRING(coll)->length;
    if (IS_TENSOR(coll)) {
        ObjTensor* t = AS_TENSOR(coll);
        return t->data != NULL ? t->size : 0;
    }
    return -1;
}

static bool seqElement(Value coll, int i, Value* out) {
    if (IS_LIST(coll)) {
        ObjList* list = AS_LIST(coll);
        if (i < 0 || i >= list->count) return false;
        *out = list->items[i];
        return true;
    }
    if (IS_STRING(coll)) {
        ObjString* str = AS_STRING(coll);
        if (i < 0 || i >= str->length) return false;
        *out = OBJ_VAL(copyString(str->chars + i, 1));
        return true;
    }
    if (IS_TENSOR(coll)) {
        ObjTensor* t = AS_TENSOR(coll);
        if (t->data == NULL || i < 0 || i >= t->size) return false;
        *out = NUMBER_VAL(t->data[i]);
        return true;
    }
    return false;
}


// ---------- $seq_slice(seq, start, end, step) ----------
// Backs slice syntax seq[start:end:step] (parser-desugared) and the
// string .slice() method. Python semantics: omitted bounds take
// direction-dependent defaults, negative bounds wrap once, bounds
// clamp into range, negative steps walk backwards. NOTE: this is
// deliberately different from Collections.slice (legacy clamped
// semantics, negatives become 0) - see std/lib/collections.prox.
static bool sliceBoundToInt(Value v, int* out) {
    if (!IS_NUMBER(v)) return false;
    double d = AS_NUMBER(v);
    if (!isfinite(d) || d < (double)INT_MIN || d > (double)INT_MAX) return false;
    *out = (int)d;
    return true;
}

static int sliceNormalizeBound(int value, int len, int lo, int hi) {
    if (value < 0) value += len;
    if (value < lo) value = lo;
    if (value > hi) value = hi;
    return value;
}
// ---------- $seq_slice_assign(target, start, end, step, value) ----------
// Backs slice assignment xs[a:b:c] = v (parser-rewritten from the
// $seq_slice call shape). Bounds/step normalization mirrors
// native_seq_slice exactly. Lists splice Python-style (step 1 may
// resize; extended slices must match length exactly). Tensors are
// fixed-size: elementwise/rowwise assignment with exact length and
// shape checks, never a resize. Strings are immutable.
static bool sliceSnapshotValues(ObjList* out, Value src) {
    if (IS_LIST(src)) {
        ObjList* s = AS_LIST(src);
        for (int i = 0; i < s->count; i++) appendToList(out, s->items[i]);
        return true;
    }
    if (IS_TENSOR(src)) {
        ObjTensor* t = AS_TENSOR(src);
        if (t->dimCount <= 1) {
            for (int i = 0; i < t->size; i++) appendToList(out, NUMBER_VAL(t->data[i]));
            return true;
        }
        int subSize = 1;
        for (int i = 1; i < t->dimCount; i++) subSize *= t->dims[i];
        for (int i = 0; i < t->dims[0]; i++) {
            ObjTensor* row = newTensor(t->dimCount - 1, &t->dims[1],
                                       &t->data[i * subSize]);
            push(&vm, OBJ_VAL(row));
            appendToList(out, OBJ_VAL(row));
            pop(&vm);
        }
        return true;
    }
    if (IS_STRING(src)) {
        ObjString* s = AS_STRING(src);
        for (int i = 0; i < s->length; i++) {
            ObjString* ch = copyString(&s->chars[i], 1);
            push(&vm, OBJ_VAL(ch));
            appendToList(out, OBJ_VAL(ch));
            pop(&vm);
        }
        return true;
    }
    return false;
}

Value native_seq_slice_assign(int argCount, Value* args) {
    if (argCount < 5) return NIL_VAL; // parser always passes 5
    Value target = args[0];
    if (IS_STRING(target)) {
        runtimeError(&vm, "Strings are immutable; slice assignment is not supported.");
        return NIL_VAL;
    }
    if (!IS_LIST(target) && !IS_TENSOR(target)) {
        runtimeError(&vm, "Slice assignment target must be a list or tensor.");
        return NIL_VAL;
    }

    ObjTensor* tensor = NULL;
    int len = 0;
    if (IS_LIST(target)) {
        len = AS_LIST(target)->count;
    } else {
        tensor = AS_TENSOR(target);
        len = (tensor->dimCount > 0 && tensor->dims != NULL) ? tensor->dims[0] : 0;
    }

    int step = 1;
    if (!IS_NULL(args[3])) {
        if (!sliceBoundToInt(args[3], &step)) {
            runtimeError(&vm, "Slice step must be an integer.");
            return NIL_VAL;
        }
        if (step == 0) {
            runtimeError(&vm, "Slice step cannot be zero.");
            return NIL_VAL;
        }
    }
    int lo = step > 0 ? 0 : -1;
    int hi = step > 0 ? len : len - 1;
    int start = step > 0 ? 0 : len - 1;
    int end = step > 0 ? len : -1;
    if (!IS_NULL(args[1])) {
        int v;
        if (!sliceBoundToInt(args[1], &v)) {
            runtimeError(&vm, "Slice bounds must be integers.");
            return NIL_VAL;
        }
        start = sliceNormalizeBound(v, len, lo, hi);
    }
    if (!IS_NULL(args[2])) {
        int v;
        if (!sliceBoundToInt(args[2], &v)) {
            runtimeError(&vm, "Slice bounds must be integers.");
            return NIL_VAL;
        }
        end = sliceNormalizeBound(v, len, lo, hi);
    }
    int count = 0;
    for (int i = start; step > 0 ? (i < end) : (i > end); i += step) count++;

    // Snapshot the RHS first (it may alias the target).
    ObjList* elems = newList();
    push(&vm, OBJ_VAL(elems));
    if (!sliceSnapshotValues(elems, args[4])) {
        pop(&vm);
        runtimeError(&vm, "Slice assignment value must be a list, tensor, or string.");
        return NIL_VAL;
    }

    if (IS_LIST(target)) {
        ObjList* list = AS_LIST(target);
        if (step == 1) {
            if (end < start) end = start;
            int remove = end - start;
            int newCount = list->count - remove + elems->count;
            if (newCount > list->capacity) {
                int oldCap = list->capacity;
                int newCap = oldCap;
                while (newCap < newCount) newCap = GROW_CAPACITY(newCap);
                list->items = GROW_ARRAY(&vm, Value, list->items, oldCap, newCap);
                list->capacity = newCap;
            }
            memmove(&list->items[start + elems->count],
                    &list->items[end],
                    (size_t)(list->count - end) * sizeof(Value));
            if (elems->count > 0) {
                memcpy(&list->items[start], elems->items,
                       (size_t)elems->count * sizeof(Value));
            }
            list->count = newCount;
        } else {
            if (elems->count != count) {
                pop(&vm);
                runtimeError(&vm, "Slice assignment length mismatch: cannot assign %d values to extended slice of size %d.", elems->count, count);
                return NIL_VAL;
            }
            int idx = start;
            for (int k = 0; k < elems->count; k++) {
                list->items[idx] = elems->items[k];
                idx += step;
            }
        }
        pop(&vm);
        return args[4];
    }

    // Tensor target: fixed size, exact length, pre-validated.
    if (elems->count != count) {
        pop(&vm);
        runtimeError(&vm, "Slice assignment length mismatch: cannot assign %d values to slice of size %d.", elems->count, count);
        return NIL_VAL;
    }
    if (tensor->dimCount <= 1) {
        for (int k = 0; k < elems->count; k++) {
            if (!IS_NUMBER(elems->items[k])) {
                pop(&vm);
                runtimeError(&vm, "Tensor slice assignment requires numeric values.");
                return NIL_VAL;
            }
        }
        int idx = start;
        for (int k = 0; k < elems->count; k++) {
            tensor->data[idx] = AS_NUMBER(elems->items[k]);
            idx += step;
        }
    } else {
        int subSize = 1;
        for (int i = 1; i < tensor->dimCount; i++) subSize *= tensor->dims[i];
        for (int k = 0; k < elems->count; k++) {
            Value v = elems->items[k];
            bool okRow = IS_TENSOR(v);
            if (okRow) {
                ObjTensor* row = AS_TENSOR(v);
                okRow = row->dimCount == tensor->dimCount - 1 && row->size == subSize;
                for (int i = 0; okRow && i < row->dimCount; i++) {
                    if (row->dims[i] != tensor->dims[i + 1]) okRow = false;
                }
            }
            if (!okRow) {
                pop(&vm);
                runtimeError(&vm, "Tensor slice assignment requires row tensors of matching shape.");
                return NIL_VAL;
            }
        }
        int idx = start;
        for (int k = 0; k < elems->count; k++) {
            ObjTensor* row = AS_TENSOR(elems->items[k]);
            memcpy(&tensor->data[idx * subSize], row->data,
                   (size_t)subSize * sizeof(double));
            idx += step;
        }
    }
    pop(&vm);
    return args[4];
}


Value native_seq_slice(int argCount, Value* args) {
    if (argCount < 1) return NIL_VAL;
    int len = -1;
    int kind = -1; // 0 list, 1 string, 2 tensor
    ObjTensor* tensor = NULL;
    int axisLen = 0;
    int stride = 0;
    if (IS_LIST(args[0])) {
        len = AS_LIST(args[0])->count;
        kind = 0;
    } else if (IS_STRING(args[0])) {
        len = AS_STRING(args[0])->length;
        kind = 1;
    } else if (IS_TENSOR(args[0])) {
        tensor = AS_TENSOR(args[0]);
        axisLen = (tensor->dimCount > 0 && tensor->dims != NULL) ? tensor->dims[0] : 0;
        stride = (axisLen > 0 && tensor->data != NULL) ? tensor->size / axisLen : 0;
        len = axisLen;
        kind = 2;
    } else {
        runtimeError(&vm, "Slice target must be a list, tensor, or string.");
        return NIL_VAL;
    }

    int step = 1;
    if (argCount >= 4 && !IS_NULL(args[3])) {
        if (!sliceBoundToInt(args[3], &step)) {
            runtimeError(&vm, "Slice step must be an integer.");
            return NIL_VAL;
        }
        if (step == 0) {
            runtimeError(&vm, "Slice step cannot be zero.");
            return NIL_VAL;
        }
    }
    int lo = step > 0 ? 0 : -1;
    int hi = step > 0 ? len : len - 1;
    int start = step > 0 ? 0 : len - 1;
    int end = step > 0 ? len : -1;
    if (argCount >= 2 && !IS_NULL(args[1])) {
        int v;
        if (!sliceBoundToInt(args[1], &v)) {
            runtimeError(&vm, "Slice bounds must be integers.");
            return NIL_VAL;
        }
        start = sliceNormalizeBound(v, len, lo, hi);
    }
    if (argCount >= 3 && !IS_NULL(args[2])) {
        int v;
        if (!sliceBoundToInt(args[2], &v)) {
            runtimeError(&vm, "Slice bounds must be integers.");
            return NIL_VAL;
        }
        end = sliceNormalizeBound(v, len, lo, hi);
    }

    int count = 0;
    for (int i = start; step > 0 ? (i < end) : (i > end); i += step) count++;

    if (kind == 1) {
        ObjString* str = AS_STRING(args[0]);
        if (count == 0) return OBJ_VAL(copyString("", 0));
        char* buf = (char*)malloc((size_t)count);
        if (buf == NULL) return NIL_VAL;
        int k = 0;
        for (int i = start; step > 0 ? (i < end) : (i > end); i += step) buf[k++] = str->chars[i];
        ObjString* result = copyString(buf, count);
        free(buf);
        return OBJ_VAL(result);
    }
    if (kind == 2) {
        int dimCount = tensor->dimCount > 0 ? tensor->dimCount : 1;
        int* rdims = (int*)malloc(sizeof(int) * (size_t)dimCount);
        if (rdims == NULL) return NIL_VAL;
        for (int i = 0; i < dimCount; i++) rdims[i] = tensor->dims != NULL ? tensor->dims[i] : 0;
        rdims[0] = count;
        double* data = NULL;
        if (count > 0 && stride > 0) {
            data = (double*)malloc(sizeof(double) * (size_t)count * (size_t)stride);
            if (data == NULL) { free(rdims); return NIL_VAL; }
            int k = 0;
            for (int i = start; step > 0 ? (i < end) : (i > end); i += step) {
                memcpy(data + k * stride, tensor->data + i * stride, sizeof(double) * (size_t)stride);
                k++;
            }
        }
        ObjTensor* result = newTensor(dimCount, rdims, data);
        free(rdims);
        free(data);
        return OBJ_VAL(result);
    }
    // list
    ObjList* result = newList();
    push(&vm, OBJ_VAL(result));
    for (int i = start; step > 0 ? (i < end) : (i > end); i += step) {
        Value item = NIL_VAL;
        seqElement(args[0], i, &item);
        list_append(result, item);
    }
    return pop(&vm);
}

Value native_global_zip(int argCount, Value* args) {
    if (argCount < 2) return NIL_VAL;
    int la = seqLen(args[0]);
    int lb = seqLen(args[1]);
    if (la < 0 || lb < 0) return NIL_VAL;
    int n = la < lb ? la : lb;
    ObjList* result = newList();
    push(&vm, OBJ_VAL(result));
    for (int i = 0; i < n; i++) {
        Value a, b;
        seqElement(args[0], i, &a);
        seqElement(args[1], i, &b);
        ObjList* pair = newList();
        push(&vm, OBJ_VAL(pair));
        list_append(pair, a);
        list_append(pair, b);
        list_append(result, OBJ_VAL(pair));
        pop(&vm);
    }
    return pop(&vm);
}

Value native_global_enumerate(int argCount, Value* args) {
    if (argCount < 1) return NIL_VAL;
    int n = seqLen(args[0]);
    if (n < 0) return NIL_VAL;
    ObjList* result = newList();
    push(&vm, OBJ_VAL(result));
    for (int i = 0; i < n; i++) {
        Value v;
        seqElement(args[0], i, &v);
        ObjList* pair = newList();
        push(&vm, OBJ_VAL(pair));
        list_append(pair, NUMBER_VAL((double)i));
        list_append(pair, v);
        list_append(result, OBJ_VAL(pair));
        pop(&vm);
    }
    return pop(&vm);
}

Value native_global_sorted(int argCount, Value* args) {
    if (argCount < 1) return NIL_VAL;
    int n = seqLen(args[0]);
    if (n < 0) return NIL_VAL;
    ObjList* result = newList();
    push(&vm, OBJ_VAL(result));
    for (int i = 0; i < n; i++) {
        Value v;
        seqElement(args[0], i, &v);
        list_append(result, v);
    }
    if (n > 1 && argCount >= 2) {
        // Keyed form: sorted(xs, keyFn) sorts the copy by keyFn,
        // leaving the input untouched (like the unkeyed form).
        ObjList* keysList = newList();
        push(&vm, OBJ_VAL(keysList));
        bool ok = true;
        for (int i = 0; i < result->count; i++) {
            Value key = result->items[i];
            Value computed;
            int cr = callProxFn(args[1], 1, &result->items[i], &computed);
            if (cr < 0) { ok = false; break; }
            if (cr == 1) key = computed;
            push(&vm, key);
            list_append(keysList, key);
            pop(&vm);
        }
        if (ok && !sortValuesStable(result->items, result->count, keysList->items, NIL_VAL)) {
            ok = false;
        }
        if (!vm.exceptionUnwoundOuter) pop(&vm); // keysList
        if (!ok) { if (!vm.exceptionUnwoundOuter) pop(&vm); return NIL_VAL; }
    } else if (result->count > 1) {
        qsort(result->items, (size_t)result->count, sizeof(Value), compareProxValues);
    }
    return pop(&vm);
}


// ---- Global aggregate builtins (sum / min / max / any / all) ----
// sum mirrors std.native.collections.sum (numeric elements only,
// 0 for empty or non-sequence input). any/all follow language
// truthiness (only null and false are falsey); predicate forms are
// available as Collections.any/all methods. min/max are polymorphic:
// a single list/tensor/string argument yields the collection
// extremum under the total order used by sorted(); any other call
// shape keeps the historic Math variadic-numeric behavior.

Value native_global_sum(int argCount, Value* args) {
    if (argCount < 1) return NUMBER_VAL(0);
    int n = seqLen(args[0]);
    if (n < 0) return NUMBER_VAL(0);
    double total = 0;
    for (int i = 0; i < n; i++) {
        Value v;
        seqElement(args[0], i, &v);
        if (IS_NUMBER(v)) total += AS_NUMBER(v);
    }
    return NUMBER_VAL(total);
}

static Value seqExtremum(Value coll, bool wantMax) {
    int n = seqLen(coll);
    if (n <= 0) return NIL_VAL;
    Value best;
    seqElement(coll, 0, &best);
    for (int i = 1; i < n; i++) {
        Value v;
        seqElement(coll, i, &v);
        int c = compareProxValues(&v, &best);
        if (wantMax ? c > 0 : c < 0) best = v;
    }
    return best;
}

static Value numericExtremum(int argCount, Value* args, bool wantMax) {
    if (argCount == 0) return NIL_VAL;
    bool hasNum = false;
    double best = 0;
    for (int i = 0; i < argCount; i++) {
        if (IS_NUMBER(args[i])) {
            double val = AS_NUMBER(args[i]);
            if (!hasNum || (wantMax ? val > best : val < best)) {
                best = val;
                hasNum = true;
            }
        }
    }
    return hasNum ? NUMBER_VAL(best) : NIL_VAL;
}

Value native_global_min(int argCount, Value* args) {
    if (argCount == 1 && seqLen(args[0]) >= 0) {
        return seqExtremum(args[0], false);
    }
    return numericExtremum(argCount, args, false);
}

Value native_global_max(int argCount, Value* args) {
    if (argCount == 1 && seqLen(args[0]) >= 0) {
        return seqExtremum(args[0], true);
    }
    return numericExtremum(argCount, args, true);
}

Value native_global_any(int argCount, Value* args) {
    if (argCount < 1) return BOOL_VAL(false);
    int n = seqLen(args[0]);
    if (n < 0) return BOOL_VAL(false);
    for (int i = 0; i < n; i++) {
        Value v;
        seqElement(args[0], i, &v);
        if (!isFalsey(v)) return BOOL_VAL(true);
    }
    return BOOL_VAL(false);
}

Value native_global_all(int argCount, Value* args) {
    if (argCount < 1) return BOOL_VAL(true);
    int n = seqLen(args[0]);
    if (n < 0) return BOOL_VAL(true);
    for (int i = 0; i < n; i++) {
        Value v;
        seqElement(args[0], i, &v);
        if (isFalsey(v)) return BOOL_VAL(false);
    }
    return BOOL_VAL(true);
}

ObjModule* create_std_collections_module() {
    ObjString* name = copyString("std.native.collections", 22);
    push(&vm, OBJ_VAL(name));
    ObjModule* module = newModule(name);
    push(&vm, OBJ_VAL(module));

    defineModuleFn(module, "map",     native_col_map);
    defineModuleFn(module, "filter",  native_col_filter);
    defineModuleFn(module, "reduce",  native_col_reduce);
    defineModuleFn(module, "flatten", native_col_flatten);
    defineModuleFn(module, "zip",     native_col_zip);
    defineModuleFn(module, "range",   native_col_range);
    defineModuleFn(module, "slice",   native_col_slice);
    defineModuleFn(module, "concat",  native_col_concat);
    defineModuleFn(module, "sum",     native_col_sum);
    defineModuleFn(module, "any",     native_col_any);
    defineModuleFn(module, "all",     native_col_all);
    defineModuleFn(module, "first",   native_col_first);
    defineModuleFn(module, "last",    native_col_last);
    defineModuleFn(module, "count",   native_col_count);
    defineModuleFn(module, "sort",    native_col_sort);
    defineModuleFn(module, "sortBy",  native_col_sort_by);
    defineModuleFn(module, "sortWith", native_col_sort_with);

    pop(&vm); // module
    pop(&vm); // name
    return module;
}
