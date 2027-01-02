// --------------------------------------------------
//   Project: ProX Programming Language (ProXPL)
//   Author:  ProgrammerKR
//   Created: 2025-12-16
//   Copyright © 2025. ProXentix India Pvt. Ltd.  All rights reserved.
// --------------------------------------------------

/*
 * ProXPL Standard Library - Main Registry
 * Registers all standard library modules with the VM
 */

#include <limits.h>
#include <math.h>
#include "../include/common.h"
#include "../include/vm.h"
#include "../include/object.h"
#include "../include/memory.h"

extern VM vm;

// Forward declarations for module creators
extern ObjModule* create_std_io_module();
extern ObjModule* create_std_fs_module();
extern ObjModule* create_std_sys_module();
extern ObjModule* create_std_core_module();
extern ObjModule* create_std_math_module();
extern ObjModule* create_std_str_module();
extern ObjModule* create_std_time_module();
extern ObjModule* create_std_json_module();
extern ObjModule* create_std_os_module();
extern ObjModule* create_std_hash_module();
extern ObjModule* create_std_net_module();
extern ObjModule* create_std_collections_module();
extern ObjModule* create_std_reflect_module();
extern ObjModule* create_std_gc_module();
extern ObjModule* create_std_buffer_module();
extern ObjModule* create_std_process_module();
extern ObjModule* create_std_path_module();
extern ObjModule* create_std_db_module();
extern ObjModule* create_std_encoding_module();

// Legacy
extern void register_math_natives(VM* vm);
extern void register_math_globals(VM* vm);
extern void register_string_natives(VM* vm);
extern void register_string_globals(VM* vm);
extern void register_convert_natives(VM* vm);
extern void register_system_natives(VM* vm);
extern void register_io_globals(VM* vm);

// Exposed natives
extern Value native_clock(int argCount, Value* args);
extern Value nativeLoadConfig(int argCount, Value *args);


// --- Channels -------------------------------------------------
// Buffered FIFO queues (ObjChannel). Construction is Channel(cap);
// send/receive go through the actor messaging operators (! and ?,
// handled in actorDispatch), which never block in this
// synchronous runtime: sending to a full channel or receiving
// from an empty one is a loud (catchable) runtime error.
static Value native_Channel(int argCount, Value* args) {
    if (argCount != 1) {
        runtimeError(&vm, "Channel expects 1 argument (capacity).");
        return NIL_VAL;
    }
    if (!IS_NUMBER(args[0])) {
        runtimeError(&vm, "Channel capacity must be a number.");
        return NIL_VAL;
    }
    int capacity = (int)AS_NUMBER(args[0]);
    if (capacity < 0) {
        runtimeError(&vm, "Channel capacity must be >= 0.");
        return NIL_VAL;
    }
    return OBJ_VAL(newChannel(capacity));
}

static Value native_chan_close(int argCount, Value* args) {
    if (argCount != 1 || !IS_CHANNEL(args[0])) {
        runtimeError(&vm, "chan_close expects a channel.");
        return NIL_VAL;
    }
    AS_CHANNEL(args[0])->isClosed = true;
    return NIL_VAL;
}

static Value native_chan_len(int argCount, Value* args) {
    if (argCount != 1 || !IS_CHANNEL(args[0])) {
        runtimeError(&vm, "chan_len expects a channel.");
        return NIL_VAL;
    }
    return NUMBER_VAL((double)AS_CHANNEL(args[0])->count);
}

// ---- StringBuilder backing store (native) ----
// Repeated immutable concatenation (`s = s + chunk` in a loop)
// copies the whole accumulated string on every step: O(n^2).
// StringBuilder instead appends into a plain growable buffer
// behind an ObjForeign handle (the GC finalizer frees it,
// mirroring the net socket handles) and materializes the
// ProXPL string once in sb_to_string: amortized O(1) appends,
// O(total) build. The ergonomic class lives in std/lib/str.prox.
typedef struct {
    char* chars;
    size_t length;
    size_t capacity;
} StrBuf;

static void strBufFinalizer(void* payload) {
    StrBuf* sb = (StrBuf*)payload;
    if (sb != NULL) {
        free(sb->chars);
        free(sb);
    }
}

static StrBuf* strBufOf(Value v) {
    if (!IS_FOREIGN(v)) return NULL;
    return (StrBuf*)AS_FOREIGN(v)->library;
}

static int strBufAppendN(StrBuf* sb, const char* chars, size_t len) {
    if (len == 0) return 1;
    if (sb->length + len > sb->capacity) {
        size_t newCap = sb->capacity != 0 ? sb->capacity : 64;
        while (newCap < sb->length + len) newCap *= 2;
        char* grown = (char*)realloc(sb->chars, newCap);
        if (grown == NULL) return 0;
        sb->chars = grown;
        sb->capacity = newCap;
    }
    memcpy(sb->chars + sb->length, chars, len);
    sb->length += len;
    return 1;
}

static Value native_sb_new(int argCount, Value* args) {
    (void)args;
    if (argCount != 0) {
        runtimeError(&vm, "StringBuilder() takes no arguments.");
        return NIL_VAL;
    }
    StrBuf* sb = (StrBuf*)calloc(1, sizeof(StrBuf));
    if (sb == NULL) {
        runtimeError(&vm, "StringBuilder: out of memory.");
        return NIL_VAL;
    }
    ObjString* tag = copyString("StringBuilder", 13);
    push(&vm, OBJ_VAL(tag));
    ObjForeign* foreign = newForeign(tag, sb, NULL, strBufFinalizer);
    pop(&vm);
    return OBJ_VAL(foreign);
}

static Value native_sb_append(int argCount, Value* args) {
    if (argCount != 2) {
        runtimeError(&vm, "sb_append(handle, value) expects 2 arguments.");
        return NIL_VAL;
    }
    StrBuf* sb = strBufOf(args[0]);
    if (sb == NULL) {
        runtimeError(&vm, "sb_append: invalid StringBuilder handle.");
        return NIL_VAL;
    }
    if (IS_STRING(args[1])) {
        ObjString* s = AS_STRING(args[1]);
        if (!strBufAppendN(sb, s->chars, (size_t)s->length)) {
            runtimeError(&vm, "StringBuilder: out of memory.");
            return NIL_VAL;
        }
    } else {
        char* tmp = valueToCString(args[1]);
        int ok = tmp != NULL && strBufAppendN(sb, tmp, strlen(tmp));
        free(tmp);
        if (!ok) {
            runtimeError(&vm, "StringBuilder: out of memory.");
            return NIL_VAL;
        }
    }
    return NIL_VAL;
}

static Value native_sb_append_char(int argCount, Value* args) {
    if (argCount != 2) {
        runtimeError(&vm, "sb_append_char(handle, ch) expects 2 arguments.");
        return NIL_VAL;
    }
    StrBuf* sb = strBufOf(args[0]);
    if (sb == NULL) {
        runtimeError(&vm, "sb_append_char: invalid StringBuilder handle.");
        return NIL_VAL;
    }
    if (IS_STRING(args[1])) {
        ObjString* s = AS_STRING(args[1]);
        if (s->length > 0 && !strBufAppendN(sb, s->chars, 1)) {
            runtimeError(&vm, "StringBuilder: out of memory.");
            return NIL_VAL;
        }
    } else if (IS_NUMBER(args[1])) {
        char c = (char)(int)AS_NUMBER(args[1]);
        if (!strBufAppendN(sb, &c, 1)) {
            runtimeError(&vm, "StringBuilder: out of memory.");
            return NIL_VAL;
        }
    } else {
        runtimeError(&vm, "sb_append_char: expected a 1-character string or a byte number.");
        return NIL_VAL;
    }
    return NIL_VAL;
}

static Value native_sb_to_string(int argCount, Value* args) {
    if (argCount != 1) {
        runtimeError(&vm, "sb_to_string(handle) expects 1 argument.");
        return NIL_VAL;
    }
    StrBuf* sb = strBufOf(args[0]);
    if (sb == NULL) {
        runtimeError(&vm, "sb_to_string: invalid StringBuilder handle.");
        return NIL_VAL;
    }
    return OBJ_VAL(copyString(sb->chars != NULL ? sb->chars : "", (int)sb->length));
}

static Value native_sb_len(int argCount, Value* args) {
    if (argCount != 1) {
        runtimeError(&vm, "sb_len(handle) expects 1 argument.");
        return NIL_VAL;
    }
    StrBuf* sb = strBufOf(args[0]);
    if (sb == NULL) {
        runtimeError(&vm, "sb_len: invalid StringBuilder handle.");
        return NIL_VAL;
    }
    return NUMBER_VAL((double)sb->length);
}

static Value native_sb_clear(int argCount, Value* args) {
    if (argCount != 1) {
        runtimeError(&vm, "sb_clear(handle) expects 1 argument.");
        return NIL_VAL;
    }
    StrBuf* sb = strBufOf(args[0]);
    if (sb == NULL) {
        runtimeError(&vm, "sb_clear: invalid StringBuilder handle.");
        return NIL_VAL;
    }
    sb->length = 0;
    return NIL_VAL;
}

static Value native_len(int argCount, Value* args) {
    if (argCount < 1) return NUMBER_VAL(0);
    if (IS_STRING(args[0])) return NUMBER_VAL((double)AS_STRING(args[0])->length);
    if (IS_LIST(args[0])) {
         return NUMBER_VAL((double)AS_LIST(args[0])->count);
    }
    if (IS_DICTIONARY(args[0])) {
        // liveCount tracks live entries (count includes tombstones
        // for growth accounting), so len(dict) stays O(1).
        return NUMBER_VAL((double)AS_DICTIONARY(args[0])->items.liveCount);
    }
    if (IS_CHANNEL(args[0])) return NUMBER_VAL((double)AS_CHANNEL(args[0])->count);
    if (IS_TENSOR(args[0])) {
        ObjTensor* t = AS_TENSOR(args[0]);
        return NUMBER_VAL((t->dimCount > 0 && t->dims) ? (double)t->dims[0] : (double)t->size);
    }
    return NUMBER_VAL(0);
}

static Value native_keys(int argCount, Value* args) {
    if (argCount < 1 || !IS_DICTIONARY(args[0])) return NIL_VAL;
    ObjDictionary* dict = AS_DICTIONARY(args[0]);
    ObjList* list = newList();
    push(&vm, OBJ_VAL(list));
    for (int i = 0; i < dict->items.capacity; i++) {
        Entry* entry = &dict->items.entries[i];
        if (entry->key != NULL) {
            appendToList(list, OBJ_VAL(entry->key));
        }
    }
    return pop(&vm);
}

static Value native_dict_get(int argCount, Value* args) {
    if (argCount < 2 || !IS_DICTIONARY(args[0])) return NIL_VAL;
    Value fallback = argCount >= 3 ? args[2] : NIL_VAL;
    if (!IS_STRING(args[1])) return fallback;
    ObjDictionary* dict = AS_DICTIONARY(args[0]);
    Value value;
    return tableGet(&dict->items, AS_STRING(args[1]), &value) ? value : fallback;
}

static Value native_dict_items(int argCount, Value* args) {
    if (argCount < 1 || !IS_DICTIONARY(args[0])) return NIL_VAL;
    ObjDictionary* dict = AS_DICTIONARY(args[0]);
    ObjList* result = newList();
    push(&vm, OBJ_VAL(result));
    for (int i = 0; i < dict->items.capacity; i++) {
        Entry* entry = &dict->items.entries[i];
        if (entry->key == NULL) continue;
        ObjList* pair = newList();
        push(&vm, OBJ_VAL(pair));
        appendToList(pair, OBJ_VAL(entry->key));
        appendToList(pair, entry->value);
        appendToList(result, OBJ_VAL(pair));
        pop(&vm);
    }
    return pop(&vm);
}

// Merges other into the receiver (overwriting existing keys) and
// returns the receiver, so calls chain: d.update(a).update(b).
static Value native_dict_update(int argCount, Value* args) {
    if (argCount < 2 || !IS_DICTIONARY(args[0])) return NIL_VAL;
    ObjDictionary* dict = AS_DICTIONARY(args[0]);
    if (!IS_DICTIONARY(args[1])) return args[0];
    ObjDictionary* other = AS_DICTIONARY(args[1]);
    if (other == dict) return args[0];
    for (int i = 0; i < other->items.capacity; i++) {
        Entry* entry = &other->items.entries[i];
        if (entry->key != NULL) {
            tableSet(&dict->items, entry->key, entry->value);
        }
    }
    return args[0];
}

static Value native_dict_pop(int argCount, Value* args) {
    if (argCount < 2 || !IS_DICTIONARY(args[0])) return NIL_VAL;
    Value fallback = argCount >= 3 ? args[2] : NIL_VAL;
    if (!IS_STRING(args[1])) return fallback;
    ObjDictionary* dict = AS_DICTIONARY(args[0]);
    Value value;
    if (!tableGet(&dict->items, AS_STRING(args[1]), &value)) return fallback;
    tableDelete(&dict->items, AS_STRING(args[1]));
    return value;
}

static Value native_dict_has(int argCount, Value* args) {
    if (argCount < 2 || !IS_DICTIONARY(args[0]) || !IS_STRING(args[1])) {
        return BOOL_VAL(false);
    }
    Value value;
    ObjDictionary* dict = AS_DICTIONARY(args[0]);
    return BOOL_VAL(tableGet(&dict->items, AS_STRING(args[1]), &value));
}

static Value native_dict_clear(int argCount, Value* args) {
    if (argCount < 1 || !IS_DICTIONARY(args[0])) return NIL_VAL;
    ObjDictionary* dict = AS_DICTIONARY(args[0]);
    freeTable(&dict->items);
    initTable(&dict->items);
    return args[0];
}



// $incdec(value, delta) - backs ++/-- desugaring. Validates before
// any store happens, so a non-numeric target errors cleanly.
static Value native_incdec(int argCount, Value* args) {
    if (argCount < 2 || !IS_NUMBER(args[0]) || !IS_NUMBER(args[1])) {
        runtimeError(&vm, "Unary/inc-dec operand must be a number.");
        return NIL_VAL;
    }
    return NUMBER_VAL(AS_NUMBER(args[0]) + AS_NUMBER(args[1]));
}

// $defer(fn) - registers a zero-arg closure to run when the
// current frame returns (LIFO). See the defer statement.
static Value native_defer(int argCount, Value* args) {
    if (argCount < 1 || !IS_CLOSURE(args[0])) {
        runtimeError(&vm, "defer requires a function.");
        return NIL_VAL;
    }
    VM* pvm = &vm;
    if (pvm->deferCount + 1 > pvm->deferCap) {
        int newCap = pvm->deferCap > 0 ? pvm->deferCap * 2 : 16;
        DeferEntry* grown = (DeferEntry*)realloc(pvm->defers, sizeof(DeferEntry) * (size_t)newCap);
        if (grown == NULL) {
            runtimeError(&vm, "Out of memory in defer.");
            return NIL_VAL;
        }
        pvm->defers = grown;
        pvm->deferCap = newCap;
    }
    pvm->defers[pvm->deferCount].frame = pvm->frameCount > 0 ? pvm->frameCount - 1 : 0;
    pvm->defers[pvm->deferCount].closure = args[0];
    pvm->deferCount++;
    return NIL_VAL;
}
// --- Spread (`...`) desugar natives ------------------------------
// The parser rewrites `[...a, x]`, `{...d, "k": v}` and `f(...xs)`
// into nested calls to these helpers (see parser.c). Each returns
// the accumulator so calls chain; evaluation order is preserved.

static Value native_list_new(int argCount, Value* args) {
    (void)argCount; (void)args;
    return OBJ_VAL(newList());
}

static Value native_list_push_spread(int argCount, Value* args) {
    if (argCount < 2 || !IS_LIST(args[0])) {
        runtimeError(&vm, "Spread target must be a list.");
        return NIL_VAL;
    }
    appendToList(AS_LIST(args[0]), args[1]);
    return args[0];
}

static Value native_list_extend(int argCount, Value* args) {
    if (argCount < 2 || !IS_LIST(args[0])) {
        runtimeError(&vm, "Spread target must be a list.");
        return NIL_VAL;
    }
    ObjList* list = AS_LIST(args[0]);
    Value src = args[1];
    if (IS_LIST(src)) {
        ObjList* source = AS_LIST(src);
        int n = source->count;
        for (int i = 0; i < n; i++) {
            // Re-read items each iteration: growth may realloc.
            appendToList(list, source->items[i]);
        }
    } else if (IS_TENSOR(src)) {
        ObjTensor* tensor = AS_TENSOR(src);
        if (tensor->dimCount == 1) {
            for (int i = 0; i < tensor->size; i++) {
                appendToList(list, NUMBER_VAL(tensor->data[i]));
            }
        } else if (tensor->dimCount > 1) {
            int subSize = 1;
            for (int i = 1; i < tensor->dimCount; i++) subSize *= tensor->dims[i];
            for (int i = 0; i < tensor->dims[0]; i++) {
                ObjTensor* row = newTensor(tensor->dimCount - 1,
                                           &tensor->dims[1],
                                           &tensor->data[i * subSize]);
                push(&vm, OBJ_VAL(row));
                appendToList(list, OBJ_VAL(row));
                pop(&vm);
            }
        }
    } else if (IS_STRING(src)) {
        ObjString* str = AS_STRING(src);
        for (int i = 0; i < str->length; i++) {
            ObjString* ch = copyString(&str->chars[i], 1);
            push(&vm, OBJ_VAL(ch));
            appendToList(list, OBJ_VAL(ch));
            pop(&vm);
        }
    } else {
        runtimeError(&vm, "Spread operand must be a list, tensor, or string.");
        return NIL_VAL;
    }
    return args[0];
}

static Value native_dict_new(int argCount, Value* args) {
    (void)argCount; (void)args;
    return OBJ_VAL(newDictionary());
}

static Value native_dict_set1(int argCount, Value* args) {
    if (argCount < 3 || !IS_DICTIONARY(args[0])) {
        runtimeError(&vm, "Spread target must be a dictionary.");
        return NIL_VAL;
    }
    if (!IS_STRING(args[1])) {
        runtimeError(&vm, "Dictionary key must be a string.");
        return NIL_VAL;
    }
    tableSet(&AS_DICTIONARY(args[0])->items, AS_STRING(args[1]), args[2]);
    return args[0];
}

static Value native_dict_merge(int argCount, Value* args) {
    if (argCount < 2 || !IS_DICTIONARY(args[0])) {
        runtimeError(&vm, "Spread target must be a dictionary.");
        return NIL_VAL;
    }
    if (!IS_DICTIONARY(args[1])) {
        runtimeError(&vm, "Spread operand must be a dictionary.");
        return NIL_VAL;
    }
    ObjDictionary* dict = AS_DICTIONARY(args[0]);
    ObjDictionary* other = AS_DICTIONARY(args[1]);
    for (int i = 0; i < other->items.capacity; i++) {
        Entry* entry = &other->items.entries[i];
        if (entry->key != NULL) {
            tableSet(&dict->items, entry->key, entry->value);
        }
    }
    return args[0];
}

// $call_spread(fn, argsList): call fn with the list's elements as
// arguments. Errors inside fn unwind exactly like native-callback
// calls (colletions callProxFn): vmCallSync reports failure with
// exceptionUnwoundOuter set when a handler outside owns the error,
// and the OP_CALL resume block continues there.
static Value native_call_spread(int argCount, Value* args) {
    if (argCount < 2 || !IS_LIST(args[1])) {
        runtimeError(&vm, "Spread call requires a callable and an argument list.");
        return NIL_VAL;
    }
    Value fn = args[0];
    if (!IS_CLOSURE(fn) && !IS_NATIVE(fn) && !IS_FOREIGN(fn) &&
        !IS_CLASS(fn) && !IS_BOUND_METHOD(fn)) {
        runtimeError(&vm, "Spread call target is not callable.");
        return NIL_VAL;
    }
    ObjList* list = AS_LIST(args[1]);
    Value result;
    if (!vmCallSync(&vm, fn, list->count, list->items, &result)) {
        return NIL_VAL;
    }
    return result;
}


// assert(cond[, message]) - catchable runtime error when cond is
// falsey (only null and false are falsey, matching `if`).
static Value native_assert(int argCount, Value* args) {
    if (argCount < 1 || isFalsey(args[0])) {
        if (argCount >= 2 && IS_STRING(args[1])) {
            runtimeError(&vm, "Assertion failed: %s", AS_STRING(args[1])->chars);
        } else {
            runtimeError(&vm, "Assertion failed.");
        }
    }
    return NIL_VAL;
}

static Value native_str_starts_with(int argCount, Value* args) {
    if (argCount < 2 || !IS_STRING(args[0]) || !IS_STRING(args[1])) return BOOL_VAL(false);
    ObjString* s = AS_STRING(args[0]);
    ObjString* prefix = AS_STRING(args[1]);
    if (prefix->length > s->length) return BOOL_VAL(false);
    return BOOL_VAL(memcmp(s->chars, prefix->chars, (size_t)prefix->length) == 0);
}

static Value native_str_ends_with(int argCount, Value* args) {
    if (argCount < 2 || !IS_STRING(args[0]) || !IS_STRING(args[1])) return BOOL_VAL(false);
    ObjString* s = AS_STRING(args[0]);
    ObjString* suffix = AS_STRING(args[1]);
    if (suffix->length > s->length) return BOOL_VAL(false);
    return BOOL_VAL(memcmp(s->chars + (s->length - suffix->length),
                           suffix->chars, (size_t)suffix->length) == 0);
}

static Value native_values(int argCount, Value* args) {
    if (argCount < 1 || !IS_DICTIONARY(args[0])) return NIL_VAL;
    ObjDictionary* dict = AS_DICTIONARY(args[0]);
    ObjList* list = newList();
    push(&vm, OBJ_VAL(list));
    for (int i = 0; i < dict->items.capacity; i++) {
        Entry* entry = &dict->items.entries[i];
        if (entry->key != NULL) {
            appendToList(list, entry->value);
        }
    }
    return pop(&vm);
}

// Normalizes a for-in collection: dictionaries iterate their keys,
// lists/tensors/strings pass through for indexed access.
static Value native_for_items(int argCount, Value* args) {
    if (argCount < 1) {
        runtimeError(&vm, "for loop requires a collection.");
        return NIL_VAL;
    }
    Value coll = args[0];
    if (IS_DICTIONARY(coll)) return native_keys(1, args);
    if (IS_LIST(coll) || IS_TENSOR(coll) || IS_STRING(coll)) return coll;
    runtimeError(&vm, "for loop requires a list, dictionary, string, or tensor.");
    return NIL_VAL;
}

static ObjModule* create_empty_module(VM* pVM, const char* name) {
    ObjString* nameStr = copyString(name, (int)strlen(name));
    push(pVM, OBJ_VAL(nameStr));
    ObjModule* module = newModule(nameStr);
    pop(pVM);
    return module;
}

static void registerModule(VM* pVM, const char* name, ObjModule* module) {
    ObjString* nameObj = copyString(name, (int)strlen(name));
    push(pVM, OBJ_VAL(nameObj));
    push(pVM, OBJ_VAL(module));
    tableSet(&pVM->importer.modules, nameObj, peek(pVM, 0));
    pop(pVM);
    pop(pVM);
}

static Value native_push(int argCount, Value* args) {
    if (argCount < 2) return NIL_VAL;
    if (IS_TENSOR(args[0])) {
        // 1-D numeric tensors are ProXPL's numeric arrays (e.g.
        // [1,2] is a tensor). Appending must work here or numeric
        // queues silently lose elements.
        ObjTensor* tensor = AS_TENSOR(args[0]);
        if (tensor->dimCount != 1 || !IS_NUMBER(args[1])) return NIL_VAL;
        tensor->data = GROW_ARRAY(&vm, double, tensor->data,
                                  tensor->size, tensor->size + 1);
        tensor->data[tensor->size] = AS_NUMBER(args[1]);
        tensor->size++;
        tensor->dims[0]++;
        return args[1];
    }
    if (!IS_LIST(args[0])) return NIL_VAL;
    ObjList* list = AS_LIST(args[0]);
    Value item = args[1];
    if (list->capacity < list->count + 1) {
        int oldCapacity = list->capacity;
        list->capacity = GROW_CAPACITY(oldCapacity);
        list->items = GROW_ARRAY(&vm, Value, list->items, oldCapacity, list->capacity);
    }
    list->items[list->count++] = item;
    return item; 
}

static Value native_pop(int argCount, Value* args) {
    if (argCount < 1) return NIL_VAL;
    if (IS_TENSOR(args[0])) {
        ObjTensor* tensor = AS_TENSOR(args[0]);
        if (tensor->dimCount != 1 || tensor->size == 0) return NIL_VAL;
        // Buffer stays allocated (push reallocs exactly); only
        // size/dims shrink, which is what len()/indexing observe.
        tensor->dims[0]--;
        return NUMBER_VAL(tensor->data[--tensor->size]);
    }
    if (!IS_LIST(args[0])) return NIL_VAL;
    ObjList* list = AS_LIST(args[0]);
    if (list->count == 0) return NIL_VAL;
    return list->items[--list->count];
}

static Value native_substr(int argCount, Value* args) {
    if (argCount < 2) return NIL_VAL;
    if (!IS_STRING(args[0]) || !IS_NUMBER(args[1])) {
        return NIL_VAL;
    }

    ObjString* source = AS_STRING(args[0]);
    double startRaw = AS_NUMBER(args[1]);
    if (!isfinite(startRaw)) return OBJ_VAL(copyString("", 0));
    int start = (startRaw < (double)INT_MIN) ? INT_MIN
              : (startRaw > (double)INT_MAX) ? INT_MAX
              : (int)startRaw;

    if (start < 0) start = 0;
    if (start >= source->length) {
        return OBJ_VAL(copyString("", 0));
    }

    int length = source->length - start;
    if (argCount >= 3) {
        if (!IS_NUMBER(args[2])) return NIL_VAL;
        double lenRaw = AS_NUMBER(args[2]);
        if (!isfinite(lenRaw) || lenRaw <= 0.0) {
            return OBJ_VAL(copyString("", 0));
        }
        length = (lenRaw > (double)INT_MAX) ? INT_MAX : (int)lenRaw;
        if (length > source->length - start) {
            length = source->length - start;
        }
    }

    ObjString* result = copyString(source->chars + start, length);
    return OBJ_VAL(result);
}

/*
 * Register all standard library modules
 * Called during VM initialization
 */
void registerStdLib(VM* pVM) {
    // New Module System + Aliases
    ObjModule* ioMod = create_std_io_module();
    registerModule(pVM, "std.native.io", ioMod);
    registerModule(pVM, "std.io", ioMod);

    ObjModule* fsMod = create_std_fs_module();
    registerModule(pVM, "std.native.fs", fsMod);
    registerModule(pVM, "std.fs", fsMod);

    ObjModule* sysMod = create_std_sys_module();
    registerModule(pVM, "std.native.sys", sysMod);
    registerModule(pVM, "std.sys", sysMod);
    
    ObjModule* mathMod = create_std_math_module();
    registerModule(pVM, "std.native.math", mathMod);
    registerModule(pVM, "std.math", mathMod);

    ObjModule* strMod = create_std_str_module();
    registerModule(pVM, "std.native.str", strMod);
    registerModule(pVM, "std.str", strMod);

    ObjModule* timeMod = create_std_time_module();
    registerModule(pVM, "std.native.time", timeMod);
    registerModule(pVM, "std.time", timeMod);

    ObjModule* jsonMod = create_std_json_module();
    registerModule(pVM, "std.native.json", jsonMod);
    registerModule(pVM, "std.json", jsonMod);

    ObjModule* osMod = create_std_os_module();
    registerModule(pVM, "std.native.os", osMod);
    registerModule(pVM, "std.os", osMod);

    ObjModule* hashMod = create_std_hash_module();
    registerModule(pVM, "std.native.hash", hashMod);
    registerModule(pVM, "std.hash", hashMod);

    ObjModule* netMod = create_std_net_module();
    registerModule(pVM, "std.native.net", netMod);
    registerModule(pVM, "std.net", netMod);

    ObjModule* colMod = create_std_collections_module();
    registerModule(pVM, "std.native.collections", colMod);
    registerModule(pVM, "std.collections", colMod);

    ObjModule* reflectMod = create_std_reflect_module();
    registerModule(pVM, "std.native.reflect", reflectMod);
    registerModule(pVM, "std.reflect", reflectMod);
    { extern Value native_global_type_of(int, Value*);
      extern Value native_global_type_is(int, Value*);
      defineNative(pVM, "type_of", native_global_type_of);
      defineNative(pVM, "$type_is", native_global_type_is); }

    ObjModule* bufMod = create_std_buffer_module();
    registerModule(pVM, "std.native.buffer", bufMod);
    registerModule(pVM, "std.buffer", bufMod);

    ObjModule* procMod = create_std_process_module();
    registerModule(pVM, "std.native.process", procMod);
    registerModule(pVM, "std.process", procMod);

    ObjModule* pathMod = create_std_path_module();
    registerModule(pVM, "std.native.path", pathMod);
    registerModule(pVM, "std.path", pathMod);

    ObjModule* dbMod = create_std_db_module();
    registerModule(pVM, "std.native.db", dbMod);
    registerModule(pVM, "std.db", dbMod);

    ObjModule* encodingMod = create_std_encoding_module();
    registerModule(pVM, "std.native.encoding", encodingMod);
    registerModule(pVM, "std.encoding", encodingMod);

    registerModule(pVM, "std.core", create_std_core_module());
    
    ObjModule* uiMod = create_empty_module(pVM, "UI");
    registerModule(pVM, "std.native.ui", uiMod);
    registerModule(pVM, "std.ui", uiMod);

    // Legacy
    register_convert_natives(pVM);

    // Setup global 'std' object
    ObjString* stdName = copyString("std", 3);
    push(pVM, OBJ_VAL(stdName));
    ObjModule* stdMod = newModule(stdName);
    push(pVM, OBJ_VAL(stdMod));
    
    // Bind sub-modules to 'std'
    Value ioVal;
    ObjString* ioKey = copyString("std.native.io", 13);
    push(pVM, OBJ_VAL(ioKey));
    if (tableGet(&pVM->importer.modules, ioKey, &ioVal)) {
        ObjString* field = copyString("io", 2);
        push(pVM, OBJ_VAL(field));
        tableSet(&stdMod->exports, field, ioVal);
        pop(pVM);
    }
    pop(pVM);
    
    Value fsVal;
    ObjString* fsKey = copyString("std.native.fs", 13);
    push(pVM, OBJ_VAL(fsKey));
    if (tableGet(&pVM->importer.modules, fsKey, &fsVal)) {
        ObjString* field = copyString("fs", 2);
        push(pVM, OBJ_VAL(field));
        tableSet(&stdMod->exports, field, fsVal);
        pop(pVM);
    }
    pop(pVM);

    Value sysVal;
    ObjString* sysKey = copyString("std.native.sys", 14);
    push(pVM, OBJ_VAL(sysKey));
    if (tableGet(&pVM->importer.modules, sysKey, &sysVal)) {
        ObjString* field = copyString("sys", 3);
        push(pVM, OBJ_VAL(field));
        tableSet(&stdMod->exports, field, sysVal);
        pop(pVM);
    }
    pop(pVM);

    ObjModule* gcMod = create_std_gc_module();
    registerModule(pVM, "std.native.gc", gcMod);
    registerModule(pVM, "std.gc", gcMod);

    Value gcVal;
    ObjString* gcKey = copyString("std.native.gc", 13);
    push(pVM, OBJ_VAL(gcKey));
    if (tableGet(&pVM->importer.modules, gcKey, &gcVal)) {
        ObjString* field = copyString("gc", 2);
        push(pVM, OBJ_VAL(field));
        tableSet(&stdMod->exports, field, gcVal);
        pop(pVM);
    }
    pop(pVM);

    Value hashVal;
    ObjString* hashKey = copyString("std.native.hash", 15);
    push(pVM, OBJ_VAL(hashKey));
    if (tableGet(&pVM->importer.modules, hashKey, &hashVal)) {
        ObjString* field = copyString("hash", 4);
        push(pVM, OBJ_VAL(field));
        tableSet(&stdMod->exports, field, hashVal);
        pop(pVM);
    }
    pop(pVM);
    
    Value coreVal;
    ObjString* coreKey = copyString("std.core", 8);
    push(pVM, OBJ_VAL(coreKey));
    if (tableGet(&pVM->importer.modules, coreKey, &coreVal)) {
        ObjString* field = copyString("core", 4);
        push(pVM, OBJ_VAL(field));
        tableSet(&stdMod->exports, field, coreVal);
        pop(pVM);
    }
    pop(pVM);

    Value dbVal;
    ObjString* dbKey = copyString("std.native.db", 13);
    push(pVM, OBJ_VAL(dbKey));
    if (tableGet(&pVM->importer.modules, dbKey, &dbVal)) {
        ObjString* field = copyString("db", 2);
        push(pVM, OBJ_VAL(field));
        tableSet(&stdMod->exports, field, dbVal);
        pop(pVM);
    }
    pop(pVM);

    Value encVal;
    ObjString* encKey = copyString("std.native.encoding", 19);
    push(pVM, OBJ_VAL(encKey));
    if (tableGet(&pVM->importer.modules, encKey, &encVal)) {
        ObjString* field = copyString("encoding", 8);
        push(pVM, OBJ_VAL(field));
        tableSet(&stdMod->exports, field, encVal);
        pop(pVM);
    }
    pop(pVM);

    tableSet(&pVM->globals, stdName, OBJ_VAL(stdMod));
    pop(pVM);
    pop(pVM);

    defineNative(pVM, "Channel", native_Channel);
    defineNative(pVM, "chan_close", native_chan_close);
    defineNative(pVM, "chan_len", native_chan_len);
    defineNative(pVM, "sb_new", native_sb_new);
    defineNative(pVM, "sb_append", native_sb_append);
    defineNative(pVM, "sb_append_char", native_sb_append_char);
    defineNative(pVM, "sb_to_string", native_sb_to_string);
    defineNative(pVM, "sb_len", native_sb_len);
    defineNative(pVM, "sb_clear", native_sb_clear);

    defineNative(pVM, "clock", native_clock);
    defineNative(pVM, "len", native_len);
    defineNative(pVM, "keys", native_keys);
    { extern Value native_col_range(int, Value*);
      extern Value native_global_zip(int, Value*);
      extern Value native_global_enumerate(int, Value*);
      extern Value native_global_sorted(int, Value*);
      extern Value native_seq_slice(int, Value*);
      extern Value native_seq_slice_assign(int, Value*);
      defineNative(pVM, "range", native_col_range);
      defineNative(pVM, "zip", native_global_zip);
      defineNative(pVM, "enumerate", native_global_enumerate);
      defineNative(pVM, "sorted", native_global_sorted);
      defineNative(pVM, "$seq_slice", native_seq_slice);
      defineNative(pVM, "$seq_slice_assign", native_seq_slice_assign); }
    defineNative(pVM, "values", native_values);
    defineNative(pVM, "$dict_get", native_dict_get);
    defineNative(pVM, "$dict_items", native_dict_items);
    defineNative(pVM, "$dict_update", native_dict_update);
    defineNative(pVM, "$dict_pop", native_dict_pop);
    defineNative(pVM, "$dict_has", native_dict_has);
    defineNative(pVM, "$dict_clear", native_dict_clear);
    defineNative(pVM, "$str_starts_with", native_str_starts_with);
    defineNative(pVM, "$str_ends_with", native_str_ends_with);
    defineNative(pVM, "$for_items", native_for_items);
    defineNative(pVM, "list_push", native_push);
    defineNative(pVM, "push", native_push); 
    defineNative(pVM, "limit_pop", native_pop); 
    defineNative(pVM, "list_pop", native_pop);
    defineNative(pVM, "pop", native_pop);   
    defineNative(pVM, "substr", native_substr);
    defineNative(pVM, "$incdec", native_incdec);
    defineNative(pVM, "$defer", native_defer);
    defineNative(pVM, "$list_new", native_list_new);
    defineNative(pVM, "$list_push", native_list_push_spread);
    defineNative(pVM, "$list_extend", native_list_extend);
    defineNative(pVM, "$dict_new", native_dict_new);
    defineNative(pVM, "$dict_set1", native_dict_set1);
    defineNative(pVM, "$dict_merge", native_dict_merge);
    defineNative(pVM, "$call_spread", native_call_spread);
    defineNative(pVM, "assert", native_assert);
    
    defineNative(pVM, "loadConfig", nativeLoadConfig);

    register_math_globals(pVM);
    { extern Value native_global_min(int, Value*);
      extern Value native_global_max(int, Value*);
      extern Value native_global_sum(int, Value*);
      extern Value native_global_any(int, Value*);
      extern Value native_global_all(int, Value*);
      // Polymorphic min/max must register after the Math globals
      // (defineNative overwrites): collection form for a single
      // sequence argument, numeric-variadic otherwise.
      defineNative(pVM, "min", native_global_min);
      defineNative(pVM, "max", native_global_max);
      defineNative(pVM, "sum", native_global_sum);
      defineNative(pVM, "any", native_global_any);
      defineNative(pVM, "all", native_global_all); }
    register_string_globals(pVM);
    register_io_globals(pVM);
    register_system_natives(pVM);
}

