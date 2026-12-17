# Implementation Gap Analysis

## Brief Snapshot

Date: 2026-12-17

- Recurrence-local records with one direct owned DynamicArray field already lower through existing field cleanup
  plans. Argument evaluation precedes deallocation and zeroing, which precede the shared backedge. Direct IR and
  linked runtime coverage close the stale gap without a compiler or ABI change.
- ABI-compatible guaranteed tail calls now have direct choice-return proof. The emitted aggregate `musttail call` is
  immediately followed by a matching aggregate return, and linked execution preserves both scalar-payload variants.
  Existing lowering required no compiler or ABI change.
- `Unit` recurrence now lowers through the same parameter PHIs and shared backedge as value-returning recurrence.
  Terminal `unit` arms emit `ret void`, and compile-link-run coverage proves one million stack-safe iterations. This
  closes an implementation restriction that was not present in the protected language definition.
- Float control-flow composition now has direct IR and compile-link-run coverage. Ternary, final `if`, and final
  `switch` values preserve both Float widths through LLVM PHIs, while statement branches preserve widths through
  mutable storage. Existing lowering required no compiler or ABI change.
- Float loop-carried composition now has direct IR and compile-link-run coverage. `while` and `repeat` retain typed
  mutable storage, while scalar `recur` uses width-preserving header and backedge PHIs for stack-safe self-tail
  recurrence. Existing lowering required no compiler or ABI change.
- Direct-final Float concurrency results now have IR and compile-link-run coverage. `Float32` task await and `Float64`
  thread join paths use width-sized storage, typed loads, handle destruction, and direct return. Immutable Float
  bindings now retain their SSA value instead of emitting an invalid integer naming instruction.
- Nested Float task and thread results now have IR and compile-link-run coverage across two runtime boundaries. Inner
  synchronization, typed load, destruction, and forwarding precede the matching outer sequence; the existing runtime
  ABI remains unchanged.

Date: 2026-12-16

- Grammar and tour forms have broad parser and semantic coverage. The native pipeline supports the validated lowering
  matrix, not every valid feature composition.
- Mature lowering covers control flow, concrete generics, records, choices, arrays, packages, fixed-arity C imports,
  pointers, recurrence, automatic owned cleanup, and task/thread synchronization.
- Fixed, non-generic C exports lower under default or explicit external names. Host coverage spans supported scalar and
  pointer types, local and imported aliases, unsafe raw memory access, and scalar `if`/value-switch control flow.
- Production interface values remain blocked on approved source semantics. Internal dispatch metadata and a borrowed
  existential ABI already exist.
- Major gaps remain general C binding discovery, design-gated aggregate exports, complete async executor/cancellation
  behavior, cross-target linking, richer source-span diagnostics, and unproven valid feature compositions.
- No unapproved syntax or grammar divergence was found.
- The next bounded lowering proof is helper-call `Bool` conditions in `while` and `repeat`. This is approved expression
  composition with no new syntax, ownership policy, foreign ABI, or interface-value design.
- Helper-call `Bool` conditions now have compile-link-run and IR coverage in both `while` and `repeat`. The pre-test
  loop proves zero-entry behavior; the post-test loop proves mandatory first entry. No compiler change was required.
- Short-circuit `and` and `or` loop conditions now compose helper calls with `while` and `repeat`. Runtime coverage
  exercises skipped and evaluated RHS paths; IR coverage pins RHS isolation, PHI values, and outer loop branching.
- The tour's `repeat ... while not ready()` composition now has direct compile-link-run and IR coverage. The helper
  result is negated in the condition block before selecting the repeat body or exit.
- The next bounded non-loop slice is a fixed scalar thread `.join()` used directly as a function's final value.
  Generated-source IR coverage already existed; checked-in compile-link-run coverage was absent.
- Direct final scalar thread joins now have checked-in compile-link-run coverage. IR assertions pin synchronization,
  typed result loading, handle destruction, and direct return order without syntax or runtime ABI changes.
- Direct final named-record thread joins now have matching checked-in coverage. Typed aggregate result storage, join,
  load, handle destruction, function return, and caller field projection compose through the unchanged runtime ABI.
- Direct final scalar-payload choice joins now cover both variants. Tagged result storage, join, load, destruction,
  aggregate return, and caller-side switching preserve each tag and payload through the unchanged runtime ABI.
- Direct final fixed-array thread joins now preserve typed inline storage, synchronization and destruction order,
  aggregate return, and caller-side indexing through the unchanged runtime ABI.
- Direct final scalar task awaits now cross an async helper's ordinary function return boundary. Typed result storage,
  await, load, destruction, scalar return, and caller use compose through the unchanged runtime ABI.
- Direct final named-record task awaits now cross the same helper boundary. Nominal result storage, synchronization,
  destruction, aggregate return, and caller field projection compose through the unchanged runtime ABI.
- Direct final scalar-payload choice task awaits now cross the helper boundary for both variants. Tagged storage,
  synchronization, destruction, aggregate return, and caller switching preserve each tag and payload.
- Direct final fixed-array task awaits now complete the basic helper-return shape matrix. Typed inline storage,
  synchronization, destruction, aggregate return, and caller indexing compose through the unchanged runtime ABI.
- Ordinary compatible `Float32` and `Float64` arithmetic now lowers through `fadd`, `fsub`, `fmul`, and `fdiv`.
  Semantic, IR, object, C ABI, and host execution coverage validate all four operators. Floating remainder and
  implicit mixed-width conversion remain unsupported.
- Compatible `Float32` and `Float64` comparisons now lower through IEEE-style partial predicates. Equality and ordered
  relations are false for NaN, while inequality is true; C++ host execution validates finite and NaN behavior at both
  widths. Floating remainder and implicit mixed-width conversion remain unsupported.
- Unary Float `+` now preserves its operand directly, while unary Float `-` emits `fneg` for both widths. Semantic,
  IR, C ABI, and C++ host coverage validate aliases, literals, ordinary values, and negative zero without syntax or
  ABI changes.
- Float `+=`, `-=`, `*=`, and `/=` now preserve target width and emit the matching LLVM floating-point instruction.
  Semantic, IR, C ABI, and host coverage validate aliases, contextual literals, both widths, and mixed-width rejection;
  `%=` remains integer-only.
- Explicit Float literals and same-representation Float or Float-alias casts lower without conversion instructions and
  have C ABI host coverage. Cross-width Float and integer/Float casts remain blocked pending explicit rounding,
  overflow, NaN, infinity, and out-of-range semantics; diagnostics identify both source and target types.
- Float record fields and fixed-array elements now have direct IR and compile-link-run coverage for construction,
  projection, constant and runtime indexing, plain mutation, compound mutation, and bounds-checked storage access at
  both widths. Existing aggregate lowering required no compiler or ABI change.
- Heterogeneous choices and built-in `Maybe<T>` now have direct IR and compile-link-run Float payload coverage.
  Constructors, empty variants, exhaustive switches, and payload bindings preserve `Float32` and `Float64` through
  the existing tagged ABIs without a compiler change.

Date: 2026-11-27

- The grammar and tour have broad parser and semantic coverage. The native pipeline emits, links, and runs the
  validated source matrix, but backend support remains composition-driven rather than complete for every valid shape.
- Mature lowering includes scalar and aggregate control flow, fixed and dynamic arrays, concrete generic
  specializations, choices, packages, fixed-arity C calls, pointers, and task/thread results and synchronization.
- The two-awaited-index nested `DynamicArray<T>` read and assignment matrices are complete for success plus inner and
  outer bounds failure. Evaluation order, task cleanup, checked indexing, and recursive ownership cleanup are proven.
- Direct local `DynamicArray<T>` branch-local ownership reconciliation is implemented. A final `if` can consume a
  pre-existing local in one arm, emit automatic cleanup in the retaining arm, and merge both arms as consumed. Both
  runtime outcomes now have compile-link-run coverage.
- Record-owned `DynamicArray<T>` fields also reconcile across a final `if`: the retaining arm cleans and zeroes the
  projected descriptor, the consuming arm transfers it, and outer-record cleanup is suppressed after the merge. Both
  runtime outcomes now have compile-link-run coverage.
- Final `if` and final `switch` now reconcile arbitrary-depth named record paths consumed in one arm or case when the
  terminal type is recursively trivial to finalize. No cleanup IR is needed; all continuing states merge as consumed
  and post-merge reuse remains invalid.
- Constant and runtime-selected fixed-array indices, including multiple nested runtime indices, compose with named
  record paths under the same proof when the terminal type is recursively trivial to finalize. Runtime-selected
  cleanup-bearing descendants remain blocked.
- Broad remaining projects are production interface values, general C binding discovery, cross-target linking, richer
  source-span diagnostics, and complete async cancellation/executor semantics. These are not suitable for the next
  bounded iteration.

- `orisonc` has a complete native pipeline for the validated source matrix: parsing, semantic analysis, LLVM IR,
  object emission, linking, and execution.
- Mature lowering areas include scalar and aggregate control flow, fixed arrays, concrete generics, package-directed
  generic specialization, module constants and imports, raw/volatile pointer access, substantial `DynamicArray<T>`
  ownership cleanup, scalar task/thread execution, and aggregate task/thread results for records, fixed arrays, nested
  fixed arrays, fixed arrays of records, records containing fixed arrays, and choices with scalar, fixed-array, or
  named-record payloads.
- Backend-validated tour examples prove representative slices, not arbitrary composition of every language feature.
- Value-level `Maybe<Unit>` now has a tag-only LLVM `i1` ABI. `Empty` and `Some(unit)` constructors lower to `false`
  and `true`, while source typing continues to distinguish `Bool` from `Maybe<Unit>`.
- Null-safe `Unit` method calls now produce `Maybe<Unit>` values for direct returns and typed immutable bindings.
  Final switches consume direct and bound tag-only values with `Some(payload)` and `Empty` patterns. Annotated and
  inferred mutable bindings preserve source identity through initialization, reassignment, loads, returns, and calls.
- Record fields and fixed arrays preserve `Maybe<Unit>` identity through construction, projection, assignment,
  indexing, nested switch consumption, and linked execution while rejecting `Bool` stores.
- Ternary and final `if`/`switch` values merge `Maybe<Unit>` through `i1` PHIs, statement-level branches preserve it
  through mutable assignment, and mixed `Bool` arms remain invalid.
- Module constants lower `Maybe<Unit>` to storage-free `i1` literals. Version-1 package interfaces preserve imported
  constant and function source identity across aliases, separate object emission, linking, and execution.
- Imported source aliases resolve to tag-only `Maybe<Unit>` for switch consumption and concrete generic function ABI.
  Explicit specialization routing and automatic build-plan discovery produce matching package-qualified `i1` symbols.
- Concrete generic record fields and generic choice payloads preserve `Maybe<Unit>` source identity through
  construction, projection, payload binding, switch consumption, and linked execution while rejecting `Bool` stores.
- Ordinary fixed-arity C imports generate declarations and calls from parsed signatures, including renamed symbols,
  pointer parameters, and size-width values. Source calls remain finite and statically checked.
- Concrete non-generic interface implementations now have declaration-ordered internal dispatch metadata. A borrowed
  `{ ptr, ptr }` existential ABI, shared scalar/record receiver thunks, immutable dispatch tables, existential
  construction, and typed indirect calls have verifier-backed internal emitters. Production source integration remains
  open since current semantic validation does not treat interface declarations as ordinary value types. Exclusive
  pointer-native receivers have production-source thunk coverage; exclusive by-value receiver adaptation remains open.
- General C variadic adaptation needs explicit target metadata. Cross-target linking and richer source-span diagnostics
  remain broader tooling gaps.
- Record and scalar-payload choice task/thread results now pass checked-in compile-link-run coverage without changing
  the runtime ABI. Choice coverage includes direct payload storage and erased storage for variants with distinct scalar
  layouts. Aggregate capture cleanup remains gated by ownership work; broader async ABI, suspension, cancellation, and
  executor semantics remain design work rather than unblocked lowering tasks.
- Nested scalar task/thread bindings now propagate transitive immutable captures, generated entry/cleanup thunks,
  result types, and synchronization through checked-in compile-link-run coverage.
- Inner task/thread expressions now capture enclosing-body locals without adding those locals to the outer environment.
- Mixed task/thread nesting now composes both runtime symbol families and applies capture marker checks at every crossed
  boundary.
- Fixed-array results now retain typed layout and target sizing through two nested task or thread result-storage layers.
- Named-record results now retain nominal LLVM layout and target sizing through two nested task or thread result-storage
  layers.
- Scalar-payload choice results now retain their tag and payload through two nested task or thread result-storage
  layers.
- Distinct-layout scalar-payload choices now retain their tag and erased payload bytes through two nested task or thread
  result-storage layers.
- Nested owned aggregate capture cleanup plans now retain exact generated thunk identity and isolate candidates per
  concurrency boundary. Each non-empty plan now requires semantic authorization, and readiness correlation proves one
  matching type-level authorization plus one emitted declaration across both boundary-local plans. Cleanup calls remain
  gated by the existing explicit authorization options.
- Nested cleanup-thunk IR now has source-backed proof under explicit semantic test authorization. Outer and inner
  thunks emit boundary-local environment field addresses and call the shared concrete cleanup definition. Normal
  cleanup emission remains unchanged.
- The complete authorized nested-cleanup module passes LLVM verification, and each task spawn carries its exact
  boundary-local cleanup pointer.
- Paired normal-options proof retains both nested cleanup plans and their candidate metadata while reporting both as
  blocked and emitting no concrete cleanup definition or call. The nested concurrency cleanup gate audit is complete.
- Nested outer tasks now support final scalar expressions that combine a thunk-local value with an awaited inner-task
  result. Semantic typing and LLVM lowering are proven for `outer_value + await inner`.
- Explicitly typed locals now have verifier-backed `await` coverage in scalar comparisons, direct function-call
  arguments, and ternary arms. Branch-dependent task handles merge as live-or-null pointers so automatic cleanup
  retains the unselected task at runtime.
- Concurrency plans and bindings now retain semantic result source types, and unannotated locals recover those types
  through composed `await` comparisons, direct calls, and ternaries.
- Recommended next implementation: add compile-link-run coverage for both composed-`await` ternary outcomes, proving
  selected-task synchronization and automatic unselected-task cleanup at runtime.

Date: 2026-09-03

- `orisonc` has an end-to-end C++ compiler path: parse, semantic checks, LLVM IR emission, object emission, host
  linking, and direct `run`.
- `DynamicArray<T>` production lowering is strong for local values, owned parameters, returned values, aggregate
  fields, nested fields, branch/switch joins, forwarded helpers, choice payload bindings, final control flow, computed
  same-owner iteration, owned-element cleanup walks, deallocation, and post-move diagnostics.
- Remaining `DynamicArray<T>` work is less about the base descriptor and more about broadening proof coverage:
  generalized computed owners, runtime-index cleanup edge cases, generic descriptor instantiation, moved-field
  finalization, and automatic cleanup from semantic facts.
- Overall lowering is solid for the curated examples and smoke matrix, but still shape-driven. Unsupported diagnostics
  remain the safety boundary for unproven syntax combinations.
- Major language areas still needing broader lowering are generic functions beyond selected instantiations, complete
  interface dispatch, fuller `Maybe<Unit>` value behavior, cross-target host linking, richer FFI binding generation,
  and source-span-quality diagnostics across all failure paths.
- Estimated status: `DynamicArray<T>` lowering is roughly production-usable for proven fixture families and still
  incomplete for arbitrary user composition. Whole-language lowering is an early compiler prototype with a strong
  backend spine, not a complete implementation.

Date: 2026-08-29

This note is an implementation snapshot. It does not define language syntax or semantics.

## Current Position

- `orisonc` has a native C++ pipeline for source loading, parsing, semantic checks, LLVM IR emission, object emission,
  host linking, and direct `run`.
- The examples suite marks the tour slices as backend-validated, including FFI, aggregate access, choices, pointers,
  views, dynamic arrays, unsafe operations, and scalar concurrency demos.
- `DynamicArray<T>` has strong coverage for descriptor ABI, append/grow, checked indexing, iteration, owned-element
  owned-element cleanup, returned aggregate fields, nested fields, branch joins, switch joins, and final-control-flow cleanup
  composition.
- Runtime-index member cleanup has extensive proof, reporting, mutation-gate, and smoke coverage, including selected
  production-path promotion. Ordinary production `--emit-llvm` smoke coverage now pins generated member-cleanup helpers,
  sibling cleanup calls, descriptor deallocation, and clean diagnostics for source-backed nested-member and two-owner
  fixtures. Ordinary production object/link/run, `--emit-object`, and `--build` coverage now also covers source-backed
  nested-member, two-owner, and two nested-owner member-cleanup fixtures.
- Array CLI production coverage now runs through targeted CTest modes for examples, core computed arrays, returned
  cleanup, forwarding, and final-control cleanup while preserving direct full-matrix execution.
- Null-safe member calls used as statements are covered directly at the statement-emitter seam. Non-void calls reuse
  expression lowering and discard `Maybe<T>` results; void calls branch on the receiver tag and merge without
  materializing `Maybe<Unit>`.
- Name hygiene has a reusable lowering symbol registry for source functions, foreign declarations, generated helpers,
  runtime prelude declarations, owned-cleanup symbols, and record type identifiers.

## Remaining Gaps

- Lowering is broad but still fixture-driven; unsupported diagnostics remain the safe boundary for unproven source
  shapes.
- Cleanup should move toward automatic lowering from checked ownership/type facts for ordinary writers. Owned cleanup
  remains internal or future-gated unless the language surface explicitly accepts a destructor protocol.
- Value-level `Maybe<Unit>` remains gated; current void null-safe member-call support is statement-only.
- The semantic representation now exposes checked module-level facts, visited expression types, callable targets,
  ownership facts, owned-cleanup obligations, aggregate paths, and DynamicArray descriptor facts. Semantic planned-drop reports,
  owned-cleanup authorization reports, DynamicArray descriptor cleanup, lifetime planning, readiness reporting, and CLI
  descriptor reports consume summary-backed facts. `SemanticAnalysisResult` no longer exposes compatibility
  planned-cleanup or descriptor-origin vectors. The descriptor projection helper has been removed. Internal DynamicArray
  descriptor lifetime/readiness state now uses summary binding terminology.
- DynamicArray production readiness is strongest for proven local, parameter, returned, branch, switch, and aggregate
  field paths; shared production defaults now cover construction, index, append, cleanup, computed `for`, and
  runtime-index member cleanup. Production defaults now explicitly enable descriptor cleanup planning. Owned cleanup now
  joins shared production defaults for audited aggregate cleanup paths, including runtime-index constructor move
  shape-fault coverage, module-rewrite audit paths, and staged member-cleanup gate checks. Abstract generic descriptors
  remain readiness metadata until concrete instantiation proves element layout and cleanup. Concrete generic
  owned-parameter cleanup can seed bound cleanup from generated owned-cleanup definitions after function
  emission resolves abstract descriptor parameter types from specialization suffixes; cleanup planning accepts the same
  concrete owned-cleanup-symbol proof when no concrete parameter summary exists. Returned descriptor lifetime plans now carry
  exact cleanup-owner proof, so return cleanup release consumes typed provenance directly. Computed ownership planning
  now unwraps source-proven descriptor-forwarding helper calls for returned descriptor iteration, and returned
  descriptors moved through local alias chains are covered by the same computed final-use cleanup path. Returned
  choices carrying DynamicArray payloads now bind caller-side switch payloads into that same cleanup path and reject
  later payload reuse after final-use cleanup. The returned/computed cleanup matrix is now pinned for direct returns,
  branch and switch joins, aggregate and nested aggregate fields, source-proven helper forwarding, local alias chains,
  returned choice payloads, missing-owned-cleanup boundaries, owner mismatch boundaries, and post-cleanup reuse diagnostics.
  Multi-candidate runtime-index cleanup fixtures now share the same production-default audit/module-rewrite helper.
  Single-candidate module-mutation and module-rewrite checks now use named option helpers. Runtime-index emission,
  insertion, mutation, owned-cleanup surface, cleanup-audit-only, and rewrite-execution-only staged checks now use named
  option helpers. Production `--emit-llvm` coverage now directly asserts the promoted member-cleanup IR shape for
  source-backed nested-member and two-owner fixtures, and production object/link/run, `--emit-object`, and `--build`
  coverage now covers the source-backed nested-member, two-owner, and two nested-owner fixtures. The remaining
  diagnostic member-cleanup run assertions now check only typed summary identity and helper metadata, and internal
  helper names use summary wording. Production-readiness output now reports promoted member cleanup as ready in the
  top-level proof/production fields and hides superseded old keyed production blocker and whole-element detail lines.
  Source-backed branch-derived indexes, switch-derived indexes, and approved choice payload bindings are now covered
  by ordinary production `run`, `--emit-llvm`, object/link/run, `--emit-object`, and `--build` paths. The approved
  choice-payload shape also has negative coverage for post-transfer reuse and missing owned-cleanup authorization. Scoped
  cleanup now keeps promoted runtime-index member cleanup as the single owner cleanup path for direct payload bindings,
  and nested choice-payload aggregate owners such as `holder.items[index + zero].box.item` now preserve the projected
  descriptor pointer while suppressing duplicate stored choice-payload cleanup. The nested shape also has negative
  coverage for post-transfer member reuse and missing owned-element cleanup authorization. Three-case owned-result
  switch, nested-switch, and mixed switch/if cleanup fixtures now run through the generic CLI production matrix across
  ordinary `run`, `--emit-llvm`, object/link/run, `--emit-object`, and `--build`. Ternary helper-call, named
  helper-call, named chained helper-call, and branch-consumer scratch cleanup owned-result fixtures now run through the
  same generic CLI production matrix. Branch-consumer direct, chained, alias, nested-alias, asymmetric-alias,
  helper-alias, local-chain, three-local-helper, distinct-local-name, and mixed-direct cleanup fixtures now run through
  that same production matrix. Returned aggregate-field stored choice-payload forwarding, branch-forwarding,
  nested-field, distinct nested-field, and multi-hop returned forwarding fixtures now run through that same production
  matrix. Owned-result branch-consumer nested-ternary, asymmetric-wrapper, mixed-wrapper, nested-wrapper-argument, and
  wrapper-result final-consumer cleanup fixtures now run through that same production matrix. The remaining nested
  helper-argument and asymmetric nested helper-argument branch-consumer cleanup fixtures now run through the same
  production matrix. A generic CLI coverage-gap audit found remaining positive `DynamicArray` cleanup fixtures outside
  the production CLI matrix; direct returned, alias-chain, helper-call, choice-payload, aggregate-field, nested-field,
  and branch-returned computed cleanup fixtures now run through the same production matrix. Branch-forwarded,
  branch-mixed-forwarded, and switch-forwarded returned aggregate-field and nested aggregate-field owned-computed
  cleanup fixtures now run through the same production matrix. Branch-mixed-forwarded, switch-forwarded, and
  switch-mixed-forwarded returned aggregate-field and nested aggregate-field final-if/final-switch cleanup fixtures now
  run through the same production matrix. Straight helper-forwarded returned nested aggregate-field final-if/final-
  switch cleanup fixtures now run through the same production matrix.
  Choice-payload switch/final-switch binding owned-computed cleanup fixtures now run through the same production
  matrix. Local final-if/final-switch cleanup fixtures, including consumed-owner variants, now run through the same
  production matrix. Owned-parameter branch/switch cleanup fixtures now run through the same production matrix.
  Owned-result direct, returned-local, and nested final-if/final-switch cleanup fixtures now run through the same
  production matrix. Owned-result direct nested-if/switch and mixed if-switch/switch-if branch cleanup fixtures now run
  through the same production matrix. Owned-result multi-nested-switch, if-two-switches, and switch-two-ifs cleanup
  fixtures now run through the same production matrix. Returned aggregate-field and nested aggregate-field
  final-if/final-switch cleanup fixtures now run through the same production matrix. Switch-returned base,
  aggregate-field, and nested aggregate-field computed/final-control cleanup fixtures now run through the same
  production matrix. Remaining owned-result helper cleanup fixtures now run through the same production matrix, and
  the positive `dynamic_array*cleanup_run.or` fixture audit now reports no remaining generic CLI production gaps. The
  enlarged generic CLI cleanup matrix is split into targeted CTest modes while preserving direct all-mode execution.
  Timing showed `core` and forwarded cleanup as the longest generic CLI modes, so forwarded cleanup is further split
  into returned-final, forwarded-computed, forwarded-final, and wrapper-final-consumer CTest modes. Runtime-indexed
  constructor/member cleanup coverage is also isolated from `core` into its own generic CLI CTest mode. Single-member
  runtime-index DynamicArray transfer now has the same production artifact coverage as the broader runtime-indexed
  member-cleanup family. Intentional DynamicArray safety-boundary rejects now run in a dedicated generic CLI mode
  instead of `core`.
  The remaining runtime-index option-literal audit found no additional helper cleanup that would improve staged-gate
  clarity.
- FFI lowering supports fixed explicit parameters and selected library links; general C binding discovery and dynamic
  ABI generation are still future work.
- Host linking is functional for the current POSIX path; cross-target, cross-platform, and configurable toolchain
  selection remain open.
- Diagnostics are useful. Runtime-index splice-conflict blockers now include the conflicting source lines,
  production-readiness blocker reports now include the primary source line text, and member-cleanup mutation-stage
  audit/readiness reports now include source-line plus source-text metadata. Final switch/if ownership reuse failures
  now report direct `use after move` diagnostics while retaining precise runtime-index owner paths. DynamicArray
  owned-element push cleanup-authorization diagnostics now include source owner and element type. Runtime-index
  member-cleanup plan, proof, sketch, target, emission gate, insertion, composition, CFG-slice, helper binding,
  production-readiness, function-rewrite, and production blocker diagnostics now include source-line and source-text
  metadata when the originating constructor move is known. Promotion blocker diagnostics now carry source-line/source-
  text metadata from the gate or matched readiness record across both readiness and raw audit report paths. Promotion
  checklist and seam reports now carry source-line/source-text metadata when the originating constructor move is known.
  Typed promotion gate and execution summary reports now carry the same source correlation. Other lowering and cleanup
  failures still need richer source-span correlation.

## Suggested Next Step

- Nested block-form switch arms inside a while loop now have compile-link-run and IR coverage for both `continue` and
  `break`. The selected arm branches to the enclosing loop condition or exit block without adding syntax or changing
  the ABI.
- While bodies now lower direct function returns through the established return path. Compile-link-run coverage proves
  both an early scalar return and ordinary loop completion, including the zero-iteration-capable exit path.
- Repeat bodies now use the same return-aware function statement policy. Runtime coverage proves conditional early
  return and normal condition-driven completion. Fully terminating repeat bodies remain coupled to loop-local
  `break`/`continue` flow classification and need a distinct function-return flow kind before CFG elision.
- For bodies now use the same return-aware function statement policy across sequence, fixed-array, and array-literal
  iteration. Compile-link-run coverage proves early scalar return and normal exhaustion for fixed arrays and literals.
- Unsafe block bodies now use the same return-aware function statement policy. Compile-link-run coverage proves
  conditional scalar return and ordinary fallthrough without changing unsafe context rules.
- Deferred cleanup registered inside an unsafe block already runs before a function return from that block. Runtime and
  IR coverage now prove the observable call and cleanup-before-return ordering.
- Deferred cleanup registered in a while body already runs once per entered iteration before a function return or the
  ordinary loop backedge. Runtime coverage proves early return and condition-driven exhaustion.
- Deferred cleanup registered in a repeat body already runs once per entered iteration before a function return or
  post-test condition evaluation. Runtime coverage proves early return and condition-driven completion.
- Deferred cleanup registered in a fixed-array for body already runs once per entered iteration before a function
  return or ordinary iteration continuation. Runtime coverage proves early return and full exhaustion.
- Deferred cleanup registered in a DynamicArray for body already follows the distinct runtime sequence loop. Runtime
  and IR coverage prove cleanup before early-return iterable deallocation and before ordinary iteration continuation.
- Deferred cleanup registered in an array-literal for body already runs through its compile-time-unrolled iteration
  blocks before an early function return or the next literal element. The fixed-array, dynamic-sequence, and
  array-literal defer-return paths now have independent runtime and IR proofs.
- Deferred cleanup registered in an if body already runs before an early function return and before ordinary branch
  merge. Runtime coverage also proves the condition-false path schedules no cleanup.
- Deferred cleanup registered in a block-form switch arm already runs before an arm-local function return and before
  ordinary arm merge. Runtime coverage also proves an unselected arm schedules no cleanup.
- Deferred cleanup registered in a guard failure scope already runs before its required early return. Runtime coverage
  also proves a successful guard bypasses the failure scope and schedules no cleanup.
- Deferred cleanup registered in a nested if scope inside a while loop already runs before `continue` reaches the loop
  condition. Runtime coverage proves other iterations do not schedule the nested cleanup.
- Deferred cleanup registered in a block-form switch arm inside a while loop already runs before `break` reaches the
  loop exit. Runtime coverage proves unselected arms do not schedule the nested cleanup.
- Deferred cleanup registered in a nested if scope inside a repeat loop already runs before `continue` reaches the
  post-test condition. Runtime coverage proves other iterations do not schedule the nested cleanup.
- Deferred cleanup before explicit for-loop `continue` is proven for both unique control-flow families: fixed arrays
  cover the unrolled planner shared with array literals, and DynamicArray covers the runtime index-advance block.
- Deferred cleanup before explicit for-loop `break` is proven for both unique control-flow families: fixed arrays cover
  the unrolled exit shared with array literals, and DynamicArray covers the runtime sequence exit.
- Deferred cleanup before explicit repeat-loop `break` is proven before the repeat exit. Distinct while, repeat, and for
  loop-control cleanup targets now have production runtime and IR coverage.
- Function-return termination is now distinct from loop-local and mixed termination in internal statement flow.
  All-return if and switch bodies propagate this proof through repeat lowering, which omits unreachable condition and
  exit blocks while preserving loop-control and recurrent backedge targets.
- A final repeat statement in a non-Unit function is accepted when lowering proves every mandatory first-iteration
  path returns a correctly typed value. No trailing expression is required; condition-reaching bodies are rejected.
- Audit final non-Unit unsafe blocks whose bodies explicitly return on every path, using the same function-return flow
  proof without treating unsafe blocks as implicit value expressions.
- Direct local `DynamicArray<T>` values now clean at non-value lexical block exit. Guard failure returns in while,
  repeat, and fixed-array for bodies clean nested locals before body locals and transfer result descriptors to callers.
- Next, audit the same guard-failure ownership paths in runtime DynamicArray iteration, whose indexed loop CFG and
  iterable cleanup path are distinct from fixed-array unrolling.
- Runtime DynamicArray iteration now passes that audit: direct body locals clean before indexed continuation, nested
  guard locals clean before body locals and the iterable on failure, and result ownership transfers to the caller.
- Next, extend lexical block cleanup beyond direct DynamicArray locals to loop-local records or choices containing
  owned DynamicArray descendants, while preserving their generated aggregate cleanup path.
- Loop-local records containing owned DynamicArray descendants now use generated aggregate cleanup at lexical scope
  exit and on early returns. Active owner registration preserves reverse lexical order across branch restoration.
- Next, extend the same explicit lexical lifetime model to local choice values with owned DynamicArray payloads while
  retaining tag-gated generated choice cleanup.
- Local choices with owned DynamicArray payloads now share explicit lexical lifetime tracking with records while
  retaining tag-gated payload cleanup and reverse lexical ordering.
- Local `Maybe<T>` values with owned DynamicArray payloads now share explicit lexical lifetime tracking with records
  and choices while retaining presence-gated payload cleanup and reverse lexical ordering.
- Local fixed arrays of records with owned DynamicArray descendants now share explicit lexical lifetime tracking while
  retaining their established per-element descendant descriptor cleanup representation.
- Nested fixed arrays now peel Array layers to the cleanup-bearing record leaf and group all descendant plans under the
  outer lexical owner.
- Fixed arrays whose immediate elements are choices now use per-element semantic authorization and generated
  tag-sensitive cleanup within the scoped fixed-array model.
- Fixed arrays whose immediate elements are `Maybe<T>` values now reuse storage-aware presence-gated cleanup within
  the scoped fixed-array model.
- Function return signatures now preserve owned DynamicArray descendants nested under `Maybe<T>` and fixed arrays;
  helper-returned `Array<Maybe<DynamicArray<T>>, N>` values transfer into caller-owned lexical cleanup.
- Nested fixed-array layers now recursively reach owned choice and `Maybe<T>` leaves while preserving tag- and
  presence-gated cleanup.
- Next, audit recurrent fixed-array parameters whose nested leaves are choices or `Maybe<T>` values, preserving
  replacement cleanup and ownership transfer without syntax or ABI changes.
- Recurrent fixed-array parameters with nested choice or `Maybe<T>` leaves now preserve replacement cleanup,
  subarray ownership transfer, whole-parameter forwarding, and terminal cleanup.
- Next, audit recurrent nested fixed arrays whose leaves are cleanup-bearing records, extending the established
  immediate-record path without weakening ownership-transfer suppression.
- Recurrent nested fixed arrays with cleanup-bearing record leaves now preserve terminal cleanup, replacement cleanup,
  leaf and row ownership transfer, and whole-parameter forwarding.
- Next, audit partial owned-field transfer inside recurrent nested fixed-array record leaves, proving recursive field
  zeroing composes with the nested array walker.
- Partial owned-field transfer inside recurrent nested fixed-array record leaves already composes with the nested array
  walker, preserving moved-field zeroing, sibling cleanup, aggregate transfer suppression, and terminal cleanup.
- Next, audit partial transfer within a nested owned record field of a recurrent nested fixed-array leaf, exercising
  recursive field-zeroing depth.
- Partial transfer within a nested owned record field already composes with recurrent nested fixed-array cleanup,
  preserving recursive field zeroing, dependency-ordered cleanup, aggregate transfer suppression, and terminal cleanup.
- Next, refresh the implementation gap audit against the grammar and tour and select a bounded non-array lowering gap.
- Guaranteed scalar tail returns now have combined cleanup coverage: arguments evaluate first, abandoned thread and
  task handles are destroyed next, deferred cleanup follows, and `musttail` remains adjacent to `ret`.
- Next, audit automatic owned aggregate cleanup before a guaranteed scalar tail call without returning to the
  saturated DynamicArray recurrence matrix.
- Automatic owned record cleanup now has guaranteed scalar tail-call coverage. Tail arguments evaluate before one
  generated record cleanup and record clearing, followed by adjacent `musttail` and `ret`.
- Next, audit a tag-sensitive owned choice or presence-sensitive `Maybe<T>` cleanup before a guaranteed scalar tail
  call, reusing the same cleanup ordering without expanding source syntax.
- Tag-sensitive direct choice cleanup now has guaranteed scalar tail-call coverage for both active and empty variants.
  Tail arguments evaluate before the cleanup branch, whose merge leads directly to adjacent `musttail` and `ret`.
- Next, audit presence-sensitive `Maybe<DynamicArray<T>>` cleanup before a guaranteed scalar tail call.
- Presence-sensitive direct `Maybe<DynamicArray<T>>` cleanup now has guaranteed scalar tail-call coverage for both
  present and empty values. Tail arguments evaluate before the cleanup branch, whose merge leads directly to adjacent
  `musttail` and `ret`.
- Next, audit reverse lexical ordering across multiple automatic owned locals before one guaranteed scalar tail call.
- Function-top-level record, choice, and `Maybe<T>` owners now unwind from one reverse-lexical active-owner stack
  before guaranteed scalar tail calls. Category fallback passes skip consumed owners, preventing duplicate cleanup.
- Next, audit reverse lexical ordering when direct `DynamicArray<T>` locals are interleaved with owned aggregates.
- Function-top-level direct `DynamicArray<T>` locals now share the active-owner stack with aggregates. Interleaved
  arrays and records unwind in reverse lexical order after nested scope cleanup and before guaranteed scalar tail calls.
- Next, audit interleaved direct arrays and owned aggregates at nested lexical scope exits and early returns.
- Nested direct arrays and cleanup-bearing records already unwind in reverse lexical order before early returns and
  ordinary loop backedges. Compile-link-run and IR coverage required no compiler change.
- Next, audit nested interleaving with tag-sensitive choices and presence-sensitive `Maybe<T>` aggregates.
- Nested choice and `Maybe<T>` cleanup gates already compose with interleaved direct arrays before early returns and
  ordinary loop backedges, for both active and empty payloads. No compiler change was required.
- Next, refresh the grammar/tour implementation gap and select a bounded non-cleanup lowering slice.
- The 2026-12-14 grammar/tour refresh found no syntax divergence. Fixed non-generic C exports were the selected bounded
  gap and now emit default or aliased external symbols through the production object/link/run path.
- Next, validate direct host calls into a non-entry exported scalar symbol from a separate object.
- Separately compiled C++ host code now links and calls default-name and explicitly aliased scalar exports from an
  Orison object. No compiler change was required.
- Next, validate signed, unsigned, width-specific, and floating-point scalar exports through the same host boundary.
- The host export matrix now passes for signed and unsigned fixed-width integers through 128 bits, `IntSize`,
  `UIntSize`, `Float32`, and `Float64`. Lowering gained the previously missing LLVM `i128` mapping.
- Next, validate the remaining non-numeric scalar export boundary: `Bool`, `Byte`, `Char`, `Address`, `Pointer<T>`, and
  `Unit` where each host ABI representation is defined.
- The host export boundary now passes for `Bool`, `Byte`, `Address`, `Pointer<T>`, and `Unit`. `Char` remains blocked
  pending an approved width and C ABI representation.
- Next, validate pointer parameters through an unsafe exported read/write function while leaving `Char` blocked.
- Unsafe pointer exports now parse, lower, link, read, and mutate caller-owned scalar storage through the C boundary.
- Next, audit fixed C exports that use source aliases for supported scalar and pointer parameter types.
- Fixed C exports already map chained local scalar and pointer aliases to their supported host representations.
- Next, validate fixed C exports whose supported scalar and pointer aliases arrive through package interfaces.
- Fixed C exports already map renamed package-interface scalar and pointer aliases to supported host representations.
- Aggregate C export classification remains design-gated; next, refresh the broader gap audit and choose a bounded
  non-aggregate lowering slice.
- The 2026-12-15 refresh found no syntax divergence and selected scalar control flow inside fixed C exports.
- Fixed C exports already compose final scalar `if` and value-pattern `switch` lowering through all host-tested arms.
- Next, audit guard-driven early returns inside fixed scalar C exports.
- Fixed scalar C exports already compose guard failure early returns and successful final values through the host ABI.
- Next, audit bounded scalar loop control inside fixed C exports.
- Fixed scalar C exports already compose finite `while` loops, `continue`, and `break` through the host ABI.
- Next, audit fixed scalar `repeat` loop control inside C exports.
- Fixed scalar C exports already compose finite `repeat` loops, `continue`, and `break` through the host ABI.
- Next, audit fixed-array `for` iteration inside scalar C exports.
- Scalar C exports already compose inline fixed-array `for` iteration, `continue`, and `break` without widening the
  foreign ABI surface.
- Next, audit early returns from fixed-array `for` iteration inside scalar C exports.
- Scalar C exports already compose early returns from inline fixed-array `for` iteration and exhausted-loop fallback.
- Next, audit helper-returned fixed-array iteration inside scalar C exports.
- Scalar C exports already compose helper-returned fixed-array construction, calls, and iteration without widening the
  foreign ABI surface.
- Next, refresh the C-export body gap audit and select the next bounded non-aggregate composition boundary.
- The refreshed audit confirms scalar control flow, pointer access, aliases, and internal fixed-array composition.
  Aggregate foreign ABI classification, generic exports, `Char`, and concurrency remain broader or design-gated gaps.
- Unsafe scalar C exports already compose deferred pointer writes with explicit and implicit function returns.
- Next, audit local record construction and field projection inside scalar C exports without exposing record ABI.
- Scalar C exports already compose local record construction and field projection without exposing record ABI.
- Next, audit local choice construction and value switching inside scalar C exports without exposing choice ABI.
- Scalar C exports already compose local choice construction and constructor-pattern switching without exposing choice
  ABI.
- Next, audit local fixed-array indexing inside scalar C exports without exposing array ABI.
- Scalar C exports now compose bounds-checked local fixed-array indexing without exposing array ABI.
- Next, audit helper-returned record projection inside scalar C exports without exposing record ABI.
- Scalar C exports already compose helper-returned record projection without exposing record ABI.
- Next, audit helper-returned choice switching inside scalar C exports without exposing choice ABI.
- Scalar C exports already compose helper-returned choice switching without exposing choice ABI.
- Next, audit runtime indexing of helper-returned fixed arrays inside scalar C exports without exposing array ABI.
- Scalar C exports already compose runtime indexing of helper-returned fixed arrays without exposing array ABI.
- Next, refresh the broader lowering gap analysis and select a bounded implementation outside the now-covered scalar
  C-export composition matrix.
- The broader 2026-12-15 audit found no protected-language divergence. Large remaining gaps are design-gated or
  infrastructure-scale; helper-call `Bool` conditions in `while` and `repeat` are the selected bounded lowering proof.
- Helper-call `Bool` conditions already lower in both loop forms. Runtime and IR coverage now pin zero-entry `while`,
  mandatory-entry `repeat`, helper invocation in each condition block, and condition-result branching.
- Short-circuit helper-call conditions also lower in both loop forms. Their nested logical CFGs merge into the enclosing
  loop condition without losing the correct pre-test or post-test backedge.
- Negated helper-call conditions also lower in `repeat`, matching the tour's polling-loop shape and preserving mandatory
  first entry plus condition-driven repetition.
- The refreshed non-loop audit selected direct final scalar thread joins. Existing expression and runtime emitters
  contain the required operations and generated-source IR coverage; checked-in end-to-end runtime proof was absent.
- A checked-in direct-return fixture now proves the complete scalar join path through production compile, link, and
  execution while retaining the existing finite concurrency runtime ABI.
- A transferable named record now crosses the same direct-return path. The runtime remains untyped while compiler-owned
  `%record.Pair` storage and the ordinary aggregate function ABI preserve both fields.
- A transferable `{ i32, i32 }` choice now crosses the path for payload variants with tags `0` and `1`; caller-side
  switching reconstructs both payloads after the ordinary function return.
- A transferable `[2 x i32]` fixed array now crosses the same direct-return path; caller-side indexed reads preserve
  both elements after the ordinary aggregate return.
- A scalar task result now crosses a direct final `await` in an async helper. The helper synchronizes and destroys the
  task handle before returning the loaded value through the current ordinary function ABI.
- A `%record.Pair` task result now crosses the same async-helper boundary; both fields remain intact through typed
  storage, direct final `await`, ordinary aggregate return, and caller projection.
- A `{ i32, i32 }` choice task result now crosses the async-helper boundary with tags `0` and `1`; caller-side
  switching reconstructs both payloads after each ordinary aggregate return.
- A `[2 x i32]` task result now crosses the async-helper boundary; caller-side indexed reads preserve both elements
  after the ordinary aggregate return.
