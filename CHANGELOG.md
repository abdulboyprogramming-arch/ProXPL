# ProXPL Changelog

All notable changes to the ProXPL programming language will be documented in this file.

## [1.7.0] - 2027-01-01
### Added
- **Bytecode Verifier**: Decode pass (opcode legality, truncation, constant bounds, jump alignment, tensor/upvalue limits, handler ranges) plus CFG dataflow stack-depth propagation, run before execution in `interpret`, `interpretChunk`, `interpretAST`, and `OP_USE`. `PROXPL_NO_VERIFY=1` disables it. New `tests/vm/verifier_test.c` (18 checks).
- **Static Type Checking Wiring**: `checkTypes` now gates the CLI (exit 65), `interpretAST` (refuses ill-typed programs), and module imports (`OP_USE` step 3b). Return annotations are matched (numeric kinds interchangeable by design), call arity/argument types are enforced, and methods no longer register as bare symbols (`suppressNextFuncDefine`). New `tests/vm/type_checker_test.c` (26 checks; upstream issue #40).
- **Numeric Literal Typing**: Integer-spelled whole literals are `INT`; decimal/exponent spellings (`0.0`, `1e3`) and fractional values are `FLOAT` (parser records spelling in `LiteralExpr.isFloatLiteral`). Arithmetic promotion and INT→FLOAT widening already existed in the checker and now apply to literals.
- **Per-VM Garbage Collection (upstream issue #39)**: `reallocate()`, `markObject()`/`markValue()`, and `markTable()` take the owning `VM*`; collector state (gray stack, byte accounting, next-GC threshold, re-entrancy guard) lives on the VM struct; `collectGarbage(pvm)` sweeps only that VM. Allocation macros (`ALLOCATE`/`GROW_ARRAY`/`FREE_ARRAY`/`FREE`) take the VM as first argument. New `tests/vm/gc_instance_test.c` (14 checks): two-instance accounting, collect-one-leaves-other-unaffected, stack/global roots, interleaved stress. Documented residual: `object.c` convenience constructors and `chunk.c` buffers still account to the global VM (see `gc.h`).
- **FFI**: Union argument storage, full-width pointer returns by default, and `PROXPL_FFI_DOUBLE_RETURN=1` opt-in for double returns *and* argument marshalling (process-wide). New runtime test `tests/misc/ffi_test.prox` (auto-skipped in stub builds).
- **Standard Library**: `collections.sort` for lists and tensors, O(1) `Queue` dequeue, shell-free `process.exec_file`/`exec_output` (fork+execvp / CreateProcessA; exit code or captured stdout, never a shell).
- **Actors**: Synchronous `!`/`?` message passing (`OP_ACTOR_SEND`/`OP_ACTOR_REQUEST`) with `receive` handlers matched by tag, by payload type, then wildcard. Unhandled messages raise catchable exceptions; `spawn expr` parses and evaluates its operand (actor construction is already immediate; there is no fiber/scheduler).
- **Enums & Match**: `enum` declarations desugar to static class constants (auto-numbering with explicit numeric overrides); `match` statements desugar to `switch` with equality patterns and `_` wildcard. Binder patterns and match-as-expression are documented limitations.
- **Channels**: `Channel(capacity)` buffered queues with `!` send / `?` receive, `chan_close`/`chan_len`, and `len()` support. Full/empty synchronous operations fail loudly and catchably instead of blocking.
- **Dictionary Dot Access**: `d.key` reads `d["key"]` and `d.key = v` writes it (missing keys read as `null`, matching subscript semantics).
- **Enum Negative Values**: explicit negative integer literals (`None = -1`, `-(5)`) set the member value and resume auto-numbering at value+1.
- **StringBuilder** (`use std.lib.str;`): amortized string building over a growable native buffer — the replacement for quadratic `s = s + chunk` loops (measured: 20k appends ~270 ms → ~7 ms).
- **Class Field Initializers**: `let y = expr;` in a class body now runs in `init` (synthesized when none is declared, otherwise prepended). Fields without initializers keep the previous unset semantics.
- **CLI**: `prox --help` prints real compiler usage; `prox inspect --ir`/`--optimized-ir` dump real SSA IR (with constant folding and dead-code elimination); honest `--ast`/`--llvm` messages. `prox --check` validates without executing (0/65/74), including `prox run --check <file>`.
- **Printing & REPL**: Collections print recursively (`[1, "a", [2]]`); the REPL handles multi-line input with `...` continuations, auto-semicolons, and echoes bare expression results.
- **PRM**: `prox prm <cmd>` dispatch with real `test`/`clean`/`watch`/`install`/`remove`/`list`/`update`/`outdated`/`audit`/`config`/`cache`/`link`/`unlink`/`exec`/`why`, plus a lockfile created on install and refreshed on update.
- **List Comprehensions**: `[value for var in iterable if cond]` over lists, tensors, and strings (by character), usable in any expression position with a comprehension-scoped loop variable (parser desugaring to an immediately-invoked lambda). New `tests/language/test_comprehensions.prox`.
- **Safe Navigation & Coalescing**: `?.` property/index/method access that yields `null` on a null receiver without evaluating the access or its arguments, and `??` null coalescing that falls back only on `null` (`0`/`""`/`false` pass through). Two new opcodes (`OP_JUMP_IF_NIL`/`OP_JUMP_IF_NOT_NIL`) carry verifier stack effects. New `tests/language/test_safe_navigation.prox`.
- **String Indexing**: `s[i]` returns the one-character string at position `i` with bounds/type checks and catchable errors.
- **Collections Helpers**: `Collections.sum` (native delegation, now tensor-aware), `min`, `max`, `zip`, and `enumerate` in `std.lib.collections`. New `tests/integration/test_collections_helpers.prox`.
- **Dictionary Comprehensions & Range Literals**: `{k: v for x in xs if c}` builds dictionaries with the same parser desugaring as list comprehensions; `a..b` / `a..=b` build numeric ranges (unary-level binding, parenthesize compound bounds). New `tests/language/test_ranges.prox`; dictionary checks added to `test_comprehensions.prox`.
- **Membership & Repetition**: `item in container` (list scan, tensor compare, dictionary key, string substring; catchable errors on misuse via new `OP_IN`) and `*` repetition for strings and lists in either operand order. New `tests/language/test_in_operator.prox` (28 checks).
- **For-In Loops**: `for v in collection { ... }` (parenthesized form too) over lists/tensors by element, strings by character, dictionaries by key; collection evaluated once, loop variable scoped, break/continue correct. New `tests/language/test_for_in.prox`.
- **Method Syntax**: `receiver.name(args)` now compiles to `OP_INVOKE` (new `OP_INVOKE_LONG`; verifier/disassembler support) instead of allocating a bound method per call — instance/class/module dispatch without the allocation, plus built-in receiver methods on strings (`upper`/`lower`/`trim`/`len`), lists (`push`/`pop`/`len`), dictionaries (`keys`/`values`/`len`, and calling closures stored under keys), and tensors (`len`). New `values()` native and `tests/language/test_method_syntax.prox` (17 checks).
- **Increment/Decrement Operators**: prefix and postfix `++`/`--` (previously scanned but rejected by the parser) work on variables, properties, and indices — including `for` headers and negative indices. Postfix yields the old value, prefix the new; targets must hold numbers, enforced before any store so failures never mutate.
- **`is` / `is not` Type Operator**: `value is Type` / `value is not Type` at comparison precedence. Primitives (`int` requires an integral number; `float`/`number` accept any number; `string`/`str`, `bool`, `null`, `list`, `tensor`, `dict`, `function`, `class`, `module`, `object`) and class names with hierarchy semantics (`puppy is Animal`), backed by a retained superclass chain on classes (GC-marked).
- **`assert` Builtin**: `assert(cond[, message])` raises a catchable runtime error carrying the message (visible in `catch`), using language truthiness (only `null`/`false` fail).
- New `tests/language/test_operators.prox` (62 checks) covers all three, including GC-churn hierarchy survival.
- **Formatter Operator Spacing**: `prox fmt` now normalizes spacing around operators with lexer-faithful maximal-munch assembly (`a+b` -> `a + b`, `x+=5` -> `x += 5`, `xs[1:3]` stays tight, `?.`/`..`/unary stay tight), plus single spaces after commas/semicolons. Output is idempotent, verified semantics-identical, covered by a new CTest script test, and `prox fmt --check` remains the CI gate (exit 1 on drift).
- **Safe-Index Slices**: `recv?.[start:end:step]` works alongside safe indexing — `null` receivers yield `null` without evaluating bounds, chained receivers (`d?.a?.[1:3]`) supported, complex receivers are a clean parse error. Covered in `test_indexing_slice.prox` (now 52 checks).
- **Type Checker `len` Fix**: `len(x)` was typed Float, so accumulating `len` into an INT-inferred variable failed checking (`total = total + len(s)`). It now returns Int (FLOAT contexts still accept it).
- **Tooling**: test-runner stdin handling no longer races a SIGPIPE (141) flake — fed via process substitution; `benchmarks/run_prox_benchmarks.py` times the new `bench_slice_index` / `bench_sort_callback` / `bench_string_ops` micro-benchmarks (median-of-N, deterministic checksums printed).
- **NaN Safety Fix**: NaN values used to escape the NaN-boxing number space — `print(sqrt(-1))` or comparing a NaN segfaulted, and `IS_NUMBER` rejected every NaN. `numToValue` now canonicalizes NaN to a signaling-NaN pattern that classifies as a number and reads back as NaN (`sqrt(-1)` prints `nan`, `nan != nan`, `is_nan` works). This is the single boxing choke point for the VM, compiler constants, and all stdlib natives.
- **Indexing Overhaul**: negative indices wrap Python-style for lists, tensors, and strings (get and set; `-1` is the last element); tensor index assignment now works (numeric elements for 1-D, shape-checked row assignment for ND tensors) instead of failing with a generic error; string index assignment reports immutability clearly. New **slice syntax** `seq[start:end:step]` for lists, tensors, and strings with any part omissible, Python bound semantics (defaults, negative wrap, clamping, negative steps), ND tensors slicing the first axis; `str.slice(start, end)` dispatches to the same implementation. (The legacy `Collections.slice` keeps its clamped semantics.) Slice assignment is a parse error. New `tests/language/test_indexing_slice.prox` (43 checks).
- **`typeof` Operator & `type_of` Global**: `typeof x` / `typeof(x)` and a global `type_of(x)` now work without importing reflect (previously the keyword was reserved but unusable in expressions).
- **Math Extras**: `clamp`, `gcd`, `lcm`, `sign`, `hypot`, `atan2`, `log2`, `log10`, `degrees`, `radians`, `sinh`, `cosh`, `is_nan`, `is_inf`, `is_finite` as globals and in `std.native.math`. New `tests/language/test_math_extras.prox` (43 checks).
- **CLI & REPL Polish**: `prox fmt` collapses internal whitespace runs (strings/comments untouched) and `prox fmt --check` now exits 1 when any file would change (previously always 0); the REPL gains `help` and a `quit` alias for `exit`.
- **`shuffle` / `choice`**: `shuffle(seq)` Fisher-Yates shuffles a list/tensor in place and returns it; `choice(seq)` draws one element from a list, tensor, or string (`null` when empty). Both reproducible after `seed(n)`, registered as globals and in `std.native.math`. New `tests/language/test_random_family.prox` (16 checks).
- **Sync-Callback Exception Unwinding**: exceptions raised by closures invoked synchronously from natives (e.g. `collections.map(xs, fn)`, `xs.sortBy(fn)`) now unwind correctly to `try/catch` handlers outside the native call — including through ProXPL wrapper frames and module loads — instead of running the handler and then aborting the script. New `tests/language/test_exception_unwind.prox` (10 checks).
- **O(1) `len(dict)`**: hash tables track a live-entry count alongside the growth-accounting slot count, so dictionary length no longer scans tombstoned slots after deletions.
- **Formatter Indentation**: `prox fmt` no longer leaks one indent level after same-line `{ ... }` pairs.
- **Extended Sorting**: stable `Collections.sortBy(list, keyFn)` (key computed once per element) and `sortWith(list, cmpFn)` (ProXPL comparator), plus keyed global `sorted(xs, keyFn)` (new list; input untouched). Lists/tensors sort in place; string input returns a new string. New `tests/language/test_sort_extended.prox` (16 checks).
- **`resilient` Statement Coverage**: the `resilient { ... } recovery (e) { ... }` fault-tolerance statement now has regression tests (message binding, var-less and clause-less forms, nesting, loop interaction, scoping) and SPEC documentation. New `tests/language/test_resilient.prox` (11 checks).
- **Native Collections Callbacks**: `std.native.collections.map/filter/any/all/reduce` now invoke ProXPL closures (previously only native fn pointers; closures were silently skipped, so `map` returned its input unchanged and `reduce` returned the initial value). A new `vmCallSync` helper drives the interpreter loop until the callee frame returns, mirroring module loading; inputs may also be tensors or strings. Exceptions raised inside such closures unwind correctly to handlers outside the native call (see the sync-callback unwinding entry below). New `tests/language/test_native_collections_callbacks.prox` (21 checks).
- **Import-Free String Builtins & Collections Accessors**: string receivers dispatch `split`/`contains`/`indexOf`/`replace`/`startsWith`/`endsWith` without `use std.lib.str` (joining `upper`/`lower`/`trim`/`len` in the core set); StringUtils-only methods such as `reverse` still require the import. `Collections` gains `first`/`last`/`count`/`slice` (slice bounds clamp), usable as `xs.first()` etc. on lists and tensors. New `tests/language/test_string_builtin_dispatch.prox` (21 checks) and `tests/language/test_collection_accessors.prox` (23 checks).
- **Dictionary Methods**: `d.items()` (key/value pairs), `d.update(other)` (merge with overwrite, returns the receiver for chaining), `d.pop(key, default?)`, `d.has(key)`, and `d.clear()` join the existing `keys()`/`values()`/`get()`. Also fixes `len(dict)` overcounting after deletions (it read the table's slot count, which includes tombstones; it now counts live entries). New `tests/language/test_dict_methods.prox` (30 checks).
- **Aggregate Globals, `Collections.any/all`, Join Fix**: global `sum` (numeric elements only, empty = 0), polymorphic `min`/`max` (a single sequence yields its extremum, `null` when empty; numeric-variadic calls unchanged), and truthiness `any`/`all` (only `null`/`false` are falsey). `Collections.any/all` add optional-predicate statics, enabling `xs.any(pred)` method syntax. `StringUtils.join` now takes `(separator, list)` so receiver-first `sep.join(xs)` works (previously it silently returned just the separator) and appends via `StringBuilder` in O(n). New `tests/language/test_aggregate_globals.prox` (38 checks).
- **Global `zip`/`enumerate`/`sorted`**: sequence builtins over lists, tensors, and strings (zip truncates to the shorter input; `sorted` returns a new list and never mutates). New `tests/language/test_library_globals.prox` (15 checks).
- **Hash Comments & Shebangs**: `#` starts a line comment in the scanner, so `#!/usr/bin/env prox` scripts run directly when marked executable. New `tests/language/test_shebang.prox`.
- **Collections Method Dispatch**: after `use std.lib.collections;`, list/tensor calls like `xs.sort()`, `xs.map(f)`, `xs.zip(ys)`, `xs.enumerate()` dispatch to `Collections` statics (shared `tryClassMethod` machinery with StringUtils). Dictionaries gain `.get(key, default?)`. New `tests/language/test_collections_methods.prox` (17 checks).
- **Tail Self-Calls**: `return f(args)` inside `f` itself compiles to `OP_TAIL_CALL_SELF`, reusing the frame after closing upvalues — deep accumulator recursion (tested at 200,000 depth) runs in O(1) stack, with defaulted parameters re-evaluated per iteration. Closures capturing parameters keep per-iteration values.
- **StringUtils Method Dispatch**: after `use std.lib.str;`, string methods outside the core set (`split`, `replaceAll`, `reverse`, `contains`, `startsWith`, ...) dispatch to the corresponding `StringUtils` static method. Also fixed: `hadRuntimeError` is now cleared when an exception is caught (stale flag could silently abort a later unrelated method call) and `invoke()` only propagates failures from the native it just attempted.
- **Global `range()` Builtin**: `range(stop)`, `range(start, stop)`, `range(start, stop, step)` available without imports (same engine as `collections.range`).
- **Default Parameters**: trailing `name = expr` parameters on functions, methods, constructors, and lambdas (`ObjFunction.minArity`, `CallFrame.argCount`, new `OP_GET_ARG_COUNT`); defaults evaluate per call only when omitted and may reference earlier parameters; a required parameter after a defaulted one is a parse error; missing arguments are nil-padded at call setup. New `tests/language/test_default_params.prox` (21 checks).
- **`defer` Statement**: `defer expr;` and `defer { stmts }` register cleanup to run LIFO when the enclosing function (or script) frame returns, on every exit path including explicit `return` (whose value is preserved). Deferred bodies evaluate at exit time with by-reference captures, so they observe final variable values. Defers of a frame unwound by an exception are discarded; an error thrown inside a deferred block unwinds to the nearest enclosing handler like a callback error. Top-level `defer` runs at script exit. New `tests/language/test_defer.prox` (11 checks).
- **Spread Operator `...`**: list literals splice lists, tensors (rows for ND), and strings (by character); dictionary literals shallow-merge dictionaries in order (later entries win); calls expand a sequence as arguments (`f(...xs, y)`). All three evaluate operands left-to-right exactly once and desugar to internal natives (`$list_new`/`$list_push`/`$list_extend`, `$dict_new`/`$dict_set1`/`$dict_merge`, `$call_spread`); invalid operands, arity mismatches, and non-callable targets are catchable runtime errors. Plain literals keep tensor/range/comprehension behavior; spread in method calls, `new`, and comprehensions is a parse error. New `tests/language/test_spread.prox` (42 checks).
- **Unary Plus**: `+x` is numeric identity with validation (desugars to `$incdec(x, 0)`): numbers pass through unchanged, non-numbers are catchable runtime errors. New `tests/language/test_unary_plus.prox` (16 checks).
- **List Concatenation**: `[a] + [b]` on two list values builds a new concatenated list (operands unmutated); tensor literals/values keep elementwise arithmetic. Also fixed a latent OP_ADD bug where failed tensor arithmetic (e.g. shape mismatch) fell through to the next opcode with operands still on the stack, surfacing as a bogus "Can only call functions" error — all four arithmetic ops now abort cleanly on uncaught tensor errors. New `tests/language/test_list_concat.prox` (25 checks).
- **Slice Assignment**: `xs[a:b:c] = values` with Python semantics (step-1 splices/resizes, extended slices require exact length; bounds share read-slice normalization). Lists splice; tensors assign fixed-size in place (numeric/row checks, never resize); strings are immutable errors. The parser rewrites the slice-read call shape to `$seq_slice_assign`; compound operators on slices are parse errors. New `tests/language/test_slice_assign.prox` (26 checks).
- **Method & Constructor Spread**: `obj.m(...seq)`, `recv?.m(...seq)`, and `new Cls(...seq)` complete the spread operator. Method spread compiles to new `OP_INVOKE_SPREAD`/`OP_INVOKE_SPREAD_LONG` opcodes (verifier + disassembler support) expanding the argument list at runtime with ordinary invoke dispatch for every receiver kind; `new` spread desugars to `$call_spread` (EXPR_NEW is a plain class call). `$call_spread` now also accepts classes and bound methods. Tensor receivers gained `push`/`pop` method dispatch (the natives already handled tensors). New `tests/language/test_method_spread.prox` (23 checks).
- **Variadic Parameters**: trailing `...name` collects overflow arguments into a fresh list per call, on functions, lambdas, and methods (`ObjFunction.variadicParam` + shared `prepareCallArgs` used by OP_CALL/OP_CALL_SELF/bound-method/call/tail-call paths; the type checker records `isVariadic` signatures and skips the max-arity check). Interoperates with defaulted parameters and spread forwarding (`f(...rest)`); variadic self-tail-calls use ordinary frames. Not-last / defaulted / unnamed variadics are parse errors. New `tests/language/test_variadic.prox` (24 checks).

### Fixed
- **VM Stack Safety**: Recoverable push/pop overflow/underflow errors and bounds-checked peek replace aborts (`tests/vm/vm_stack_test.c`, 14 checks).
- **Module Imports**: `OP_USE` binds only module values (`IS_MODULE` guard); all 16 `std.lib` wrappers now work standalone.
- **String Escapes**: Both the AST parser and the bytecode compiler process `\n`, `\t`, `\"`, `\\` etc.; unknown escapes are preserved verbatim.
- **IR Generator (upstream issue #41)**: Branch/loop bodies save and restore scope; full `for` lowering (`tests/compiler/ir_scope_test.c`, 8 checks).
- **Build**: Parallel-make stamp race, `-std=c99` feature macros, `S_ISDIR()` portability, libffi auto-detection; CMake builds without LLVM by default (`-DPROX_REQUIRE_LLVM=ON` restores the hard requirement), conditional `z`/`tinfo`, `libm` linked on tests, pthread/dl propagated publicly.
- **Parser Robustness**: Fuzz-found crashes on malformed input (`=`, `[` alone) and hangs on `enum""` fixed; `primary()` can no longer return NULL. New `tests/language/test_parser_robustness.prox` locks this in via subprocess fixtures.
- **Optimizer UB**: Folded literals now propagate the `isFloatLiteral` spelling flag (was uninitialized memory read by the type checker under UBSan).
- **Foreign-Handle Finalizers**: `ObjForeign` conflated the callable slot with the destructor slot and forced `finalizer` to NULL, so net socket handles and buffer payloads were never released; the constructor now takes independent function/finalizer parameters (FFI keeps a NULL finalizer).
- **`switch` Parser Hang**: malformed switch bodies (e.g. `switch case=>""`) looped forever; case/default body loops now carry progress guards. Found by fuzzing; regression fixture added.
- **PRM Test Exit Code**: `prox prm test` now exits 1 when any test fails (was always 0).
- **Ragged Nested Literals**: `[[1, 2], [3]]` was promoted to a tensor by shape guessing and rejected as ragged; such literals are now ordinary lists (uniform nested literals remain tensors).
- **Template Literals**: a template made of one interpolation (`${1 + 2}`) returned the raw value instead of a string, and interpolating a tensor took the tensor-arithmetic path; parts are now stringified via `to_string` and the result is always a string.
- **Typed Actor Handlers**: `receive(msg: string)` was unreachable because typed dispatch skipped string payloads as tags; string-typed handlers now fire when no named handler matches (named handlers still win). New `tests/concurrency_test.prox` covers actor/channel pipelines end to end.

### Changed
- Project version bumped to `1.7.0` ("Verified Core") across `include/prox/version.h`, `include/common.h`, `setup.iss`, `extension/`, `extension/server/`, and `src/cli/`. CMake derives its project version from `version.h`.
- Test totals: script suite 97 passed / 0 failed / 1 skipped (98 total); CTest 105/105 green, including the verifier, type-checker, VM-stack, IR-scope, GC-instance, comprehension, range, for-in, method-syntax, string-method, collections-method, library-globals, aggregate-globals, dictionary-methods, native-collections-callbacks, string-builtin-dispatch, collection-accessors, sort-extended, resilient, exception-unwind, random-family, indexing-slice, math-extras, operators, formatter, shebang, tail-call, membership/repetition, default-parameter, safe-navigation, template-string, collections-helper, print-value, and REPL transcript tests. ASan/UBSan sweep clean (zero sanitizer diagnostics over all script tests); fuzz passes over the new syntax clean. Benchmarks re-measured in `BENCHMARKS.md` (fib(28) 37 ms; 400k method calls 33 ms via `OP_INVOKE`; 2M-deep tail recursion 86 ms).

## [1.6.5] - 2026-12-11
### Added
- **Unified Runtime Version Reporting**: Wired `PROXPL_VERSION_STRING` (`include/prox/version.h`) directly into the `proxpl` REPL banner, `prm --version` / `prm help`, `tools/prm_main.c`, standard library `version()`, and WebAssembly glue/HTML output.
- **Release Documentation**: Added [docs/releases/v1.6.5.md](docs/releases/v1.6.5.md) and refreshed root, compiler, runtime, stdlib, contributing, and guide documentation.

### Fixed
- **Compiler & Frontend**: Resolved bounds, lifetime, error recovery, and codegen bugs across the scanner, parser, AST, type checker, IR generator/optimizer, bytecode generator, LLVM backend, formatter, and Wasm target.
- **VM, GC & Runtime**: Fixed stack/frame safety, opcode dispatch edge cases, GC marking/sweeping, object/table lifecycle, FFI marshalling, and ASR exception handling issues.
- **Standard Library & PRM**: Fixed buffer safety, path/process edge cases, math/string/collection/JSON/crypto/network/time/UI module bugs, and PRM command/manifest validation.
- **Test Suite & Build**: Fixed CMake/CTest test execution across Windows and Unix, bringing all **54/54 CTest tests** to pass cleanly.

### Changed
- Project version bumped to `1.6.5` ("Hardened Core") across `include/prox/version.h`, `include/common.h`, `CMakeLists.txt`, `setup.iss`, `extension/`, `extension/server/`, and `src/cli/`.

## [1.6.4] - 2027-07-20
### Added
- **Channels & Structured Concurrency**: First-class asynchronous communication channels with `task.group`, `task.spawn`, and cooperative cancellation.
- **Actor Model**: Lightweight message-passing actor concurrency model with `actor`, `receive`, `!`, and `?` operators.
- **Database Connectivity (`std.db`)**: Universal database driver interface with connection pooling and support for SQLite, PostgreSQL, MySQL, and Redis.
- **Serialization (`std.encoding`)**: Standardized serialization modules for JSON, TOML, CSV, and Base64.
- **LSP v2**: Semantic highlighting, find references, rename symbol, inlay hints, and code actions in the Language Server.
- **Compile-Time Evaluation (`comptime`)**: Compile-time constant expressions and compile-time function execution.

### Changed
- Project version bumped to 1.6.4 ("Concurrency Core") across all build configurations and manifests.
- Keywords `actor`, `receive`, and `comptime` are now reserved.

## [1.6.3] - 2027-04-15
### Added
- **WebAssembly Target**: Full WebAssembly (.wasm) compiler backend with JS glue code generation and `prm serve --wasm`.
- **Standard Web Libraries**: Added `std.web.dom`, `std.web.event`, `std.web.http`, and `std.web.canvas`.
- **String Templates**: Backtick-delimited template literals (`` `Hello, ${name}!` ``) with expression interpolation, multiline templates, and `\${` escaping.
- **Operator Overloading**: Support for `+ - * / % @ == != < > <= >= [] []= () - !` methods in user classes with inheritance.
- **Closures v2 & Escape Analysis**: Detection of non-escaping closures for zero-heap stack execution, upvalue deduplication, and loop variable capture safety.
- **Code Formatter (`prox fmt`)**: Official syntax-aware code formatter supporting `.proxfmt.pxcf` configurations and `--check` mode.
- **Enhanced Diagnostics**: Structured error codes (`E0412`, `E0308`), caret pointers, snippets, and Levenshtein typo suggestions (`Did you mean 'name'?`).

### Changed
- Backtick (`` ` ``) is now reserved for string template literals.
- `operator` is now a reserved keyword.
- Project version bumped to 1.6.3 ("Wasm World") across all build configurations and manifests.

## [1.6.2] - 2026-08-13
### Changed
- IR optimization and backend improvements to remove unnecessary object generation.
- Reduced language binary size.


## [1.6.0] - 2026-08-08
### Added
- **Intent-Oriented Programming**: Full bytecode generation and VM opcode dispatch for `intent` and `resolver` paradigms.
- **Context-Aware Polymorphism**: Static type validation and dynamic VM scoping for `context`, `layer`, and `activate` mechanisms.
- **Autonomic Self-Healing (ASR)**: Operational `resilient` exception handling mapped natively onto the VM's `setjmp`/`longjmp` infrastructure.
- Added extensive performance benchmarks for intents, context switches, and ASR recovery.
- Added comprehensive testing scripts for validation of these core pillars.

### Changed
- `activate` statement now requires a scoped block.
- `intent` declarations now require a trailing semicolon.
- Project version bumped to 1.6.0 across all relevant compiler configurations.
## [1.5.0] - 2026-07-31
### Added
- Added parsing for generic parameters and trait constraints in functions and classes.
- Implemented trait resolution in the Type Checker.
- The Type Checker now enforces that classes implement all required methods for the traits they adopt.
- The compiler now verifies that generic trait bounds reference valid, known traits.

## [1.4.0] - 2026-07-30
### Added
- Integration of `mimalloc` memory allocator for optimized runtime performance.
- SwissTable dictionary optimizations using `ctrl` bytes for linear probing.
- Zero-cost stack unwinding for Autonomous Self-Healing (ASR) resilient blocks using `ExceptionHandlerTable`.
- LLVM PassManager configured for O3 (Vectorization and Inlining) and Tail-Call Optimization (TCO).

### Changed
- Project versions bumped to 1.4.0 across CLI, extensions, CMake, and installers.

For older releases, see the `releases/` directory.
