# ADR-0001: C++23 Frontend with LLVM Backend

## Status
Accepted

## Context

Orison is intended to ship as a serious native toolchain with a compiler driver, formatter,
and language server built from shared internal libraries. The implementation needs predictable
native performance, direct control over memory and data layout, and practical integration with
existing backend and object-generation infrastructure.

## Decision

The Orison implementation stack will use:

- `C++23` for the compiler, shared libraries, and supporting tools
- `LLVM` as the core backend and code generation stack

The repository scaffold should reflect a modular internal architecture so the compiler driver,
formatter, and language server can share source management, diagnostics, syntax, semantic
analysis, and lowering components.

## Consequences

- Explicit `return unit` in `Unit` functions lowers through the same cleanup and `ret void` path as a bare return.
  Guard-failure blocks use the same rule. Other return expressions remain invalid for `Unit` functions.
- A terminal explicit `unit` expression emits no value instruction. The enclosing `Unit` block performs its normal
  cleanup and emits `ret void`, matching implicit Unit fallthrough without adding a distinct runtime representation.
- Ordinary non-tail self-recursion lowers to ordinary LLVM calls and consumes native stack frames. Factorial IR and
  compile-link-run coverage pin the recursive call, base case, recursive case, and merged result. The explicit `recur`
  form remains the stack-safe self-tail path.
- Compound indexed assignment preserves inferred call-result access. Mutable fixed-array results and
  `exclusive.View<T>` results emit checked load/compute/store sequences, while inferred `shared.View<T>` results
  retain read-only access and fail semantic validation before lowering.
- Module-wide function discovery supports mutual recursion, including a call to a later source declaration. Linked
  parity coverage executes both outcomes, and function-scoped IR checks pin both cross-function recursive calls.

- The build system should standardize on a `CMake`-based native workflow.
- Repository layout should separate reusable compiler libraries from tool entry points and tests.
- The lowering library links LLVM's core, assembly parser, and support components so emitted textual IR is parsed
  and verified in-process before it is exposed to callers.
- Host object emission uses LLVM target discovery, a host `TargetMachine`, and the target's object-file pass pipeline.
- Initial executable linking delegates to a CMake-discovered host Clang/C driver through an argument-vector process
  launch; no shell command construction is used.
- Host linking accepts one or more in-memory object images, writes each to a uniquely named temporary object, passes
  every object to one host-driver invocation, and removes all temporary objects when linking completes.
- `orisonc run <file>` uses the same host object and link path, executes a uniquely named temporary executable with
  inherited standard streams, propagates its exit status, and removes the temporary artifact.
- Shared frontend, LLVM IR, and object compilation stages live behind `orison_pipeline`; CLI modes select an
  artifact or continue into linking without duplicating stage orchestration.
- Per-function LLVM signature, SSA expression, control-flow, and return emission live behind a dedicated lowering
  component; module emission owns only module assembly, shared context construction, and final LLVM verification.
- A dedicated neutral function-lowering state model owns lowered bindings, deterministic SSA names, block identities,
  and current-block tracking so expression and statement CFG lowering share mutable emission state without either
  emitter owning the model.
- Recursive expression lowering and scalar expression-type/literal utilities compile in their own translation unit;
  function statement/control-flow emission consumes that API instead of owning expression implementation details.
- Value-bearing statement extraction and immutable `let` emission compile in a dedicated statement component;
  function and control-flow emission share it without assigning ordinary statement policy to CFG lowering.
- Straight-line scalar mutable locals use explicit LLVM stack storage; statement lowering owns `var` allocation,
  initialization, and name-target assignment, while expression lowering emits visible loads from typed mutable bindings.
  Tag-only `Maybe<Unit>` uses the same `i1` storage operations while mutable-binding source metadata keeps it distinct
  from `Bool` for initialization, assignment, calls, and switches.
- Initial `while` lowering owns deterministic condition/body/exit CFG emission in a dedicated loop component and
  supports scoped loop-local `let`/`var` declarations, mutable-local assignments, and discarded scalar-result call
  statements plus direct `Unit` call statements; member calls remain explicit follow-up work. Direct and conditionally
  nested `break`/`continue` resolve through a function-local nearest-loop target stack, and statement-level `if` emits
  merges only for live branches.
- Shared LLVM call argument lowering and call-instruction formatting live in a dedicated call emitter; value-producing
  expression calls, direct `Unit` statement calls, and direct scalar member-call statements consume the same
  signature, operand, and C ABI adapter policy. Statement-side `Unit` and member-call calls still own call-statement
  diagnostics for unsupported shapes and translate arity/argument failures into the same structured lowering failure
  categories used by expression calls. Null-safe member-call lowering remains explicit follow-up work.
- Ordinary function-body lowering now dispatches non-terminal call statements through the same call-statement helper as
  while bodies, so direct and scalar member call statements can appear before the final return expression.
- Ordinary non-`Unit` function-body lowering now also dispatches leading `repeat`, `for`, and `unsafe` statements
  through the same recursive unit path before the final return expression, while still rejecting statements that
  follow a terminating non-`Unit` statement.
- `unsafe function` declarations now lower identically to ordinary functions; the unsafe marker remains a semantic
  boundary and does not affect emitted LLVM signatures.
- `Unit`-returning function bodies now lower supported leading statements and explicit naked returns through a
  dedicated void path that emits `ret void` instead of short-circuiting the whole body; binding statements in that
  path infer their own local types from annotations or initializers, while final value-producing control flow remains
  on the non-void path.
- `defer` statements now lower as scoped cleanup records that replay on lexical scope exit, explicit `return`
  statements, and loop-control exits through the existing function-body and loop-body emission paths; cleanup blocks
  may schedule additional defers that are replayed recursively in LIFO order before scope exit, while cleanup blocks
  themselves must still fall through, and order-sensitive regressions now pin multiple nested defers within the same
  cleanup block.
- order-sensitive regressions now also pin recursive defer replay on loop-control exits.
- order-sensitive regressions now also pin recursive defer replay on `for` continue exits and `repeat` break exits.
- order-sensitive regressions now also pin recursive defer replay through nested `unsafe` blocks that contain loop-control exits.
- LLVM `while`, `repeat`, and `for` bodies now also accept nested `unsafe` blocks, reusing the existing cleanup
  replay path so `defer` blocks inside `unsafe` continue to run before `break` and `continue`; `while` bodies also
  dispatch nested `while` loops through the shared while lowering path and nested `repeat` loops through the same
  while-body statement dispatcher. Nested `for` loops in while bodies support the same array-literal and fixed-size
  array iterable subset as top-level Unit `for` lowering.
- Loop statement-flow classification and loop-target stack scoping now live in shared lowering support, so function
  body and while-body emitters no longer carry duplicate loop-control infrastructure.
- Current `for` lowering now lives behind shared loop lowering support with caller-provided type inference and body
  emission, reducing duplication between Unit function-body and while-body array-literal and fixed-size array iterable
  loop paths.
- `repeat` lowering now follows the same shared-helper direction: common block construction, loop target scoping,
  condition lowering, and diagnostics live in one helper while callers supply the body-lowering callback.
- `while` lowering now follows the same helper split: common block construction, condition lowering, loop target
  scoping, and branch emission are centralized while the existing while-body dispatcher remains caller-provided.
- Unsafe block lowering now has a shared binding-scope helper used by Unit function bodies and while bodies while
  each caller still supplies its own nested statement lowering callback.
- Non-value statement-block traversal is shared for Unit function bodies and while bodies: the common helper owns
  defer-scope replay and post-termination checks while callers retain statement-kind dispatch policy.
- Common non-value statement handlers for local bindings, assignment, calls, defers, loop control, and nested `while`
  now share one helper with caller-provided binding type inference and diagnostics.
- Nested `repeat`, `for`, and `unsafe` dispatch in non-value statement bodies now flows through the same common
  helper using caller-provided callbacks, leaving Unit-only return/guard/switch/if behavior local.
- The shared non-value statement-body helpers are header-templated to avoid `std::function` type erasure and the
  extra out-of-line lowering component on this hot dispatch path.
- Unsafe block lowering now uses the same header-templated callback style, removing its `std::function` body wrapper
  and dedicated lowering source file while keeping the binding-scope behavior unchanged.
- Repeat loop lowering now also uses a header-templated body callback, removing its `std::function` wrapper and
  dedicated lowering source while preserving existing repeat block, condition, and loop-target emission.
- While loop lowering now uses a header-templated body callback as well, removing its `std::function` wrapper and
  dedicated lowering source while preserving condition, branch, and loop-target emission.
- `guard ... else` now lowers as an explicit early-exit branch in both void and non-void function bodies; failure
  blocks can emit direct `return` statements, and non-void statement-level `if` bodies can now lower early-return
  branches before a later final expression or final control-flow statement.
- non-final `switch` statements in non-`Unit` function bodies now lower through the same early-exit path as `guard`
  and `if`, so individual cases can return early while other cases fall through to later statements after the switch.
- Value-producing statement-block traversal also lives in the statement component and normalizes contiguous syntax
  statements plus pointer-owned switch-case statements through one policy; CFG recursion is supplied as a callback.
- Branch-local immutable and mutable binding visibility is isolated by a dedicated RAII scope that snapshots both maps,
  resets them between sibling paths, and restores them on every exit while storage effects and SSA/CFG counters remain global.
- Final value-producing `if`/`switch` CFG emission, nested value blocks, and branch-local immutable bindings compile
  in a dedicated control-flow component; function emission owns signatures, parameters, and final return assembly.
- LLVM local-value, temporary, and indexed block naming policy lives in a shared stateless utility; emitters retain
  explicit counters/maps and request deterministic names without duplicating formatting or increment behavior.
- LLVM CFG text formatting for labels, branches, switches, unreachable blocks, and phi nodes lives in a shared
  stateless utility; expression and statement CFG emitters retain semantic decisions and predecessor/state tracking.
- Ternary and final `if` block naming lives in a neutral conditional planner; expression and control-flow emitters
  allocate the shared block index and provide caller-specific arm lowering.
- Ternary and final `if` conditional CFG execution lives in a shared emitter over non-owning callbacks; it owns branch
  labels, predecessor tracking, merge planning, phi emission, and current-block transitions while callers retain arm
  lowering, binding-scope policy, and diagnostic translation.
  Expected source types remain attached to each arm, so tag-only `Maybe<Unit>` merges emit `phi i1` without accepting
  `Bool` arms that happen to share the same LLVM representation.
- Final scalar switch case/default validation, pattern lowering, and deterministic block planning live in a dedicated
  component that returns a non-owning plan.
- Final switch planning retains source type identity when multiple source types share an LLVM representation.
  Tag-only `Maybe<Unit>` uses `i1` while remaining distinct from `Bool`: `Some(payload)` and `Empty` lower to `true`
  and `false`, and the `Unit` payload binding occupies no LLVM storage. Switch planning resolves source aliases before
  identifying `Maybe<T>` patterns and payload types, so local and imported aliases retain the same behavior.
- Record and fixed-array aggregate paths retain source type identity independently from LLVM field and element types.
  `Maybe<Unit>` fields and elements therefore use `i1` storage while construction, projection, assignment, indexing,
  and switch consumption continue to use `Maybe<Unit>` semantics rather than `Bool` semantics.
- Final switch CFG execution lives in a shared emitter over non-owning callbacks; it owns dispatch-table emission,
  case labels, predecessor tracking, fallback blocks, merge planning, phi emission, and current-block transitions while
  control-flow lowering retains subject validation, case-body lowering, binding-scope policy, and diagnostics.
- Ternary, final `if`, and final `switch` result compatibility plus phi-input assembly live in a neutral merge planner;
  control-flow executors retain caller-specific failure categories. Statement-level `if` and `switch` assignment paths
  preserve the same `Maybe<Unit>` source identity through mutable `i1` storage.
- Successful branch merge finalization lives in a shared merge emitter; it owns merge labels, current-block transitions,
  temporary naming, phi emission, and construction of the resulting lowered value.
- Ordinary function definitions retain their shared lowered signatures in the module context even when a type is
  unsupported; function emission consumes that model directly for declarations, bindings, signedness, and diagnostics.
- Expression lowering records a structured first failure reason and detail in an explicit failure model; callers retain
  optional value flow while producing targeted diagnostics for names, types, operators, calls, casts, and branches.
- Final control-flow lowering records a separate structured first failure in the same explicit failure model; `if` and `switch`
  diagnostics identify shape, condition/subject, arm/case, pattern, and merge failures while retaining nested expression
  failure details.
- Final `unsafe` value lowering composes mixed explicit-return and implicit-value `if`/`switch` arms through the existing
  value merge path. Branch-local deferred cleanup runs before the merge, and returned DynamicArray ownership transfers
  through aggregate PHIs to caller-side automatic cleanup. Nested mixed joins retain that policy at each level while
  cleaning branch-local owned scratch values before their merge. Choice values carrying DynamicArray payloads transfer
  as whole tagged aggregates; payload cleanup remains selected by the active tag after the caller consumes the result.
  Records carrying DynamicArray fields likewise transfer as whole aggregates while branch-local scratch fields clean
  before the merge and returned fields remain owned by caller-side generated record cleanup. Fixed arrays of those
  records transfer through whole-array PHIs while recursive cleanup visits each nested descriptor at its owning scope.
  Return-aware statement traversal also preserves scalar returns from nested unsafe blocks in loop bodies and guard
  failure paths without introducing a separate unsafe control-flow implementation.
- Lowering failure rendering lives in a dedicated diagnostics component over the neutral failure records; expression,
  control-flow, and function emitters consume one stable text policy without owning diagnostic wording.
  Prefix/detail diagnostic composition now also lives in that diagnostics component so emitters do not duplicate
  conditional `": detail"` formatting.
- First-failure recording for expression/control-flow lowering lives in the neutral failure model, so emitters share
  the same "record only first failure" policy.
- Failure reset lifecycle helpers also live in the neutral failure model, keeping emitter entry points explicit about
  when a fresh expression or final-control-flow lowering attempt starts.
- Control-flow failure rendering also accepts a bare reason/detail pair for planning failures that have not been
  recorded into a session failure slot, avoiding ad hoc temporary failure objects in emitters.
- Expression failure rendering exposes the same bare reason/detail API for consistency with control-flow diagnostics;
  emitters still prefer rendering recorded session failures when a lowering attempt has populated one.
- Lowering diagnostics also expose prefix-plus-failure composition helpers, so emitters can keep the local diagnostic
  message while delegating failure rendering and empty-detail handling to the diagnostics component.
  Function and statement emission use those helpers for recorded expression/control-flow failures rather than
  carrying local render-then-append boilerplate.
  Loop and concurrency emission follow the same policy for expression-failure diagnostics.
- Control-flow lowering asks the diagnostics component for nested expression-failure detail text instead of calling
  expression failure renderers directly, keeping renderer use inside diagnostics and tests.
- Exact failure renderer declarations live in a separate low-level rendering header; the primary diagnostics header
  exposes the emitter-facing composition/detail API.
- Failure record/reset lifecycle helpers live in a separate lifecycle header, leaving the failure model header as
  data-only for code that only needs the structured failure records.
- Mutable function emission state and lowering failures are passed as separate objects; `FunctionLoweringState` cannot
  accumulate diagnostic policy or failure lifecycle concerns as new statement and backend lowering is added.
- Expression and control-flow emitters receive a non-owning `FunctionLoweringSession` that references the separately
  owned state and failure objects, reducing recursive parameter lists without recombining their responsibilities.
- Immutable module lowering data and string constants are exposed through a neutral `LoweringEmissionContext`;
  expression, control-flow, and function emission share it without assigning context ownership to an emitter.
- Lowering context retains receiver-qualified method signatures from `implements` and `extend` blocks in a separate
  method model; method lookup reports `found`, `not_found`, or `ambiguous` rather than silently selecting among
  duplicate receiver/name matches.
- Source-type recovery for lowering now lives in a shared query component covering generic argument splitting, fixed
  LLVM array parsing, record field lookup, lowered source-type mapping, pointer pointee extraction, expression source
  recovery, and function/method return recovery; member-call receiver inference and aggregate/array emission consume
  the same model instead of carrying parallel copies.
- Module emission now validates emitted record LLVM type identifiers such as `%record.Payload` through the shared
  lowering module symbol registry's type-symbol namespace before generated LLVM IR is accepted.
- Aggregate path collection and LLVM `getelementptr` cursor advancement now live in a shared lowering helper for
  member/index chains over records and fixed arrays; `address_of(...)` and aggregate assignment keep their own
  diagnostics and index-expression lowering, but no longer duplicate traversal state.
- Function lowering state keeps source-level type names in a side map for parameters and annotated locals; receiver
  inference for member-call expressions consumes that map plus lowering-context record/signature metadata, recovering
  receiver source types from direct names, record member access, fixed-array index access, and supported function or
  method call returns. Direct member-call expressions now lower through explicit receiver arguments for scalar and
  supported record receiver methods, and direct member-call statements now lower through the same receiver-aware path
  while null-safe member-call expressions remain future work.
  Member-call statement diagnostics compose receiver inference with lowered method lookup so unsupported receiver
  shapes, unknown receiver types, unknown methods, ambiguous methods, and non-lowerable targets are diagnosed
  explicitly.
  Lowered methods receive deterministic internal symbols of the form `method.<receiver>.<method>`, with non-identifier
  receiver characters sanitized to `_`.
- Method definitions that fit the existing scalar function subset are emitted after top-level functions using those
  stable symbols; direct member-call expressions and statements on scalar receivers now lower through the shared call
  emitter, while null-safe member calls remain future work.
- Direct scalar member-call statements now lower through explicit receiver arguments and the shared call emitter for
  supported scalar receivers; null-safe member-call statements remain future work.
- Current null-safe member-call lowering supersedes the earlier future-work notes: value-returning calls produce
  `Maybe<T>` through receiver-tag control flow, `Unit` calls support both expression and statement positions, and
  checked-in compile-link-run coverage executes scalar present and empty receiver paths.
- Receiver-self method parameters (`this: This`, `shared.This`, `exclusive.This`) use the concrete receiver ABI when
  that receiver has a supported LLVM representation. Shared and exclusive record receivers use pointers to addressable
  storage; semantic access controls keep shared receivers read-only while exclusive field assignment mutates caller
  storage. Lowered method signatures retain `shared` or `exclusive` receiver access independently from their LLVM
  parameter type. Shared and exclusive DynamicArray receivers use the same pointer-backed policy for descriptor
  storage; ordinary DynamicArray parameters remain descriptor values. Scalar receivers retain their existing ABI.
  Named record receivers and record receivers reached through addressable member or fixed-array index projections pass
  their existing storage address. Addressable DynamicArray receivers reached through record fields and fixed-array
  index projections likewise pass the existing descriptor field address without copying descriptor ownership.
  Temporary shared record receivers are spilled for the call duration. Computed fixed-array indices retain the
  standard bounds-failure control flow.
  DynamicArray element receivers load the descriptor, check the index, and pass the computed element address. Shared
  DynamicArray fields reached through those elements borrow the field address without transferring descriptor
  ownership; consumed fields still fail use-after-move validation. Nested DynamicArray element projections repeat the
  same checked cursor advancement for each descriptor before passing the final field address. Choice payload bindings
  provide addressable storage for the same shared borrow path after payload ownership transfers into the matched arm,
  including direct payload descriptor receivers, variants with sibling scalar payloads, and alternate payload field
  order. Direct payload borrowing remains independent from recursive record and tag-sensitive choice-element cleanup.
  Record receiver methods can return fixed-size arrays that participate in `for` iterable recovery.
- Raw/MMIO intrinsics now have an initial LLVM backend path for the pointer-proven subset: `raw_read` and
  `volatile_read` emit loads, `raw_write` and `volatile_write` emit stores, `volatile_*` marks the access volatile,
  and `raw_offset` emits `getelementptr` when the source is a known `Pointer<T>`. `Address` operands are converted to
  `ptr` at the use site with `inttoptr`.
- Foreign export parsing consumes the documented `unsafe` function modifier and preserves it on the exported function
  AST. This allows exported raw-memory functions to pass through ordinary unsafe validation and lowering.
- Lowering context now collects record field layout metadata from parsed records, preserving field order, source type
  names, supported LLVM field types, and canonical named LLVM struct type names. Non-generic records whose fields all
  have supported LLVM types are emitted as named LLVM structs, and `address_of(pointer.field)` plus chained record-field
  forms like `address_of(pointer.inner.field)` lower through struct `getelementptr` steps when the source is a known
  `Pointer<Record>`. Fixed `Array<T, N>` fields lower to LLVM array fields when `T` is supported, and terminal indexed
  forms like `address_of(pointer.array[index])` and `address_of(pointer.inner.array[index])` lower through an array
  element `getelementptr`; array-of-record element field paths like `address_of(pointer.items[index].field)` also lower
  through the same mixed member/index walker, which now also supports nested-array shapes like
  `address_of(pointer.rows[index][inner])`. Lowerable non-generic record constructor calls now materialize as LLVM
  aggregate values through `insertvalue`, mutable local `var` storage accepts those aggregate values, and
  `address_of(local.field)` lowers through the same record-layout metadata from mutable local record storage. Expected
  fixed-array literals now materialize through recursive `insertvalue` as well, extending mutable local aggregate
  coverage to array-backed local record fields, local array-of-record fields, nested local arrays, and direct annotated
  mutable local arrays. Immutable aggregate `let` lowering now uses annotated or inferred initializer types before
  falling back to the enclosing return type, so unannotated record-constructor and fixed-array literal bindings can
  materialize as SSA aggregate values and retain source-type metadata for later field or indexed use, including nested
  record field chains, record array-field element extraction, inferred arrays of records, and fixed-array literals
  whose leaf elements carry explicit types. Checked-in backend coverage now also pins nested inferred mixed extraction
  through record-field-to-array-index-to-record-field immutable metadata composition plus branch-local inferred
  aggregate bindings inside final `if` arms, with CLI coverage for LLVM branch/extraction shape, object emission, direct
  `run`, and retained `--build` execution. Whole-value reassignment for those same mutable local aggregate subsets now
  reuses direct typed aggregate stores, including inferred mutable aggregate bindings whose source-type metadata remains
  available for later nested field/index access and branch-local or switch-local whole-value stores that are read after
  the control-flow join, and supported mutable-local plus pointer-backed aggregate
  field/index assignment now lowers through direct field/element addresses plus typed stores for record fields and
  fixed-array elements, including nested mixed paths like `pointer.items[index].field = value`,
  `pointer.rows[index][inner] = value`, branch-local or switch-local nested field stores read after the control-flow
  join, and branch-local or switch-local nested fixed-array element stores read after the control-flow join. CLI smoke
  coverage pins user-facing LLVM extraction shapes for helper-returned, scalar-method-returned, record-method-returned,
  member/index-receiver method-returned, and function/method parameter record and fixed-array aggregates plus mixed
  inferred immutable aggregate paths in record-field-to-array-index, array-index-to-record-field, and nested
  record-field-to-array-index-to-record-field directions, and now covers LLVM emission, host object emission, direct
  `run`, and retained `--build` execution for all three mixed demos. Aggregate member/index expression inference now
  recovers lowered scalar types from source-type metadata, and record-field extraction preserves field signedness so
  binary lowering can combine aggregate-derived scalar values with ordinary receiver fields. Checked-in coverage now
  also pins aggregate-derived scalar arithmetic through final `if`/`switch` expression merges, `while`/`for`
  loop-body accumulation, guard early-return paths, deferred cleanup replay before early/final returns, plain/member
  call arguments, fixed source-level FFI adapter arguments, returned record/fixed-array containers, returned nested
  record-with-array and fixed-array containers, branch-local returned containers, dynamic-index `while`-built
  returned containers, `for`-built returned containers, address-backed reads from mutable aggregate storage,
  address-backed reads from aggregate parameter storage, temporary address-backed reads from helper/method-returned
  aggregate values, read-only storage-backed reads from immutable aggregate `let` bindings, and pointer-backed
  aggregate reads inside `unsafe` blocks. Aggregate `for` iteration values now become read-only addressable bindings
  when their element type is a lowered record or fixed array, so field/index reads inside loop bodies reuse the same
  address-backed path. Broader
  aggregate construction/assignment remains future work.
- Lowering context now also synthesizes monomorphized record layout entries for concrete generic record types
  discovered from source annotations and signatures. These layouts are keyed by rendered source type names such as
  `Box<UInt32>`, use sanitized LLVM struct names such as `%record.Box_UInt32_`, and are emitted deterministically
  after ordinary source record layouts. This enables the first concrete and nested generic record constructor lowering
  paths, immutable and mutable fixed arrays of concrete generic records, field reads from annotated immutable
  aggregate locals, plain function parameters and returns including final `if`/`switch` return merges, loop-built
  return paths, guard/defer early-return paths, nested concrete generic aggregate parameters/returns, and nested
  concrete generic aggregate final-control including final `switch`, early-return, and loop-built paths, concrete generic receiver methods, method
  parameters, and method returns, pointer-backed unsafe field/index reads and writes including nested concrete generic
  aggregate paths, plus mutable-local field assignment through the existing aggregate assignment path including nested
  concrete generic aggregate locals, and concrete generic fixed-array `for` item field reads including nested concrete
  generic aggregate loop items while broader generic aggregate interactions remain follow-up work. Bare inline generic-record constructor array
  literals in `for` iterables can now
  synthesize concrete generic record layouts when constructor arguments prove every generic parameter, including nested
  concrete generic constructor-array item shapes, while underconstrained nested generic constructor-array items retain
  generic inference diagnostics; uninstantiated
  generic record templates are not exposed as lowerable record layouts, so underconstrained constructors must fail
  instead of falling back to a template-shaped `%record.Name` layout. Lowering context retains generic record parameter
  names only as template metadata for diagnostics and source-type recovery, not as lowerable layout entries; direct
  generic record constructor lowering failures use that metadata before the ordinary function-call fallback, and
  inferred binding diagnostics preserve the same detail. Function-call argument lowering also uses declared parameter
  source types as expected constructor context, so `Tag(...)` can lower safely when passed to a `Tag<UInt32>` parameter
  for both direct calls and receiver method calls, including nested concrete generic aggregate method parameters.
  Receiver method return lowering carries declared generic record return context through final `if`/`switch` arms,
  guard failure returns, deferred-cleanup returns, and loop-built returns, including fixed arrays of concrete generic
  records across control-flow, early-return, loop-built, and nested aggregate return paths.
  Concrete generic choice constructor lowering forwards each substituted payload source type into nested expression
  lowering. Source-sensitive payloads such as `Maybe<Unit>` therefore retain `Empty`/`Some(unit)` semantics when their
  shared LLVM representation alone would otherwise appear to be `Bool`.
- Lowered scalar expression and inferred-type metadata live in a neutral `lowered_value.hpp`; function state and
  emitter APIs share these records without assigning representation ownership to state or expression emission.
  Read-only aggregate addressable binding setup is shared through a lowering helper so parameters, immutable aggregate
  `let` bindings, and aggregate `for` items use the same storage/allocation convention.
  Temporary aggregate path reads and runtime-index fixed-array value reads use the same helper module for their
  alloca/store spill shape without registering source-visible bindings.
  Named aggregate path reads resolve mutable storage and read-only addressable storage through the same helper module,
  keeping binding-map precedence outside expression emission.
  The same resolver now carries optional source-type metadata for named aggregate bases so expression emission can
  distinguish non-addressable paths from addressable paths that lack source metadata.
  Aggregate path collection now exposes named-base and temporary-base classifiers so expression emission does not
  duplicate path-shape checks before choosing storage-backed or temporary-spill lowering.
  Final aggregate cursor load emission is shared by the aggregate path helper while expression emission still owns
  expected-type validation, index-expression lowering, and diagnostic policy.
  Member-step temporary naming and cursor advancement are also shared by the aggregate path helper. Index-step temporary
  naming and cursor advancement are shared too, while index operand lowering remains in expression emission as it
  requires recursive expression lowering.
  Aggregate assignment target lowering also uses the shared member/index cursor-advancement helpers while retaining its
  assignment-specific diagnostics.
  Pointer/address conversion emission is centralized inside expression lowering so `address_of`, generic address
  operands, and `Pointer(...)` construction share the same `ptrtoint`/`inttoptr` instruction shape.
  For loop lowering now uses header-templated body and element-type callbacks while preserving array-literal and
  fixed-array iterable lowering for Unit and nested while bodies.
  The templated `for` lowering paths now share one local block-plan helper for exit and iteration block naming,
  keeping array-literal and fixed-array iterable CFG setup consistent.
  Non-callback-specific `for` block planning compiles out of line so the header keeps only the callable-dependent loop
  orchestration.
  Repeat loop block planning and loop-target construction also compile out of line while repeat body orchestration
  remains templated.
  While loop block planning and loop-target construction follow the same split while condition/body orchestration
  remains templated.
  Common non-value statement dispatch now keeps concrete built-in statement lowering out of line while preserving
  templated caller-provided binding inference and nested repeat/for/unsafe callbacks.
  Deferred cleanup scope and replay declarations now live behind a narrow cleanup header so shared statement-body
  traversal no longer depends on the full statement-emitter API.
  Deferred cleanup scope RAII and replay iteration also live behind that cleanup boundary; function emission keeps only
  the Unit block-lowering adapter for cleanup replay.
  Value statement-block lowering now requires callers to pass an explicit cleanup block lowerer instead of relying on
  compatibility overloads that selected the Unit cleanup adapter implicitly.
  Final value-producing control-flow lowering now passes the Unit cleanup block adapter explicitly when lowering
  nested value blocks.
  Value statement-block cleanup replay now routes directly through the caller-provided cleanup callback.
  Statement emitter smoke coverage now exercises the explicit value-block cleanup callback overload for no-cleanup
  value blocks.
  Non-value statement-block traversal, common built-in statement dispatch, and loop-control lowering now thread the
  cleanup block lowerer explicitly while preserving the existing Unit cleanup adapter behavior at current call sites.
  Deferred cleanup replay no longer exposes the compatibility wrapper that implicitly selected the Unit cleanup
  adapter; all current cleanup replay call sites now choose the cleanup-block lowerer explicitly.
  The explicit cleanup replay API now uses the canonical `emit_deferred_cleanup_to_depth` name with a required cleanup
  block lowerer parameter.
  The Unit cleanup-block adapter is declared from a narrow cleanup-specific header so while/control-flow lowering and
  statement smoke tests no longer include the full function-emitter API only to replay deferred cleanup.
  Abandoned concurrency-handle cleanup is now emitted from a dedicated lowering component instead of a function-emitter
  local helper.
  Join/await handle destruction and abandoned handle destruction now share the same concurrency cleanup emitter helper.
  Join/await result loading now shares the same helper that destroys the completed concurrency handle.
  Join/await runtime-call emission now lives with concurrency result completion helpers instead of inline expression
  lowering.
  Spawn-failure runtime-call emission now also lives behind the concurrency cleanup helper boundary.
  Spawn runtime-call emission now lives with the other concurrency operation emitters; statement lowering still owns
  capture storage, result storage, failure CFG labels, and binding registration.
  The broadened concurrency operation emission boundary is named `concurrency_emitter` instead of
  `concurrency_cleanup`.
  Concurrency cleanup thunk emission now lives under `concurrency_emitter` instead of the general statement-emitter
  API.
  Concurrency entry thunk emission now also lives under `concurrency_emitter`; statement lowering keeps capture
  storage, result storage, spawn failure CFG, and binding registration.
  Join/await result-type compatibility and mismatch failure recording now live with the concurrency completion
  emitters, while expression lowering still owns join/await syntax recognition and binding lookup.
  Concurrency environment capture store emission now lives under `concurrency_emitter`; statement lowering still owns
  environment allocation and maps narrow emission statuses to statement diagnostics.
  Spawn failure branch emission now lives under `concurrency_emitter` with caller-provided block labels; statement
  lowering still owns block naming and current-block state.
  Concurrency binding registration now lives under `concurrency_emitter`; statement lowering still chooses binding
  names and result storage names after successful spawn CFG emission.
  Pending concurrency function-definition queuing now lives under `concurrency_emitter`; statement lowering still
  decides when successful spawn lowering has reached the queuing point.
  Drop cleanup authorization option application now lives with concurrency drop cleanup planning; statement lowering
  no longer knows the allowlist-vs-semantic-authorization declaration mapping.
  Primitive module constants lower into a context-owned typed constant table and substitute directly into function IR.
  Integer, address, Boolean, and floating literals, scalar references, unary operations, and arithmetic or bitwise
  constant expressions require no runtime global storage. Aggregate constants and unsupported scalar expression forms
  remain outside this first lowering slice.
  Address-typed constant validation accepts the documented `Address + integer` form, including aliased address bases
  and forward constant references. The resulting LLVM literal remains storage-free. This rule does not
  authorize general runtime address arithmetic or non-integer offsets.
  Primitive constant evaluation folds supported integer and floating arithmetic, comparisons, logical operations,
  unary operations, integer casts, and ternary selection before LLVM emission. `Float32` evaluation rounds at its
  lowered precision. Function IR consumes final scalar literals rather than backend-specific constant expressions.
  Fixed-array module constants lower recursively into immutable LLVM aggregate literals. Elements may use supported
  primitive constant expressions or references to local constants; whole-array references and nested fixed arrays
  remain storage-free and reuse ordinary aggregate value lowering.
  Record module constants also lower recursively into immutable named-struct literals. Ordinary, aliased, nested, and
  concrete generic records may contain supported primitive, fixed-array, or record constant values; fixed arrays may
  contain record values. Whole-record references, returns, and field projections remain storage-free.
  Choice module constants lower into immutable tag or direct `{ tag, payload }` literals. Payload-free, single-payload,
  multi-payload, aliased, and concrete generic choices recursively compose with supported constant values when every
  variant uses the direct payload ABI. Choices with distinct payload types use target-order immutable byte-array
  literals with ABI-defined aggregate padding and zero-filled trailing storage.
  Built-in `Maybe<T>` metadata is available to semantic constant and switch-pattern analysis without a source
  redeclaration. `Some(value)` and `Empty` module constants lower into immutable `{ i1, payload }` literals and compose
  recursively with aliases, records, and fixed arrays without runtime global storage.
  `Maybe<Unit>` constants use the tag-only ABI: `Empty` lowers to `i1 0` and `Some(unit)` lowers to `i1 1`. The `unit`
  literal remains a built-in value during constant reference validation rather than an ordinary constant dependency.
  Public constants are serialized in version-1 package interfaces as backend-neutral source type, canonical type
  identity, and source initializer metadata. Producer-private constant dependencies are expanded before serialization.
  Consumers localize imported types and constructor names, then reuse semantic validation and the local constant
  evaluator, so imported constants retain storage-free lowering and do not require producer runtime globals. Imported
  `Maybe<Unit>` constants and functions preserve the same `i1` ABI across separately emitted producer and consumer
  objects.
  Generic constructor expressions retain their protected-grammar type arguments in the syntax tree and package
  interface metadata. Pointer constants fold `Pointer<T>(Address)` to immutable LLVM `inttoptr` expressions. Pointer
  returns and aggregate-field addresses consume those expressions directly, including the tour's MMIO register-block
  pattern, without emitting a runtime global. Serialized package interfaces preserve this behavior when consumers
  rename both the imported register-block type and pointer constant; LLVM IR and object emission use the localized type.
  Source-type queries retain `address_of(value)` as `Pointer<ValueType>`. Raw and volatile writes therefore infer an
  unannotated value literal from the addressed destination type, including local and imported MMIO register fields.
  Expression lowering emits the storage pointer directly when `address_of(value)` is expected as `Pointer<T>`.
  Explicit `Address` contexts retain the existing `ptrtoint` conversion.
  Fixed-arity C imports derive their LLVM declarations and call operands from parsed return and parameter types. Local
  renaming through `as` changes only source lookup; the declared external symbol receives the same generated signature.
  End-to-end coverage includes renamed `strlen` and `memcmp` imports with pointer and `UIntSize` values. Fixed-to-C
  varargs adaptation remains a separate target ABI policy and must not be inferred from an arbitrary symbol name.
  Documented `return tail f(...)` calls retain a syntax-tree marker through lowering. ABI-compatible calls with
  supported scalar or scalar-payload choice results emit LLVM `musttail call`; unsupported ABI or cleanup shapes fail
  explicitly rather than weakening the source guarantee.
  ABI-compatible scalar-payload choice returns use the same guaranteed tail-call path. The aggregate call result is
  returned immediately with the identical LLVM choice type, preserving both tags and payloads without an adapter.
  Documented scalar `recur(...)` statements use a dedicated syntax node. A final top-level recur lowers to parameter
  PHIs at a recurrence header and one simultaneous-argument backedge. A final exhaustive switch may contain direct
  recurrent arms and one terminating statement per arm; ordinary value arms return directly and do not participate in
  a result PHI. A final `if` with `else` follows the same terminating-arm model. Multiple direct recurrent exits record
  predecessor/value pairs and feed one shared backedge PHI per parameter. Recursively nested final `if` and `switch`
  statements use the same collector and backedge without intermediate result PHIs. A final `unsafe` block delegates
  its tail statement to that collector while retaining the unsafe binding scope. Final recurrent arms may contain
  ordinary prefix statements before their terminating value, return, nested control, or `recur(...)`. A recurrent exit
  may automatically finalize recurrence-local `DynamicArray<T>` values in stable cleanup-plan registration order,
  including authorized per-element cleanup for owned element types,
  after evaluating recur arguments and before entering the backedge. A recurrence-local record that owns such a value
  through a field uses the field's established cleanup plan in the same interval; constructor transfer suppresses the
  former local owner. Other pending cleanup responsibilities remain explicit lowering gaps.
- Owned DynamicArray recurrence parameters use replacement semantics. Argument lowering first transfers each next
  owner; any current parameter not consumed by that transfer is finalized before the backedge. Aggregate parameter
  storage is refreshed from the recurrence-header PHI on every iteration. Named record, fixed-array, and choice
  parameters whose complete element, field, or variant-payload graph is recursively trivial to finalize use the same
  aggregate PHIs without cleanup IR. A record whose complete nonempty field graph consists of supported
  `DynamicArray<T>` leaves and named-record nodes also uses replacement semantics: replacement finalizes the current
  record after next-argument evaluation, forwarding transfers it, and terminating paths finalize the last value. A
  field or nested field moved into the next record is zeroed in current storage before whole-record cleanup, so
  remaining fields finalize independently in declaration order. Whole nested-record transfer zeroes the complete
  nested value. Owned named-record elements use the existing compiler-authorized element-cleanup walk before descriptor
  deallocation. Lowering records this cleanup responsibility only for parameters of recurrent functions; ordinary
  record parameters retain their established transfer behavior. Fixed `Array<Record, N>` recurrence parameters use the
  same replacement model when the element record has a supported cleanup graph. Static-index element transfers are
  tracked independently; transferred elements are zeroed before index-order cleanup of the current array. Other
  cleanup-bearing aggregates remain unsupported. Choice recurrence parameters use the same replacement model when
  every payload is trivial or has a supported DynamicArray cleanup graph. The active variant tag gates payload
  cleanup, transferred payload descendants suppress their matching descriptor cleanup, whole-choice forwarding emits
  no edge cleanup, and terminating paths finalize the last active payload. Repeated choice cleanup emission uses
  invocation-unique LLVM locals. Nested choice payloads use recursive tag guards before descriptor cleanup. A moved
  outer payload suppresses cleanup for every owned descendant, and live local inner-choice bindings finalize before
  the recurrence backedge. Generated record cleanup now traverses choice fields through the same active-tag ABI, so
  recurrent records and fixed arrays of records compose with cleanup-bearing choices. Fixed-array element transfer
  still zeroes the moved record before cleanup. Partial owned choice-field transfer uses the existing consumed-path
  walk: the moved field is zeroed before generated record cleanup, while sibling choice fields remain live. The same
  behavior composes through a fixed array. Casted and uncast decimal constant indices resolve to the same static
  `elementN` ownership identity, so independent projected fields from multiple elements may transfer on one edge.
  An explicitly typed immutable local may receive such a statically indexed owned projection; the source `elementN`
  path is consumed, and a later constructor transfer consumes the local without duplicating automatic cleanup.
  Runtime-indexed fixed-array projections use the same typed-local boundary through the existing indexed move gate,
  bounds-checked load, source-slot zeroing, and runtime cleanup identity.
  Runtime-indexed typed-local transfers from distinct fixed-array roots retain independent ownership identities and
  compose on one recurrent edge; each root is cleaned independently before the shared backedge.
  Same-root transfers of the same owned member require unsigned 64-bit index expressions with distinct compile-time
  values. Runtime-index ownership metadata carries the folded value, integer width, and signedness. Resolved module
  constants, imported constant aliases, immutable locals, and direct expressions participate when they resolve to
  unsigned `i64`. Narrower unsigned constants may participate through an explicit widening cast; signed widening,
  narrowing, equal, shadowed, or unresolved values retain conservative alias rejection. Direct arithmetic expressions
  use the same proof without intermediate locals. Foldable unsigned arithmetic also retains exact-width facts when
  bound to immutable narrow locals, allowing a later explicit widening cast to use the proof. A bare decimal operand
  may take the width of a proven unsigned sibling when its value fits that width; signed and mixed-width expressions
  remain excluded.
- Development builds may use the platform's monolithic shared LLVM target when component archives are unavailable;
  release packaging must use a static LLVM distribution to preserve statically linked tool executables.
- Block-form switch arms nested directly in a while loop use the enclosing loop condition and exit targets for
  `continue` and `break`.
  Production compile-link-run and IR coverage verify both control-flow edges without a separate loop-switch ABI or
  source construct.
- Direct returns inside while bodies reuse the enclosing function's established return lowering, including type
  checking and automatic cleanup. A fully terminating body leaves the loop exit with its pre-body ownership state,
  preserving the condition-false path.
- Repeat bodies use the same return-aware function statement policy. Internal statement flow distinguishes proven
  function return from loop-local or mixed termination. All-return if and switch bodies propagate the stronger flow,
  allowing repeat lowering to omit unreachable condition and exit blocks. Loop-local `break` and `continue` retain
  their required targets, and condition-reaching bodies retain their existing ownership-state commit.
- A non-Unit function may end with a repeat statement when every mandatory first-iteration path returns from the
  function. Semantic analysis admits repeat as a final candidate while preserving return-expression type checks;
  lowering requires the proven function-return flow and rejects condition-reaching or loop-local termination paths.
- Sequence, fixed-array, and array-literal for bodies use the same return-aware function statement policy. The existing
  iterable-specific iteration, cleanup, and loop-target implementations remain unchanged; only nested statement
  dispatch now receives the enclosing function return type.
- Unsafe block bodies use the same return-aware function statement policy. The unsafe context and block-local binding
  scope remain unchanged; nested statement dispatch now receives the enclosing function return type.
- A non-Unit function may end with an unsafe block when every path explicitly returns from the function or the block
  has an established final value expression. Explicit-return bodies require proven function-return flow. Value bodies
  use ordinary value-block lowering while retaining the unsafe binding scope and ownership-transfer state.
- A function return from an unsafe block unwinds deferred cleanup registered in that block before emitting the return.
  Compile-link-run coverage observes the deferred call, and IR coverage pins cleanup-before-return ordering.
- A while-body scope unwinds its deferred cleanup once per entered iteration, both before a function return and before
  the ordinary loop backedge. Runtime coverage also verifies the condition-false exit does not add cleanup for an
  unentered body scope.
- A repeat-body scope unwinds its deferred cleanup once per entered iteration, both before a function return and before
  post-test condition evaluation. Runtime coverage verifies early return and condition-driven completion.
- A fixed-array for-body scope unwinds its deferred cleanup once per entered iteration, both before a function return
  and before ordinary iteration continuation. Runtime coverage verifies early return and full exhaustion.
- A DynamicArray for-body scope uses the same defer rule through its distinct runtime sequence loop. On early return,
  body cleanup runs before automatic iterable deallocation and the scalar return. Ordinary iterations run body cleanup
  before the loop continue edge. Runtime coverage verifies early return and full exhaustion.
- An array-literal for-body scope unwinds deferred cleanup through its compile-time-unrolled iteration blocks. Cleanup
  runs before a function return and before the next literal element. Runtime coverage verifies early return and full
  exhaustion. The fixed-array, dynamic-sequence, and array-literal defer-return paths are now independently proven.
- An if-body scope unwinds deferred cleanup before a function return and before ordinary branch merge. An unentered
  branch schedules no cleanup. Production compile-link-run and IR coverage verify all three paths without fixture-only
  lowering options.
- A block-form switch-arm scope unwinds deferred cleanup before an arm-local function return and before ordinary arm
  merge. An unselected arm schedules no cleanup. Production compile-link-run and IR coverage verify all three paths.
- A guard failure scope unwinds deferred cleanup before its required early return. A successful guard bypasses the
  failure scope and schedules no cleanup. Production compile-link-run and IR coverage verify both paths.
- A nested if scope inside a while loop unwinds deferred cleanup before `continue` branches to the loop condition.
  Iterations that do not enter the nested scope schedule no such cleanup. Production compile-link-run and IR coverage
  verify the selected and ordinary iteration paths.
- A block-form switch arm inside a while loop unwinds deferred cleanup before `break` branches to the loop exit.
  Unselected arms schedule no such cleanup and retain their ordinary switch-merge and loop-backedge behavior.
  Production compile-link-run and IR coverage verify both paths.
- A nested if scope inside a repeat loop unwinds deferred cleanup before `continue` branches to the post-test condition.
  Iterations that do not enter the nested scope retain ordinary body-to-condition behavior. Production compile-link-run
  and IR coverage verify the selected and ordinary iteration paths.
- A nested if scope inside a repeat loop unwinds deferred cleanup before `break` branches to the repeat exit. The
  selected path bypasses the remaining body and post-test condition. Production compile-link-run and IR coverage verify
  the cleanup and exit ordering.
- Nested if scopes inside fixed-array and DynamicArray for loops unwind deferred cleanup before explicit `continue`.
  Fixed arrays and array literals share the unrolled `ForLoopBlockPlan` and next-iteration target; DynamicArray uses a
  distinct runtime continue block that advances its index. Production compile-link-run and IR coverage verify both
  unique control-flow paths without duplicating the shared array-literal planner proof.
- Nested if scopes inside fixed-array and DynamicArray for loops unwind deferred cleanup before explicit `break`.
  Fixed arrays and array literals share the unrolled loop-exit target; DynamicArray uses a distinct runtime exit before
  automatic descriptor cleanup. Production compile-link-run and IR coverage verify both unique control-flow paths.
- Scalar function returns compose across mixed nested loop families through the shared return-aware body policy.
  Production compile-link-run and IR coverage exercise `while` containing `repeat` and fixed-array `for`, plus
  `repeat` and fixed-array `for` containing `while`, with both early-return and loop-exhaustion outcomes.
- Nearest-loop target-stack routing is proven across all six ordered mixed pairs of `while`, `repeat`, and fixed-array
  `for`. Each inner loop executes both `continue` and `break`; runtime scoring proves the outer loop remains active,
  while IR checks pin each transfer to the inner condition, next iteration, or exit block.
- Non-value guard CFG construction now uses a shared callback-based lowering helper. Function bodies retain their
  return-aware failure-block dispatcher, while specialized while bodies supply their own recursive dispatcher and now
  accept guard failure returns. Repeat and for bodies retain their existing return-aware path through the same helper.
- Guard failure returns nested in while, repeat, and fixed-array for body scopes replay deferred cleanup in lexical
  LIFO order: guard-local cleanup first, then loop-body cleanup, then the return. Successful guard paths never register
  failure cleanup and retain one loop-body cleanup per completed iteration.
- Direct local `DynamicArray<T>` cleanup plans now follow non-value lexical block scopes. Normal loop iterations clean
  body-local descriptors before continuing; guard failure returns clean guard-local descriptors before enclosing body
  descriptors while transferring the returned descriptor to the caller. Stable descriptor-storage identities keep
  this ordering valid when aggregate cleanup removes descendant plans first.
- Runtime DynamicArray iteration now has production proof for the same lexical ownership rules. Guard failure cleans
  guard-local and body-local descriptors before the function-local iterable, while ordinary iterations clean the body
  descriptor before the indexed continue edge. Returned descriptors remain caller-owned on both outcomes.
- Loop-local records with owned DynamicArray descendants now clean at lexical scope exit through their generated
  aggregate cleanup functions. Active aggregate lifetime entries are registered when local cleanup plans are seeded,
  restored with branch state, and consumed in reverse lexical order on returns and loop backedges.
- Loop-local choices with owned DynamicArray payloads use the same explicit lifetime entries while retaining
  tag-sensitive choice cleanup. Mixed aggregate scopes dispatch each live owner through its established cleanup path in
  reverse lexical order rather than grouping cleanup by aggregate kind.
- Loop-local `Maybe<T>` values whose payloads contain owned DynamicArray descendants use the same explicit lifetime
  entries. Cleanup remains presence-gated, runs in reverse lexical order on early returns, and runs before normal loop
  backedges without exposing cleanup operations in Orison source.
- Loop-local fixed arrays of records with owned DynamicArray descendants also use explicit lifetime entries. Scoped
  cleanup walks each array's established descendant descriptor plans when no generated element cleanup symbol exists,
  preserving reverse lexical owner order on returns and cleanup before normal loop backedges.
- Nested loop-local fixed arrays resolve through their nested Array layers to the cleanup-bearing record leaf. Their
  existing descendant descriptor plans remain grouped under the outer lexical owner, so all nested guard descendants
  clean before body descendants on failure and all body descendants clean before normal loop backedges.
- Guaranteed scalar tail calls now separate argument evaluation from call emission. Lowering evaluates arguments,
  replays function-return cleanup, then emits the planned LLVM `musttail` instruction immediately before `ret`.
  Ordinary and guard-failure returns share this ordering without adding source syntax or changing the ABI.
- Guaranteed scalar tail calls also compose with compiler-derived owned record cleanup. Lowering evaluates aggregate
  projections used by tail-call arguments, calls the package-qualified generated record cleanup exactly once, clears
  the local record, and keeps `musttail` immediately before `ret`.
- Guaranteed scalar tail calls compose with direct local choices carrying owned DynamicArray payloads. Argument
  evaluation precedes the inline tag-sensitive cleanup CFG, and both the active and empty variants merge immediately
  before adjacent `musttail` and `ret` instructions.
- Guaranteed scalar tail calls compose with direct local `Maybe<DynamicArray<T>>` values. Argument evaluation precedes
  the inline presence-sensitive cleanup CFG, and both the present and empty paths merge immediately before adjacent
  `musttail` and `ret` instructions.
- Function-top-level owned aggregate locals now consume the same active-owner stack as nested scopes. Mixed record,
  choice, and `Maybe<T>` owners unwind in reverse lexical order before a guaranteed tail call instead of falling
  through to cleanup grouped by aggregate category.
- Function-top-level direct `DynamicArray<T>` locals now join that active-owner stack. Interleaved direct arrays and
  owned aggregates unwind through their established cleanup emitters in one reverse-lexical sequence, after nested
  lexical-scope cleanup and before a guaranteed tail call.
- Ordinary non-tail recursive functions automatically finalize function-local `DynamicArray<T>` owners in every
  returning frame. Base and recursive paths each deallocate after result evaluation and before returning; recursive
  paths therefore retain the current frame's owner until the nested call completes.
- Ordinary recursion can return an owned `DynamicArray<T>` while each outer frame finalizes a distinct local owner.
  The forwarded result remains owned by the caller while each outer scratch owner is finalized before return.
- Runtime-prelude discovery retains inferred source types for unannotated call-result bindings. Indexed
  `DynamicArray<T>`, fixed `Array<T, N>`, and `View<T>` results request the shared bounds-failure declaration through
  their container-specific checks; one container kind cannot mask a missing request from another.
- Indexed assignment preserves inferred call-result access. Mutable fixed-array results and `exclusive.View<T>`
  results emit checked stores, while inferred `shared.View<T>` results retain read-only access and fail semantic
  validation before lowering.
- Nested direct arrays and cleanup-bearing records already compose through the same owner dispatch. Early returns and
  ordinary loop backedges both unwind later array, record, then earlier array before transferring control.
- Nested direct arrays also compose with tag-sensitive choices and presence-sensitive `Maybe<T>` owners. Active and
  empty payloads share one reverse-lexical CFG sequence before early returns and ordinary loop backedges.
- Fixed non-generic C exports share ordinary function-body lowering while selecting either their source name or an
  explicit external name as the emitted LLVM definition symbol. Their bodies participate in module string collection.
- The scalar LLVM type map includes spec-defined signed and unsigned integers through 128 bits. Integer expression
  lowering recognizes `i128` for arithmetic, comparisons, and width-changing casts.
- Payload-bearing choices preserve Float widths through their existing tagged representations. Heterogeneous Float
  payloads use target-sized byte storage, while `Maybe<Float32>` and `Maybe<Float64>` use typed `{ i1, payload }`
  values; constructor-pattern switches recover the declared payload type before use.
- Float values use the shared scalar control-flow paths without a separate merge model. Ternary, final `if`, and final
  `switch` expressions emit width-preserving Float PHIs; statement branches store and reload the declared Float width.
- Float loop state uses the existing typed mutable storage in `while` and `repeat`. Scalar `recur` parameters retain
  their declared Float width in recurrence-header and backedge PHIs, so self-tail recurrence does not consume stack.
- `Unit` functions use the same `recur` header, parameter PHIs, and shared backedge as value-returning functions.
  A terminal `unit` expression emits `ret void`; recurrent paths emit no self-call and consume no additional stack.
- Immutable Float bindings retain the already-lowered SSA value directly. They do not use the integer-only `add 0`
  naming operation or introduce floating arithmetic that could alter IEEE signed-zero behavior.
- Non-owning `View<T>`, `shared.View<T>`, and `exclusive.View<T>` parameters can participate in `recur`. Their finite
  `{ ptr, length }` descriptors flow through recurrence-header and shared-backedge PHIs without cleanup or allocation.
- Computed helper-returned `shared.View<T>` descriptors can feed `recur` directly. The helper call result becomes the
  next descriptor PHI input while recurrence remains stack-safe and non-owning.
- Distinct helper-returned `shared.View<T>` descriptors from separate final-control branches converge through one
  shared recurrence backedge. The descriptor PHI retains both branch predecessors without recursive calls.
- ABI-compatible guaranteed tail calls preserve named-record and fixed-array return values. Each aggregate `musttail`
  call remains immediately adjacent to its matching aggregate `ret`, and linked callers consume both results.
- Guaranteed tail calls preserve owned scalar-element `DynamicArray<T>` results. The callee and forwarding function
  transfer the descriptor without cleanup; the caller reads the result and performs the sole deallocation.
- Guaranteed tail calls preserve owned-record-element `DynamicArray<T>` results. The callee and forwarding function
  transfer the descriptor without cleanup; the caller performs the element cleanup walk before the sole descriptor
  deallocation.
- Guaranteed tail calls preserve records containing owned-record-element `DynamicArray<T>` fields. The callee and
  forwarding function transfer the complete record without cleanup; the caller invokes generated record cleanup,
  which finalizes the elements before deallocating the nested descriptor.
- Oversized choice results use a caller-provided `sret` slot. Ordinary calls allocate and load that slot; guaranteed
  tail calls forward the enclosing slot through an adjacent `musttail call void` and `ret void`. Choices carrying
  owned `DynamicArray<T>` payloads retain tag-guarded caller cleanup for payload and payload-free variants.
- Imported choice layouts participate in dynamic-array runtime operation discovery. A consumer that receives an
  imported choice with a `DynamicArray<T>` payload therefore declares and invokes descriptor deallocation even when
  the consumer contains no local dynamic-array construction.
- Package-interface format `1` records producer-authorized compiler-owned cleanup symbols. Explicit type imports
  localize those capabilities for semantic authorization, while lowering calls the producer symbol without emitting
  a duplicate definition. Export and parse paths require the deterministic package-and-type symbol rather than
  accepting arbitrary ABI names. This permits imported choices carrying `DynamicArray<Record>` payloads to clean each
  active element before descriptor deallocation.
- Public aggregate field identities recursively supply dependent record and choice layouts to lowering without adding
  source-visible imports. An imported cleanup authorization may satisfy a field dependency in a local aggregate
  cleanup body, but only the package that declares the field type emits its cleanup definition. A consumer therefore
  calls its facade's aggregate cleanup, and that facade calls the original producer cleanup symbol.
- Transitive aggregate dependencies without an explicit source import use lowering-only names containing a hexadecimal
  encoding of the declaring package identity. Explicit imports retain their source name or alias. This keeps equally
  named dependencies from separate packages distinct after LLVM identifier sanitization without adding surface syntax.
  If a source-declared type or explicit import already uses the derived name, lowering selects the first free numeric
  suffix; user declarations remain unchanged and no identifier prefix is reserved from source programs.
- Transitive aggregate resolution fails during semantic analysis when a required declaring package interface or type
  declaration is unavailable. The diagnostic identifies the package-qualified dependency at the originating import;
  LLVM lowering does not run with an incomplete aggregate layout.
- Imported aggregate aliases distinguish valid non-aggregate targets from resolution failures. Missing target package
  interfaces, missing target declarations, and alias cycles report at the originating import before LLVM lowering.
- Direct imports are validated against available package interfaces before semantic declaration resolution. Missing
  package interfaces and missing exported declarations report at the import and prevent LLVM lowering. The `--parse`
  command retains semantic validation and accepts the same leading package-interface options as compilation commands.
- Future ADRs should define the lowering pipeline, incremental compilation architecture, and runtime boundary.
- Host linking publishes executables atomically. The host linker writes to a uniquely named sibling temporary path and
  renames it over the requested output only after successful linking. Failed links remove the temporary output and
  preserve any existing executable. Driver artifact coverage pins successful replacement and failed replacement.
- Object files, package interfaces, and specialization-request artifacts use the same publication contract. The driver
  writes complete bytes to a uniquely named sibling temporary path and renames only after a successful close. Compile
  and publication failures preserve existing destinations and remove temporary files. Driver artifact coverage pins
  stale-file replacement and failed-compilation preservation for all three artifact kinds.

## Follow-up work

- Add the first shared foundation/source/diagnostics libraries.
- Define the initial frontend pipeline from source text to parsed syntax trees.
- Replace the provisional external host-link driver with a deliberate cross-platform linker strategy.
- Replace the initial `printf` compatibility entry with explicit target ABI metadata before broadening fixed-to-C
  varargs adaptation beyond that validated symbol.
