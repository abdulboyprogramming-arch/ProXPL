# ProX Programming Language Specification

**Version:** 1.7.0  
**Status:** Living Specification  
**Date:** December 2026  
**Author:** ProXPL Design Team  

---

## 1. Introduction

### 1.1. Purpose
This document defines the formal specification of the **ProX Programming Language** (ProXPL). It serves as the authoritative reference for the language's syntax, semantics, type system, and execution model. This specification is intended for compiler implementers, tool developers, and advanced users requiring precise knowledge of the language behavior.

### 1.2. Scope
This specification describes the core language features, including lexical structure, grammar, type system, memory model, and standard library interfaces. It distinguishes between mandatory language features and implementation-specific behaviors.

### 1.3. Goals
ProXPL is designed with the following key objectives:
- **Performance**: Predictable performance suitable for systems programming and backend development.
- **Clarity**: A clean, readable syntax inspired by Python and JavaScript to reduce cognitive load.
- **Scalability**: Support for large codebases through a robust module system and static typing.
- **Safety**: Compile-time type safety to eliminate common classes of runtime errors.

### 1.4. Non-Goals
- **Undefined Behavior**: The language aims to minimize undefined behavior; however, unsafe interfaces (FFI) are provided for system-level access.
- **Dynamic Typing**: While type inference is supported, ProXPL is fundamentally statically typed.

---

## 2. Language Overview

ProXPL is a statically-typed, general-purpose programming language. It combines the expressive high-level syntax of scripting languages with the performance characteristics of compiled languages.

### 2.1. Design Philosophy
- **Explicit is better than implicit**, except where type inference improves readability without sacrificing safety.
- **Composition over inheritance**, favoring interfaces and traits (planned) over deep class hierarchies.
- **Batteries included**, providing a comprehensive standard library for common tasks.

### 2.2. Intended Use Cases
- specific Systems tooling and CLI applications.
- High-performance web servers and network services.
- Embedded logic and game scripting.
- Cross-platform application development.

---

## 3. Lexical Structure

ProXPL source code is encoded in UTF-8.

### 3.1. Formatting
The language is free-form. Whitespace (spaces, tabs, newlines) acts as a token separator but is otherwise ignored, except in string literals. `prox fmt` canonicalizes layout: re-indentation by brace depth, collapsed internal whitespace, and normalized operator spacing (`a + b`, `x += 5`; slices, optional chains, and unary operators stay tight). `prox fmt --check` exits 1 when any file would change, for CI gating. Semicolons (`;`) are recommended to terminate statements but arguments may vary on strict enforcement in future versions (current grammar requires valid statement termination).

### 3.2. Identifiers
Identifiers name variables, types, functions, and other entities.
- **Pattern**: `[a-zA-Z_][a-zA-Z0-9_]*`
- **Case Sensitivity**: Identifiers are case-sensitive. `myVar` and `myvar` are distinct.

### 3.3. Keywords
The following tokens are reserved and cannot be used as identifiers:

| Declaration | Control Flow | Types/Values | OOP/Async | Modules |
| :--- | :--- | :--- | :--- | :--- |
| `let` | `if` | `true` | `class` | `use` |
| `const` | `else` | `false` | `new` | `import` |
| `func` | `while` | `null` | `this` | `from` |
| `native` | `for` | `void` | `super` | `as` |
| `extern` | `return` | `int` | `extends` | |
| | `break` | `float` | `interface` | |
| | `continue` | `bool` | `static` | |
| | `switch` | `string` | `async` | |
| | `case` | | `await` | |
| | `default` | | | |
| | `try` | | `context` | |
| | `catch` | | `layer` | |
| | `throw` | | `activate` | |

### 3.4. Literals

- **Integer Literals**: Decimal (`123`), Hexadecimal (`0x7B`), Binary (`0b1111011`).
- **Floating-Point Literals**: Decimal with fractional part or exponent (`3.14`, `1.0e-5`).
- **Boolean Literals**: `true`, `false`.
- **String Literals**: Enclosed in double quotes (`"hello"`). access escape sequences: `\n`, `\t`, `\r`, `\"`, `\\`.
- **Null Literal**: `null`.

### 3.5. Comments
- **Line Comments**: Begin with `//` and continue to end of line.
- **Block Comments**: Begin with `/*` and end with `*/`. Nesting is not supported.

---

## 4. Syntax and Grammar

The grammar is defined using Extended Backus-Naur Form (EBNF) notation.

### 4.1. Declarations
A program consists of a sequence of declarations.

```ebnf
program      ::= declaration* EOF
declaration  ::= funcDecl | varDecl | classDecl | contextDecl | statement
```

#### 4.1.3. Context Declaration
Contexts group behavioral layers.

```ebnf
contextDecl ::= "context" IDENTIFIER "{" layerDecl* "}"
layerDecl   ::= "layer" IDENTIFIER "{" funcDecl* "}"
```

#### 4.1.1. Variable Declaration
Variables are declared using `let` (mutable) or `const` (immutable).

```ebnf
varDecl ::= "let" IDENTIFIER ( ":" type )? ( "=" expression )? ";"
          | "const" IDENTIFIER ( ":" type )? "=" expression ";"
```

#### 4.1.2. Function Declaration
Functions are declared with the `func` keyword. Parameters may optionally define types.

```ebnf
funcDecl ::= "func" IDENTIFIER "(" parameters? ")" ( ":" type )? block
parameters ::= IDENTIFIER ( ":" type )? ( "=" expression )? ( "," IDENTIFIER ( ":" type )? ( "=" expression )? )*
```

### 4.2. Statements
Statements execute actions or control flow.

```ebnf
statement ::= exprStmt
            | ifStmt
            | whileStmt
            | forStmt
            | returnStmt
            | deferStmt
            | block
            | tryStmt
            | activateStmt
deferStmt ::= "defer" ( statement | "{" statement* "}" )
```

- **Activate**: `activate "(" IDENTIFIER ")" block` Enables a context for the duration of the block.

- **Block**: `{ statement* }` introduces a new scope.
- **If**: `if (expr) stmt (else stmt)?`
- **While**: `while (expr) stmt`
- **For**: `for (init?; cond?; incr?) stmt`
- **For-In**: `for IDENT in expr stmt` (parentheses around `IDENT in expr` optional). Iterates lists/tensors by element, strings by character, and dictionaries by key; the collection is evaluated once and the loop variable is scoped to the loop. `break`/`continue` behave as in `while`.
- **Return**: `return expr? ";"`
- **Defer**: `defer stmt` or `defer { stmts }` registers cleanup that runs when the enclosing function frame returns — on every exit path, including explicit `return` (the return value is preserved) — in LIFO order when several are registered. The deferred statement is evaluated at exit time, so captured variables are read by reference (final values are observed, unlike Go's snapshotted call arguments). A `defer` at top level runs at script exit. If a function frame is unwound by an exception, its pending defers are discarded without running. If a deferred statement itself throws, the exception unwinds to the nearest enclosing handler and the remaining defers of that frame are discarded.

### 4.3. Expressions
Expressions evaluate to a value. Precedence follows standard C/Java rules.

```ebnf
expression ::= assignment
assignment ::= IDENTIFIER "=" assignment
             | ternary
ternary    ::= coalesce ( "?" expression ":" ternary )?
coalesce   ::= logicOr ( "??" logicOr )*
logicOr    ::= logicAnd ( "||" logicAnd )*
logicAnd   ::= equality ( "&&" equality )*
equality   ::= comparison ( ( "!=" | "==" | "in" ) comparison )*
comparison ::= term ( ( ">" | ">=" | "<" | "<=" ) term )*
term       ::= factor ( ( "-" | "+" ) factor )*
factor     ::= unary ( ( "/" | "*" | "%" ) unary )*
unary      ::= ( "!" | "-" | "~" | "+" ) unary | range
range      ::= call ( ( ".." | "..=" ) unary )*
call       ::= primary ( "(" arguments? ")" | "." IDENTIFIER
             | "?." IDENTIFIER ( "(" arguments? ")" )?
             | "?." "[" expression "]" | "[" expression "]" )*
primary    ::= NUMBER | STRING | "true" | "false" | "null"
             | "(" expression ")" | IDENTIFIER
             | "[" elements? "]" | "{" members? "}"
             | "[" expression "for" IDENTIFIER "in" expression ("if" expression)? "]"
             | "{" expression ":" expression "for" IDENTIFIER "in" expression ("if" expression)? "}"
             | TEMPLATE_STRING
```

**List comprehensions.** `[value for var in iterable]` builds a list by iterating `iterable` (a list, a tensor, or a string — strings iterate by character) and collecting `value` for each binding of `var`; an optional trailing `if cond` keeps only matching elements. The loop variable is scoped to the comprehension (it neither leaks nor clobbers an outer variable of the same name), comprehensions nest, and they may appear in any expression position: `[x * x for x in [1, 2, 3] if x > 1]` is `[4, 9]`. The iterable is evaluated once. The dictionary form `{key: value for var in iterable if cond}` works the same way, inserting `dict[key] = value` per element (keys must be strings, as with all dictionary keys; later duplicates overwrite earlier ones).

**Range literals.** `a..b` builds the list `[a, a+1, ..., b)` and `a..=b` includes `b`; descending or empty bounds yield `[]`. Range binds at unary level — tighter than `+`/`-` — so write compound bounds parenthesized: `1..(n + 1)`. The low bound may carry a prefix operator (`-5..5` starts at `-5`). Ranges over floats step by `1.0`.

**Membership and repetition.** `item in container` tests membership with value equality: in a list it scans elements, in a tensor it compares numerically, in a dictionary it checks for the key (a string), and in a string it checks for a substring; other shapes are catchable runtime errors. `*` repeats strings and lists: `"ab" * 3` is `"ababab"`, `[0] * 3` is `[0, 0, 0]` (either operand order); a non-positive count yields the empty string/list. `in` binds at equality level. `+` also concatenates two lists into a new list (`[1] + [2]` on list values — operands are not mutated), distinct from tensor elementwise addition, which numeric literals and tensor values keep.

**Comments.** `//` line comments and `/* */` block comments, plus `#` line comments — the latter makes `#!/usr/bin/env prox` shebang scripts directly executable.

**Tail calls.** A `return f(args)` where `f` is the enclosing function itself is a tail call: the frame is reused (upvalues close first), so self-recursion in tail position runs in O(1) stack at any depth. Mutual recursion and calls through variables/lambdas use ordinary frames.

**Method calls.** `receiver.name(args)` compiles to an invoke: instances and classes dispatch to methods (no bound-method allocation), modules to their exports, and built-in receivers to a core native set — strings (`upper`, `lower`, `trim`, `len`/`length`, `split`, `contains`, `indexOf`, `replace`, `startsWith`, `endsWith`, `slice`), lists (`push`, `pop`, `len`/`length`), dictionaries (`keys`, `values`, `get`, `items`, `update`, `pop`, `has`, `clear`, `len`/`length`, plus calling closures stored under keys), tensors (`len`/`length`) — with the receiver as the first argument. Richer operations live in the standard libraries; when imported, other methods dispatch to the matching static method with the receiver first — `StringUtils` for strings (`reverse`, `capitalize`, `title`, ... after `use std.lib.str;`) and `Collections` for lists/tensors (`sort`, `map`, `filter`, `zip`, `enumerate`, `sum`, `first`, `last`, `count`, `slice`, `sortBy`, `sortWith`, ... after `use std.lib.collections;`). A global `range(stop)`, `range(start, stop)`, or `range(start, stop, step)` builtin builds the same lists as range literals; `zip(a, b)` pairs truncated to the shorter input, `enumerate(xs)` yields `[[0, x0], ...]`, and `sorted(xs)` returns a new sorted list without mutating its input (`sorted(xs, keyFn)` sorts by computed keys) — all three accept lists, tensors, and strings. `sum(xs)` totals the numeric elements (0 when empty), `any(xs)`/`all(xs)` test element truthiness (only `null` and `false` are falsey), and `min`/`max` accept either numeric arguments (`max(1, 5, 3)`) or a single sequence (`max(xs)`, `null` when empty). `Collections.any`/`all` additionally take an optional predicate, enabling method syntax such as `xs.any(pred)`. `shuffle(xs)` Fisher-Yates shuffles a list or tensor in place and returns it; `choice(xs)` draws one element (`null` when empty) — both reproducible after `seed(n)`. Numeric globals include `clamp(x, lo, hi)`, `gcd`/`lcm`, `sign`, `hypot`, `atan2`, `log2`, `log10`, `degrees`, `radians`, `sinh`, `cosh`, and the classifiers `is_nan`, `is_inf`, `is_finite` (also in `std.native.math`). `type_of(x)` (equivalently the `typeof x` operator) returns the type name as a string. `assert(cond[, message])` raises a catchable runtime error carrying the message when `cond` is falsey (only `null` and `false` are). The native `std.native.collections` module's `map`/`filter`/`any`/`all`/`reduce` likewise accept ProXPL closures (called synchronously) on lists, tensors, and strings.

**Default parameters.** Trailing parameters may declare defaults (`func greet(name, punct = "!")`); omitted arguments take the default, evaluated per call — only when omitted — and later defaults may reference earlier parameters. A required parameter after a defaulted one is a parse error. Calling with too few or too many arguments is a catchable runtime error.

**Variadic parameters.** A trailing `...name` parameter collects any overflow arguments into a fresh list (`func total(...nums)`, `func f(first, ...rest)`), on functions, lambdas, and methods alike; it is empty when no arguments overflow. It may follow defaulted parameters (defaults fill their slots first, then overflow collects). `rest` forwards naturally with a spread call (`f(...rest)`). A variadic parameter must be last, cannot carry a default, and needs a name — violations are parse errors. Too few arguments for the fixed parameters is a catchable runtime error. Type annotations on the variadic parameter are not supported.

**Safe navigation and coalescing.** `recv?.name`, `recv?.[index]`, `recv?.[start:end:step]`, and `recv?.method(args)` evaluate to `null` when `recv` is `null`, without evaluating the access, the slice bounds, or the arguments; chained `?.` propagates `null` (so `a?.b?.c` is safe throughout). On a non-null receiver they behave exactly like `.`/`[]`/calls — a missing property on a non-null receiver is still an error. `a ?? b` evaluates to `a` when `a` is not `null` (which means `0`, `""`, and `false` pass through untouched), and to `b` otherwise; `b` is evaluated only when needed. `??` binds looser than `||` and tighter than the ternary conditional.

**Spread.** `...` splices a sequence in three positions, evaluating operands left-to-right exactly once. In a list literal, `[...seq, e1, ...seq2]` appends every element of each spread operand in order (lists by element, tensors by row/value, strings by character) alongside the plain elements; the result is a list and is never a tensor literal. In a dictionary literal, `{...dict, "k": v}` shallow-merges each spread dictionary in order, later entries winning. In a call, `f(a, ...seq, b)` expands the sequence into argument positions. Spread operands of the wrong kind, calls of non-callables, and arity mismatches are catchable runtime errors. Method calls (`obj.m(...seq)`, `recv?.m(...seq)`) and constructors (`new Cls(...seq)`) spread the same way, dispatching exactly like their non-spread forms for every receiver kind. Spread elements are not allowed inside comprehensions (parse error).

**Unary plus.** `+x` is a numeric identity: numbers pass through unchanged and any other operand is a catchable runtime error. It does not mutate its operand (unlike `++x`).

**Increment and decrement.** Prefix `++x`/`--x` and postfix `x++`/`x--` apply to variables, properties, and indices (including in `for` headers). Postfix yields the old value, prefix the new. Targets must hold numbers; a non-numeric target is a catchable runtime error raised before any store.

**Type tests.** `value is Type` and `value is not Type` (comparison precedence) test runtime types: `int` requires an integral number, `float`/`number` accept any number, and `string`/`str`, `bool`, `null`, `list`, `tensor`, `dict`, `function`, `class`, `module`, `object` match their runtime types. Any other name is a class test over the instance hierarchy (`puppy is Animal`); class values test against their own hierarchy.

**String indexing.** `s[i]` yields the one-character string at position `i`, bounds- and type-checked with catchable errors. Strings are immutable: indexed assignment is not permitted.

**Indexing and slicing.** Negative indices wrap once, Python-style (`xs[-1]` is the last element, `xs[-len]` the first), for lists, tensors, and strings, on both reads and writes; indices outside `[-len, len)` are catchable runtime errors. 1-D tensors accept numeric index assignment; ND tensors accept assignment of a shape-matching row tensor. Slice syntax `seq[start:end:step]` builds a new list, tensor, or string with Python semantics: every part is optional (`xs[:]`, `xs[2:]`, `xs[::-1]`), omitted bounds take direction-dependent defaults, negative bounds wrap once and clamp into range, and negative steps walk backwards. ND tensors slice along the first axis. Slices are copies, and assigning to a slice (`xs[0:2] = ...`) is a parse error. Note the legacy `Collections.slice(xs, start, end)` static keeps its older clamped semantics (negative bounds become 0) rather than Python-style wrapping.

**Slice assignment.** `xs[a:b:c] = values` assigns into the slice selected with the same bounds normalization as slice reads. At step 1 it splices Python-style (the list may grow or shrink; omitted bounds mean the whole sequence). Extended slices (step other than 1, including negative) require the value to have exactly the slice's length and assign positionally. The value may be a list, a tensor (by value, or by row for ND), or a string (assigned by character), and is snapshotted before assignment, so aliasing the target is safe. Tensor targets are fixed-size: lengths and shapes must match exactly and are never resized. Strings are immutable (catchable error), and compound assignment operators (`+=` and friends) on slices are parse errors.

**Template literals.** Backtick strings interpolate `${expression}` parts; each part is converted with the same formatting as `to_string`, and the result is always a string (even for a lone interpolation). `\${` escapes a literal `${`.

---

## 5. Type System

ProXPL employs a **static type system** with extensive **type inference**. Types are checked at compile-time to ensure safety.

### 5.1. Primitive Types
The type system distinguishes logical types, though implementation representations may vary (e.g., boxing).

| Type | Description |
| :--- | :--- |
| `int` | Signed 64-bit integer (compile-time constraint). |
| `float` | 64-bit IEEE 754 floating point number. |
| `bool` | Boolean value (`true` or `false`). |
| `string` | Immutable sequence of UTF-8 characters. |
| `void` | Absence of value (return type only). |
| `any` | Dynamic type (escape hatch from static checking). |

> **Note**: In the current version 1.0 Runtime, `int` and `float` may both be represented as double-precision floats (NaN tagging), limiting accurate integer precision to 53 bits.

### 5.2. Composite Types
- **List**: Mutable, ordered collection of values (`[1, 2, 3]`). Heterogeneous if typed as `List<any>`.
- **Dictionary**: Key-value map (`{"key": "value"}`). Receiver methods: `keys()`, `values()`, `get(key, default?)`, `items()` (key/value pairs), `update(other)` (merge with overwrite; returns the receiver for chaining), `pop(key, default?)`, `has(key)`, and `clear()`.
- **Function**: First-class function type.

### 5.3. Object Types
- **Class**: User-defined type containing fields and methods.
- **Interface**: Abstract definition of behavior (method signatures).
- **Instance**: Concrete instance of a Class.
- **Enum**: A named set of integer constants (`enum Color { Red, Green = 10, Blue }`). Members are static constants on a synthesized class; auto values start at 0 and increment by 1; an explicit integer literal (negative values allowed, e.g. `None = -1` or `-(5)`) sets that member's value and resumes auto-numbering at value+1. Members compose as ordinary integers.
- **Actor**: A class-like construct (`actor Counter { receive GetCount { ... } }`) whose messages are delivered **synchronously** in the sender's thread: `counter ! Ping` invokes the matching `receive` handler immediately; `counter ? GetCount` additionally returns the handler's value. Unhandled messages raise a catchable runtime exception. There is no fiber/scheduler: `spawn expr` is a prefix that evaluates `expr`, which is how the documented `let c = spawn Counter();` starts an actor (construction is immediate).
- **Channel**: A capacity-bounded buffered queue (`let ch = Channel(2); ch ! 1; let v = ch ? ignored;`). Send/receive are synchronous; sending to a full open channel or receiving from an empty open channel raises a catchable error; after `chan_close(ch)`, buffered values remain receivable, then receives fail. `len(ch)`/`chan_len(ch)` report the buffered count.

### 5.4. Type Inference
The compiler infers types for variables initialized at declaration.
```javascript
let x = 10; // Inferred as int
let y = x;  // Inferred as int
```
Function parameters defaulting to `any` if not annotated in the current grammar, though strict mode requires explicit types.

---

### 5.5. Pattern Matching
`match` desugars to `switch` (value equality, no fallthrough). Arms use `case <pattern> => <statement>`, or a bare `<pattern> => <statement>`; `_` matches anything (default); patterns are ordinary expressions; arm bodies are ordinary statements. Binder patterns (`case Result.Ok(v) =>`) and match-as-expression are not supported — use `switch` with a variable, or `if` chains.

---

## 6. Memory Model

### 6.1. Allocation
- **Values**: Primitive types (booleans, numbers, null) are typically passed by value.
- **Objects**: Complex types (strings, lists, instances) are allocated on the heap and accessed via references.

### 6.2. Garbage Collection
ProXPL manages memory automatically using a **Mark-and-Sweep Garbage Collector**.
- **Reachability**: Objects are retained as long as they are reachable from the root set (global variables, stack, upvalues).
- **Cycles**: The GC can handle reference cycles.
- **Trigger**: GC is triggered based on allocation pressure or explicit request (`std.gc.collect()`).

### 6.3. Lifetime
Variables declared in a block (`{}`) exist until the end of that block. Objects created within the block persist as long as references exist.

---

## 7. Execution Model

ProXPL defines a dual-mode execution environment.

### 7.1. Bytecode Interpretation (Default)
The source code is compiled to platform-independent **bytecode**.
- **VM**: A stack-based Virtual Machine executes the bytecode.
- **Chunk**: Bytecode is organized into chunks containing instructions and constants.
- **Performance**: Optimization passes (constant folding, dead code elimination) occur during bytecode generation.

### 7.2. Native Compilation (AOT)
ProXPL supports Ahead-of-Time (AOT) compilation via an **LLVM Backend**.
- Transforms ProXPL intermediate representation (IR) into LLVM IR.
- Compiles to native machine code for maximum performance.
- Eliminates interpretation overhead.

### 7.3. Concurrency
ProXPL integrates **asynchronous execution** directly into the runtime.
- **Async/Await**: Syntax for non-blocking operations.
- **Coroutines**: Built on top of LLVM Coroutines (or fibers in VM), allowing functions to suspend and resume state.
- **Event Loop**: Scheduler manages execution of Tasks.

---

## 8. Error Handling

### 8.1. Compile-Time Errors
The compiler detects:
- Syntax errors.
- Type mismatches (e.g., adding `bool` to `float`).
- Argument count mismatches and calls of non-functions.

### 8.2. Runtime Errors
Runtime conditions that cannot be checked statically raise specific errors:
- **Exceptions**: Structured mechanism using `try` / `catch (e)` / `throw`. Undefined variables raise catchable runtime errors naming the variable. The `resilient { ... } recovery (e) { ... }` statement is the fault-tolerance form: if the body raises, the recovery block runs with the error message bound to the recovery variable; the binding and the whole recovery clause are optional — without a clause, errors are swallowed and execution continues after the statement. The recovery variable is scoped to the recovery block. Exceptions raised by closures invoked synchronously from natives (for example inside `collections.map(xs, fn)` or `xs.sortBy(fn)`) unwind to handlers outside the native call exactly like ordinary calls.
- **Panic**: Unrecoverable system errors (e.g., Stack Overflow, Out of Memory) terminate the process.

---

## 9. Standard Library

The rigid, versioned Standard Library provides essential capabilities protected by stability guarantees.

### 9.1. Modules
- **`std.core`**: Fundamental types and assertions.
- **`std.io`**: File and console I/O.
- **`std.math`**: Mathematical functions and constants.
- **`std.sys`**: System interaction (env vars, processes).
- **`std.net`**: Networking capabilities (planned).

### 9.2. Stability
APIs within the `std` namespace follow semantic versioning. Breaking changes occur only in major version increments.

---

## 10. Foreign Function Interface (FFI)

ProXPL allows binding to native system libraries.
- **`extern` keyword**: Defines signatures for external C functions.
- **Dynamic Loading**: Libraries (`.dll`, `.so`) are loaded at runtime.
- **Type Mapping**: ProXPL types are marshaled to C-compatible types (Number → double/int, String → char*).

```javascript
extern "kernel32.dll" "Sleep" func sleep(ms);
```

---

## 11. Undefined and Implementation-Defined Behavior

### 11.1. Implementation-Defined
- **Integer Size**: Currently mapped to double-precision float (53-bit SAFE_INT). Future versions may implement strict 64-bit integers.
- **Hash Order**: Iteration order of Dictionaries is implementation-dependent (not guaranteed).

### 11.2. Undefined Behavior
- Modifying a collection while iterating over it.
- Accessing FFI pointers incorrectly.
- Relying on specific GC timing.

---

## 12. Future Evolution

ProXPL evolves through a Request for Comments (RFC) process. Breaking changes are reserved for major integer releases. The roadmap includes Generic Programming and Pattern Matching for v2.0.

***
*End of Specification*
