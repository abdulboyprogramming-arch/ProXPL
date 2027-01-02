// --------------------------------------------------
//   Project: ProX Programming Language (ProXPL)
//   Author:  ProgrammerKR
//   Created: 2025-12-25
//   Copyright © 2025. ProXentix India Pvt. Ltd.  All rights reserved.
// --------------------------------------------------

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../include/common.h"
#include "../../include/vm.h"
#include "../../include/value.h"
#include "../../include/object.h"

extern VM vm;

// Helper
static void defineModuleFn(ObjModule* module, const char* name, NativeFn function) {
    ObjString* nameObj = copyString(name, (int)strlen(name));
    push(&vm, OBJ_VAL(nameObj));
    push(&vm, OBJ_VAL(newNative(function)));
    tableSet(&module->exports, nameObj, peek(&vm, 0));
    pop(&vm);
    pop(&vm);
}

// type_of(val) -> String
static Value native_type_of(int argCount, Value* args) {
    if (argCount < 1) return NIL_VAL;
    Value v = args[0];
    
    if (IS_NULL(v)) return OBJ_VAL(copyString("null", 4));
    if (IS_BOOL(v)) return OBJ_VAL(copyString("bool", 4));
    if (IS_NUMBER(v)) return OBJ_VAL(copyString("number", 6));
    
    if (IS_OBJ(v)) {
        switch (OBJ_TYPE(v)) {
            case OBJ_STRING: return OBJ_VAL(copyString("string", 6));
            case OBJ_CLOSURE:
            case OBJ_FUNCTION: return OBJ_VAL(copyString("function", 8));
            case OBJ_NATIVE: return OBJ_VAL(copyString("native", 6));
            case OBJ_MODULE: return OBJ_VAL(copyString("module", 6));
            case OBJ_LIST: return OBJ_VAL(copyString("list", 4));
            case OBJ_DICTIONARY: return OBJ_VAL(copyString("dictionary", 10));
            case OBJ_TENSOR: return OBJ_VAL(copyString("tensor", 6));
            case OBJ_CLASS: return OBJ_VAL(copyString("class", 5));
            case OBJ_INSTANCE: {
                ObjInstance* instance = AS_INSTANCE(v);
                if (instance->klass && instance->klass->name) {
                    return OBJ_VAL(copyString(instance->klass->name->chars, instance->klass->name->length));
                }
                return OBJ_VAL(copyString("instance", 8));
            }
            case OBJ_BOUND_METHOD: return OBJ_VAL(copyString("method", 6));
            case OBJ_FOREIGN: return OBJ_VAL(copyString("foreign", 7));
            case OBJ_TASK: return OBJ_VAL(copyString("task", 4));
            case OBJ_CHANNEL: return OBJ_VAL(copyString("channel", 7));
            default: return OBJ_VAL(copyString("object", 6));
        }
    }
    
    return OBJ_VAL(copyString("unknown", 7));
}

ObjModule* create_std_reflect_module() {
    ObjString* name = copyString("std.native.reflect", 18);
    push(&vm, OBJ_VAL(name));
    ObjModule* module = newModule(name);
    push(&vm, OBJ_VAL(module));
    
    defineModuleFn(module, "type_of", native_type_of);

    pop(&vm);
    pop(&vm);
    return module;
}

// Global alias so `type_of(x)` (and the `typeof x` operator, which
// the parser desugars to it) work without importing reflect.
Value native_global_type_of(int argCount, Value* args) {
    return native_type_of(argCount, args);
}

// $type_is(value, "Name") - backs the `is` / `is not` operators.
// Primitive names map to runtime type checks (int requires an
// integral number; float/number accept any number); any other name
// is treated as a class name and matched against the instance's
// class hierarchy (or the class's own hierarchy for class values).
static bool typeNameEq(ObjString* s, const char* lit) {
    size_t n = strlen(lit);
    return s->length == (int)n && memcmp(s->chars, lit, n) == 0;
}

static bool classChainMatches(struct ObjClass* klass, ObjString* name) {
    int guard = 0;
    while (klass != NULL && guard++ < 10000) {
        if (klass->name != NULL && typeNameEq(klass->name, name->chars)) return true;
        klass = klass->superclass;
    }
    return false;
}

Value native_global_type_is(int argCount, Value* args) {
    if (argCount < 2 || !IS_STRING(args[1])) return BOOL_VAL(false);
    Value v = args[0];
    ObjString* name = AS_STRING(args[1]);

    if (typeNameEq(name, "int")) {
        return BOOL_VAL(IS_NUMBER(v) && isfinite(AS_NUMBER(v)) &&
                        trunc(AS_NUMBER(v)) == AS_NUMBER(v));
    }
    if (typeNameEq(name, "float") || typeNameEq(name, "number")) {
        return BOOL_VAL(IS_NUMBER(v));
    }
    if (typeNameEq(name, "string") || typeNameEq(name, "str")) {
        return BOOL_VAL(IS_STRING(v));
    }
    if (typeNameEq(name, "bool")) return BOOL_VAL(IS_BOOL(v));
    if (typeNameEq(name, "null")) return BOOL_VAL(IS_NULL(v));
    if (typeNameEq(name, "list")) return BOOL_VAL(IS_LIST(v));
    if (typeNameEq(name, "tensor")) return BOOL_VAL(IS_TENSOR(v));
    if (typeNameEq(name, "dict") || typeNameEq(name, "dictionary")) {
        return BOOL_VAL(IS_DICTIONARY(v));
    }
    if (typeNameEq(name, "function")) {
        return BOOL_VAL(IS_CLOSURE(v) || IS_FUNCTION(v) || IS_NATIVE(v) ||
                        IS_BOUND_METHOD(v));
    }
    if (typeNameEq(name, "native")) return BOOL_VAL(IS_NATIVE(v));
    if (typeNameEq(name, "class")) return BOOL_VAL(IS_CLASS(v));
    if (typeNameEq(name, "module")) return BOOL_VAL(IS_MODULE(v));
    if (typeNameEq(name, "object")) return BOOL_VAL(IS_OBJ(v));

    if (IS_INSTANCE(v)) {
        return BOOL_VAL(classChainMatches(AS_INSTANCE(v)->klass, name));
    }
    if (IS_CLASS(v)) {
        return BOOL_VAL(classChainMatches(AS_CLASS(v), name));
    }
    return BOOL_VAL(false);
}

