# Frontend Parity Audit

- 2026-11-26: Final-control no-op ownership reconciliation now accepts in-range constant fixed-array indices along
  aggregate paths. Owned call arguments such as `holder.items[0]` are recorded canonically as
  `holder.items.element0`, resolved through record and fixed-array metadata, and reconciled only when the terminal type
  is recursively trivial to finalize. Final `if` and final `switch` pass all-outcome compile-link-run coverage and
  reject post-merge reuse. Runtime-index owners remain bracketed and retain ownership-mismatch diagnostics. No syntax
  or ABI changed.
- 2026-11-26: Final-control no-op ownership reconciliation now accepts arbitrary-depth named record paths. Path
  parsing collects every field segment, record metadata resolves the complete path, and the terminal type must remain
  recursively trivial to finalize. Direct and compile-link-run coverage exercise `deep.nested.box.payload` through
  final `if` and final `switch`, including every runtime outcome and post-merge reuse rejection. Indexed, unknown,
  choice, DynamicArray, and cleanup-bearing paths retain their diagnostics. No syntax or ABI changed.
- 2026-11-26: Final `switch` no-op ownership reconciliation now matches final `if` for one-level and one nested named
  record path. Both runtime outcomes pass compile-link-run coverage for `box.payload` and `nested.box.payload`; merged
  paths remain consumed and post-merge reuse remains invalid. Deeper, indexed, unknown, choice, DynamicArray, and
  cleanup-bearing paths retain their diagnostics. No syntax or ABI changed.
- 2026-11-26: Final `if` no-op ownership reconciliation now accepts one nested named record path, such as
  `nested.box.payload`, when the terminal source type is recursively trivial to finalize. The path resolver is capped
  at two field segments for this slice. Both runtime outcomes pass compile-link-run coverage; final switches, indexed
  paths, choices, DynamicArrays, unknown types, and cleanup-bearing descendants retain their diagnostics. No syntax or
  ABI changed.
- 2026-11-25: Final `if` ownership joins now reconcile a one-level record field when its resolved source type is
  recursively trivial to finalize. The retaining arm requires no emitted cleanup, both arm states merge as consumed,
  and post-merge reuse remains rejected. Final switches, nested member paths, DynamicArrays, choices, and unknown
  source types retain their existing safety diagnostics. Compile-link-run coverage executes both outcomes without
  syntax or ABI changes.
- 2026-11-19: Concurrency plans and bindings now preserve each semantic result source type. Lowering source-type
  queries recover that type through `await`, so comparison, direct-call argument, and ternary-arm compositions infer
  unannotated local types. Focused planner, emitter, and verifier-backed lowering coverage passes without syntax or
  runtime ABI changes.
- 2026-11-19: Scalar `await` lowering now composes through comparisons, direct function-call arguments, and ternary
  arms. Ternary lowering snapshots task-handle state per arm and merges each branch-dependent handle as live-or-null,
  preserving automatic cleanup of the unselected task. Verifier-backed coverage passes without source syntax or
  runtime ABI changes.
- 2026-11-19: `await` now retains its task result type inside larger semantic expressions. A nested outer task can
  combine a thunk-local scalar with `await inner`; lowering emits the inner await, typed load, handle destruction, and
  scalar arithmetic before storing the outer result. Semantic and verifier-backed lowering coverage pass without
  source syntax or runtime ABI changes.
- 2026-11-19: Paired normal-options nested-task coverage now proves both cleanup thunks retain boundary-local candidate
  metadata while readiness reports two blocked plans. No concrete `Payload` cleanup definition or call is emitted, and
  the metadata-only module passes LLVM verification. No source syntax or runtime ABI changed.
- 2026-11-19: The complete explicitly authorized nested-task cleanup module now passes LLVM parsing and verification.
  IR coverage pins the outer spawn to the outer cleanup thunk and the inner spawn to the cleanup thunk derived from the
  generated outer thunk identity. Normal cleanup emission, source syntax, and the runtime ABI remain unchanged.
- 2026-11-19: Nested task cleanup thunks now have source-backed IR proof under explicit semantic test authorization.
  The outer two-field environment emits field 0 and field 1 cleanup addresses and calls; the inner one-field
  environment emits only field 0. Both thunks call the same concrete `Payload` cleanup definition. Normal cleanup
  emission, source syntax, and the runtime ABI remain unchanged.
- 2026-11-19: Non-empty concurrency cleanup plans now require semantic owned-cleanup authorization. Nested readiness
  coverage proves an emitted declaration alone remains blocked, while one matching type-level authorization plus that
  declaration authorizes both boundary-local plans without losing their generated cleanup symbols. Cleanup call
  emission remains behind the existing explicit authorization options; no source syntax or runtime ABI changed.
- 2026-11-19: Nested concurrency cleanup planning now derives inner cleanup symbols from the generated enclosing thunk
  and resets ordinals per thunk scope. Source-backed coverage proves outer and inner owned aggregate capture candidates
  remain isolated with boundary-local field indexes. Cleanup call emission remains disabled.
- 2026-11-19: Distinct-layout scalar-payload `Result` values now have semantic, IR, link, and runtime proof across two
  nested task or thread boundaries. Both result buffers retain `{ i32, [4 x i8] }` and 8-byte sizing. Task execution
  reconstructs `UInt32`; thread execution reconstructs `Bool`. No compiler behavior, source syntax, or runtime ABI changed.
- 2026-11-19: Scalar-payload `Result` values now have semantic, IR, link, and runtime proof across two nested task or
  thread boundaries. Both result buffers retain `{ i32, i32 }` and 8-byte sizing, and the enclosing thunk forwards the
  synchronized tag and payload together. No compiler behavior, source syntax, or runtime ABI changed.
- 2026-11-19: Named `Pair` record results now have semantic, IR, link, and runtime proof across two nested task or
  thread boundaries. Both result buffers retain `%record.Pair` and 8-byte sizing, and the enclosing thunk forwards the
  synchronized nominal aggregate into its own result storage. No compiler behavior, source syntax, or runtime ABI changed.
- 2026-11-19: Fixed `Array<UInt32, 2>` results now have semantic, IR, link, and runtime proof across two nested task or
  thread boundaries. Both result buffers retain `[2 x i32]` and 8-byte sizing, and the enclosing thunk forwards the
  synchronized typed value into its own result storage. No compiler behavior, source syntax, or runtime ABI changed.
- 2026-11-18: Mixed scalar task/thread nesting now has semantic, IR, link, and runtime proof in both directions.
  Generated modules compose both runtime symbol families and nested thunk identities. Capture validation checks every
  crossed boundary, so `Shareable`-only values remain rejected when a thread boundary is present. No compiler behavior,
  source syntax, or runtime ABI changed.
- 2026-11-18: Nested task/thread local-only capture now has semantic, IR, link, and runtime proof. An outer thunk
  computes its local binding and stores it only in the inner environment; the outer environment retains only its
  function-scope capture. No compiler behavior, source syntax, or runtime ABI changed.
- 2026-11-18: Nested scalar task and thread bindings now lower through transitive immutable capture environments.
  Semantic analysis records every crossed concurrency boundary, result summaries preserve nested payload types, and
  lowering propagates inner entry/cleanup definitions plus generated symbols into the module. Checked-in task/thread
  programs pin both thunk layers, synchronization, link, and runtime behavior. No source syntax or runtime ABI changed.
- 2026-11-18: Task and thread entry thunks now lower straight-line `let`, `var`, assignment, and call statements before
  their final value expression. Semantic expression summaries recover final local result types during planning. Checked-in
  task/thread programs pin emitted local storage, mutation, calls, result transfer, link, and runtime behavior. Nested
  concurrency prefixes remain explicitly rejected. No source syntax or runtime ABI changed.
- 2026-11-18: Concurrency capture metadata now records the owning task/thread expression line. Environment and cleanup
  planning match that exact identity, so nested same-kind captures no longer enter an outer plan through inclusive line
  ranges. Semantic and planner regressions cover nested origin restoration and owned-capture isolation. No source syntax
  or runtime ABI changed.
- 2026-11-18: Repeated references to one outer binding in task and thread bodies now lower to one capture environment
  field. Semantic occurrence records remain intact, while environment storage, thunk loading, and owned-capture cleanup
  planning deduplicate by binding name in first-use order. Focused planner, example, driver, link, and runtime coverage
  passes without source syntax or runtime ABI changes.
- 2026-11-16: Choice results carrying named `Pair` records now have task and thread compile-link-run coverage. Both
  paths preserve `%record.Pair` through `{ i32, [8 x i8] }`, use 12-byte result storage, and reconstruct typed record
  bindings for switch-case field reads. No source syntax, production lowering, or runtime ABI changed.
- 2026-11-16: Choice results carrying `Array<UInt32, 2>` now have task and thread compile-link-run coverage. Both paths
  preserve the tag plus 8-byte aggregate payload in `{ i32, [8 x i8] }`, use 12-byte result storage, and reconstruct
  typed array bindings for indexed switch-case reads. No source syntax, production lowering, or runtime ABI changed.
- 2026-11-16: `Batch` records containing `Array<UInt32, 2>` plus a scalar now have task and thread compile-link-run
  coverage. Both paths preserve `%record.Batch = type { [2 x i32], i32 }`, 12-byte result sizing, nested construction,
  array-field indexing, and scalar-field reads. No source syntax, production lowering, or runtime ABI changed.
- 2026-11-16: Fixed `Array<Pair, 2>` values now have task and thread compile-link-run coverage. Both paths preserve
  `%record.Pair` elements inside `[2 x %record.Pair]`, 16-byte result sizing, recursive construction, and indexed field
  reads after synchronization. No source syntax, production lowering, or runtime ABI changed.
- 2026-11-16: Nested `Array<Array<UInt32, 2>, 2>` values now have task and thread compile-link-run coverage. Both
  paths preserve recursive `[2 x [2 x i32]]` construction, 16-byte result sizing, typed synchronization loads, and
  two-level indexed reads. No source syntax, production lowering, or runtime ABI changed.
- 2026-11-16: Fixed `Array<UInt32, 2>` values now have task and thread compile-link-run coverage. Both paths
  allocate 8-byte compiler-owned result storage, transfer the inline `[2 x i32]` value through the existing runtime
  ABI, and preserve indexed reads after synchronization. No source syntax, production lowering, or runtime ABI changed.
- 2026-11-16: Distinct-layout scalar choice payloads now have task and thread compile-link-run coverage. A tag-1
  `UInt32` task result and tag-0 `Bool` thread result each cross compiler-owned `{ i32, [4 x i8] }` storage and are
  reconstructed after synchronization. No source syntax, production lowering, or runtime ABI changed.
- 2026-11-16: Unique payload-compatible choice constructors now retain source identity during lowering without an
  enclosing type annotation. Scalar-payload choices cross task and thread result storage with their nonzero tag and
  captured `UInt32` payload intact; compile-link-run coverage passes. No source syntax or runtime ABI changed.
- 2026-11-14: Concrete generic records and choices now compose with tag-only `Maybe<Unit>`. Generic record fields use
  `i1` storage, generic choice constructors preserve substituted payload source context, and payload switches recover
  `Maybe<Unit>` semantics. A negative regression rejects `Bool` assignment to the generic record field. No source
  syntax changed.
- 2026-11-14: Imported aliases of `Maybe<Unit>` now resolve through switch planning and package-directed generic
  specialization. Explicit specialization artifacts and automatic build-plan discovery emit matching package-qualified
  `i1` producer-consumer symbols, link separately emitted objects, and execute successfully. No source syntax changed.
- 2026-11-14: Tag-only `Maybe<Unit>` constants now lower `Empty` and `Some(unit)` to storage-free `i1` values. Public
  constants and functions preserve that ABI through version-1 package-interface serialization, import aliases,
  separate object emission, linking, and execution. Producer-private constant dependencies expand before export. No
  source syntax changed.
- 2026-11-14: Tag-only `Maybe<Unit>` now has production compile-link-run coverage through ternary, final `if`, and
  final `switch` value merges plus statement-level `if` and `switch` assignment. Mixed `Bool` arms are rejected for all
  three value forms despite the shared `i1` representation. No source syntax changed.
- 2026-11-14: Record fields and fixed arrays now have production compile-link-run coverage for tag-only `Maybe<Unit>`.
  Construction, field projection and assignment, indexed projection and assignment, and nested switches retain source
  identity over `i1` storage. Negative CLI regressions reject `Bool` field and element assignments. No syntax changed.
- 2026-11-14: Mutable `Maybe<Unit>` locals now have production compile-link-run coverage for annotated and inferred
  bindings, constructor and null-safe-call assignment, `Empty` reassignment, loads, returns, and downstream switches.
  A negative CLI regression rejects assigning `Bool` to the shared `i1` representation. No source syntax changed.
- 2026-11-14: Final switches now consume tag-only `Maybe<Unit>` values, including direct null-safe `Unit` method-call
  results. Source-aware planning maps `Some(payload)` and `Empty` to `true` and `false`; the bound `Unit` payload uses
  no LLVM storage. Planning and production compile-link-run coverage pass. No source syntax changed.
- 2026-11-14: Null-safe `Unit` method calls now materialize value-level `Maybe<Unit>` results. The empty path yields
  `false`, the present path invokes the void method and yields `true`, and `phi i1` merges the result for direct returns
  and typed immutable bindings. Production LLVM emission and compile-link-run coverage pass. No source syntax changed.
- 2026-11-14: Value-level `Maybe<Unit>` now has a tag-only LLVM `i1` ABI. Source-aware type mapping and constructor
  lowering emit `Empty` as `false` and `Some(unit)` as `true`; bare LLVM `i1` inference remains `Bool`. Focused ABI,
  type-query, and CLI LLVM-emission coverage passes. No source syntax changed.
- 2026-09-11: Nested final-control forwarded-parameter alias handoffs now have reassignment rejection coverage.
  Source-query coverage rejects both nested orderings as unsupported handoff shapes, and Array CLI smoke coverage
  verifies use-after-move diagnostics.
- 2026-09-11: Nested final-control forwarded-parameter alias handoffs now have negative ternary alternate owner-read
  coverage. Source-query coverage rejects the unsupported handoff shape, and Array CLI smoke coverage verifies
  use-after-move diagnostics for both nested `if`/`switch` orderings.
- 2026-09-11: Forwarded-parameter DynamicArray computed cleanup now includes nested final-control alias positives for
  final `if` plus nested `switch` and final `switch` plus nested `if`. Source-query coverage verifies same-owner
  handoff proof, and Array CLI smoke coverage verifies `run`, `--emit-llvm`, `--emit-object`, and `--build`.
- 2026-09-11: Forwarded-parameter DynamicArray computed cleanup now includes mirrored owner-mismatch coverage for final
  `switch` with nested final `if`. Source-query coverage verifies ownership-join blocking, and Array CLI smoke coverage
  verifies the ownership diagnostic across `run`, `--emit-llvm`, `--emit-object`, and `--build`.
- 2026-09-11: Computed DynamicArray owner-mismatch diagnostics now include a short branch-owner summary ahead of the
  detailed audit chain. Existing detailed proof reports remain intact for parity checks.
- 2026-09-11: Computed DynamicArray unsupported-shape diagnostics now include a short source-oriented summary ahead of
  the detailed audit chain. Existing unsupported-shape proof reports remain intact for parity checks.
- 2026-09-11: Computed DynamicArray same-owner cleanup-proof failures now include a short source-oriented summary ahead
  of the detailed audit chain, and owned-element cleanup-authorization failures append a short source-oriented summary.
- 2026-09-11: DynamicArray readiness smoke helpers, lowerer helper functions, and local report variables now use
  owned-cleanup wording internally. Existing `.drop.*` IR labels, drop-readiness report helper APIs, report text, CLI
  flags, and fixture names remain compatibility surfaces.
- 2026-09-10: Runtime-index member cleanup helper-binding typed state now uses owned-cleanup binding names internally.
  Existing `helper-drop-bindings`, `member-helper-drop-bindings`, and `drop-definitions` report text remains
  compatibility output.
- 2026-09-10: DynamicArray cleanup capability and readiness pair fields now use owned-cleanup pair names internally.
  Existing `element-drop-pairs` and `missing-element-drop-pairs` report text remains compatibility output.
- 2026-09-10: DynamicArray element cleanup walk helpers, test-only render options, test-only result vectors, and
  element cleanup symbol helpers now use owned-cleanup wording internally. Existing `.drop.*` IR labels and report
  text remains compatibility output.
- 2026-09-10: DynamicArray bound-parameter cleanup proof fields and element cleanup invariant fields now use
  owned-cleanup wording internally. Existing `drop-proof` report text remains compatibility output.
- 2026-08-31: Scalar computed `DynamicArray<UInt32>` owner-mismatch fixtures now pin the same ownership-join
  diagnostic across ordinary `run`, `--emit-llvm`, `--emit-object`, and `--build`.
- 2026-08-31: Branch-returned and switch-returned computed `DynamicArray<Payload>` owner-mismatch fixtures now pin the
  same ownership-join diagnostic across ordinary `run`, `--emit-llvm`, `--emit-object`, and `--build`.
- 2026-08-31: Simple scalar and owned-element computed `DynamicArray<T>` examples now have explicit example-smoke IR
  shape assertions for loop emission, cleanup handoff, Drop walks, deallocation, and descriptor zeroing.
- 2026-08-31: Simple scalar and owned-element computed `DynamicArray<T>` examples now participate in backend object
  emission coverage alongside the nested computed examples.
- 2026-08-31: Void-returning null-safe member calls used as statements now lower by branching on the receiver
  `Maybe<T>` tag, calling the member only for the present payload, and merging without materializing `Maybe<Unit>`.
- 2026-08-31: Generic CLI DynamicArray safety-boundary coverage is isolated into its own CTest mode, keeping intended
  owned-read, owned-projection, aggregate-projection, and missing-Drop rejects separate from `core`.
- 2026-08-31: Runtime-index DynamicArray single-member transfer production coverage now runs in the runtime-indexed
  generic CLI mode across `--emit-llvm`, object/link/run, `--emit-object`, and `--build`.
- 2026-08-31: Runtime-index DynamicArray single-member transfer summary coverage now pins typed-gate readiness,
  production enablement, helper target, and zero sibling bindings in the generic CLI runtime-indexed mode.
- 2026-08-31: Runtime-index DynamicArray single-member transfer `--emit-llvm` coverage now pins the ordered IR shape:
  computed index, moved-member load, cleanup entry, moved-slot helper call, full sibling-element Drop, deallocation,
  and descriptor zeroing.
- 2026-08-31: Runtime-index DynamicArray two-owner transfer `--emit-llvm` coverage now pins ordered cleanup for both
  owners and the left-cleanup-to-right-cleanup handoff.
- 2026-08-31: Runtime-index DynamicArray two nested-owner transfer `--emit-llvm` coverage now pins ordered cleanup for
  both `Wrap.except.box.item` owners, including sibling Drop calls and chained descriptor finalization.
- 2026-08-31: Runtime-index member cleanup multi-owner IR checks now pin one helper definition with two owner-specific
  helper calls, preserving helper reuse across same-shape cleanup sites.
- 2026-08-31: Runtime-index branch and switch computed-member transfer `--emit-llvm` coverage now pins moved-slot
  helper calls, full element Drop, deallocation, and descriptor zeroing after the cleanup branch.
- 2026-08-31: Runtime-index branch/switch computed-member cleanup IR checks now pin one helper definition and one
  owner-specific helper call for each single-owner shape.
- 2026-08-31: Runtime-index choice-payload computed-member transfer `--emit-llvm` coverage now pins full element Drop
  and descriptor zeroing for both direct payload and nested aggregate-owner cleanup.
- 2026-08-31: Runtime-index choice-payload member cleanup IR checks now pin packet choice cleanup handoff before the
  promoted member cleanup loop while keeping old payload descriptor cleanup suppressed.
- 2026-08-31: Older runtime-index DynamicArray sibling-preserving cleanup now finalizes descriptor-backed owners after
  deallocation; direct and computed sibling CLI IR checks pin the zeroing.
- 2026-08-31: Runtime-index constructor-move IR-shape reports now distinguish inline element zeroing from
  descriptor-owner zeroing with an explicit `descriptor-zero-store` field.
- 2026-08-31: Runtime-index descriptor cleanup production readiness now treats missing descriptor-owner zeroing as an
  IR-shape blocker, with synthetic fault coverage for the finalization tail.
- 2026-08-31: Runtime-index DynamicArray sibling-path fixtures now have ordinary production coverage across `run`,
  `--emit-llvm`, object/link/run, `--emit-object`, and `--build`.
- 2026-08-31: Runtime-index member cleanup negative fixtures now assert matching production diagnostics across `run`,
  `--emit-llvm`, `--emit-object`, and `--build` for reuse and missing-Drop boundaries.
- 2026-08-31: Runtime-index direct computed-index member reuse rejection now uses the same production diagnostic
  matrix as sibling and nested reuse rejects.
- 2026-09-09: Runtime-index sibling-member cleanup now has compiler-derived helper-binding coverage for direct and
  nested sibling fields without user-authored `Drop` syntax in positive run fixtures.
- 2026-09-10: Runtime-index choice-payload computed-member boundary fixtures now avoid user-authored `Drop` syntax.
  Generic CLI smoke coverage pins direct and nested compiler-derived cleanup success plus post-move reuse diagnostics.
- 2026-09-10: The last checked-in `.or` cleanup fixtures now avoid user-authored `Drop` syntax. Examples and generic
  CLI smoke coverage pin compiler-derived owned parameter, runtime-indexed nested, and runtime-indexed choice-payload
  cleanup emission.
- 2026-09-10: Lowering generated-cleanup internals now use owned-cleanup naming for definition symbols, local cleanup
  emitters, prelude suppression, and fixed-array cleanup temporaries.
- 2026-09-10: Semantic authorization gates now use semantic-owned-cleanup naming for options, readiness blockers, and
  reports. Source-derived implementation collector names remain historical until user-defined finalization syntax is
  decided.
- 2026-09-10: Semantic cleanup implementation collectors now use semantic-candidate naming internally. Remaining source
  terminology in this area is source-location, source-type, or source-correlation metadata, not user-facing cleanup
  syntax.
- 2026-09-10: Pipeline-owned semantic cleanup state now uses `SemanticOwnedCleanup*` naming internally. Existing
  `semantic-drop` report helpers, CLI flags, and test target names remain compatibility surfaces.
- 2026-09-10: Semantic module owned-cleanup obligations now use `SemanticOwnedCleanupObligation*` names internally.
  Existing rendered `drop obligation` text remains compatibility output.
- 2026-09-10: Semantic cleanup report orchestration now uses owned-cleanup source filenames and helper names
  internally. CLI flags, rendered report text, and drop-readiness source-correlation naming remain compatibility
  surfaces.
- 2026-09-10: Concurrency cleanup plan fields now use owned-cleanup names for cleanup candidates and embedded cleanup
  state. Report text, CLI flags, test target names, and generated IR labels remain compatibility surfaces.
- 2026-09-10: Concurrency cleanup call-emission eligibility now uses owned-cleanup typed-state names internally while
  rendered drop-call report text remains compatibility output.
- 2026-09-10: Concurrency cleanup candidate symbol fields now use owned-cleanup names internally. Runtime-index sibling
  cleanup symbol fields remain compatibility-sensitive until report and IR-shape seams move together.
- 2026-09-10: Runtime-index cleanup IR-plan callee state now uses owned-cleanup naming internally while rendered
  `drop-callee` and drop-call IR-shape text remains compatibility output.
- 2026-09-10: Runtime-index member sibling cleanup fields now use owned-cleanup symbol and definition-readiness names
  internally. Helper-binding readiness now uses owned-cleanup wording; helper-binding type names and report text remain
  compatibility seams.
- 2026-08-30: Statement-emitter smoke coverage now directly pins non-void null-safe member calls used as statements,
  preserving the accepted discard-result lowering path.
- 2026-08-30: Array CLI run smoke coverage now has targeted CTest modes for examples, core computed arrays, returned
  cleanup, forwarding, and final-control cleanup. Direct execution without a mode still runs the full matrix.
- 2026-08-29: Ordinary production `--emit-llvm` smoke coverage now pins runtime-index member cleanup for the
  source-backed nested-member and two-owner fixtures. The checks assert generated member-cleanup helpers, sibling
  cleanup calls, descriptor deallocation, and absence of blocked member-cleanup diagnostics outside the diagnostic run
  seam.
- 2026-08-29: Ordinary production object/link/run smoke coverage now covers the source-backed nested-member, two-owner,
  and two nested-owner runtime-index member-cleanup fixtures after normal `--emit-llvm`. The diagnostic member-cleanup
  run command remains only for typed promotion and execution-summary audit coverage.
- 2026-08-29: Ordinary production `--emit-object` and `--build` smoke coverage now covers the same source-backed
  runtime-index member-cleanup fixtures, including nested-member, two-owner, and two nested-owner cleanup paths.
- 2026-08-29: Diagnostic member-cleanup run assertions now check only typed promotion summary identity, execution
  summary identity, helper target, and sibling-binding counts. Production behavior stays pinned on ordinary CLI paths.
- 2026-08-29: Runtime-index member-cleanup diagnostic helper names now use summary wording in driver and smoke code.
  Historical test-only command text remains only as the explicit diagnostic CLI flag.
- 2026-08-29: Production pipeline defaults now explicitly enable DynamicArray descriptor cleanup planning, so the
  production option builder no longer depends on fixture-named cleanup derivation for descriptor cleanup proof.
- 2026-08-29: Abstract generic `DynamicArray<T>` descriptor summaries now stay as readiness metadata when cleanup
  cannot be planned before concrete instantiation. Generic DynamicArray calls can still lower through concrete uses.
- 2026-08-29: Concrete generic `DynamicArray<Payload>` owned-parameter cleanup can now seed bound parameter cleanup
  from generated and direct source Drop definition symbols. Function emission resolves abstract descriptor parameter
  types from specialization suffixes, and bound-parameter cleanup planning accepts the concrete Drop-symbol proof when
  no concrete parameter summary exists. This restores callee cleanup for monomorphized owned-parameter bodies.
- 2026-08-29: Returned DynamicArray descriptor lifetime plans now carry exact cleanup-owner proof. Return cleanup
  release consumes the typed proof directly, and mismatch fault coverage mutates the cleanup owner together with the
  returned descriptor owner.
- 2026-08-29: Computed DynamicArray ownership planning now unwraps source-proven descriptor-forwarding helper calls.
  `tests/fixtures/dynamic_array_returned_helper_call_owned_computed_for_cleanup_run.or` pins a returned descriptor
  forwarded through a two-hop helper chain before same-owner computed iteration, cleanup, object emission, build, and
  host execution.
- 2026-08-29: `tests/fixtures/dynamic_array_returned_alias_chain_owned_computed_for_cleanup_run.or` now pins a
  returned `DynamicArray<Payload>` moved through two local aliases before return, then consumed by same-owner computed
  iteration with cleanup, object emission, build, and host execution.
- 2026-08-29: `tests/fixtures/dynamic_array_returned_choice_payload_owned_computed_for_cleanup_run.or` now pins a
  returned choice carrying a `DynamicArray<Payload>` payload, caller-side switch payload binding, computed iteration,
  cleanup, object emission, build, and host execution.
- 2026-08-29: `tests/fixtures/dynamic_array_returned_choice_payload_owned_computed_reuse_rejected.or` now pins the
  matching returned choice-payload reuse rejection after computed final-use cleanup consumes the bound payload owner.
- 2026-08-29: DynamicArray gap refresh found the returned/computed cleanup matrix now pinned for direct returns,
  branch and switch joins, aggregate and nested aggregate fields, helper forwarding, local alias chains, returned
  choice payloads, missing-Drop boundaries, owner mismatch boundaries, and post-cleanup reuse diagnostics. The next
  implementation target is runtime-index member-granular cleanup promotion.
- 2026-08-25: `tests/fixtures/dynamic_array_returned_nested_aggregate_field_owned_computed_for_cleanup_run.or` now
  pins a nested returned record-field `DynamicArray<Payload>` descriptor consumed by a same-owner computed `for`,
  including nested field-owner cleanup handoff, element Drop walks, deallocation, descriptor finalization, and
  object/link/run smoke coverage.
- 2026-08-25: `tests/fixtures/dynamic_array_returned_nested_aggregate_field_owned_computed_cleanup_missing_drop.or`
  now pins the nested returned aggregate-field computed cleanup missing-Drop rejection through pipeline and CLI
  `--emit-llvm` coverage.
- 2026-08-25: `tests/fixtures/dynamic_array_returned_aggregate_field_owned_computed_for_cleanup_run.or` now pins a
  returned record-field `DynamicArray<Payload>` descriptor consumed by a nested same-owner computed `for`, including
  field-owner cleanup handoff, element Drop walks, deallocation, descriptor finalization, and object/link/run smoke
  coverage.
- 2026-08-25: `tests/fixtures/dynamic_array_returned_aggregate_field_owned_computed_cleanup_missing_drop.or` now pins
  the returned aggregate-field computed cleanup missing-Drop rejection through pipeline and CLI `--emit-llvm` coverage.
- 2026-08-25: `tests/fixtures/dynamic_array_switch_returned_owned_computed_owner_mismatch_rejected.or` now pins the
  switch-returned computed iterable ownership-join rejection when two switch-returned descriptors are bound to
  different locals before the computed ternary.
- 2026-08-25: `tests/fixtures/dynamic_array_switch_returned_owned_computed_for_cleanup_run.or` now pins
  switch-returned `DynamicArray<Payload>` descriptors joined through a multi-case `switch` result before nested
  same-owner computed iteration, with PHI-return, final-use Drop walks, deallocation, descriptor finalization, and
  executable smoke coverage.
- 2026-08-25: `tests/fixtures/dynamic_array_branch_returned_owned_computed_owner_mismatch_rejected.or` now pins the
  branch-returned computed iterable ownership-join rejection when two returned descriptors are bound to different
  locals before the computed ternary.
- 2026-08-25: `tests/fixtures/dynamic_array_branch_returned_owned_computed_for_cleanup_run.or` now pins
  branch-returned `DynamicArray<Payload>` descriptors joined through an `if` result before nested same-owner computed
  iteration, with PHI-return, final-use Drop walks, deallocation, descriptor finalization, and executable smoke
  coverage.
- 2026-08-25: `tests/fixtures/dynamic_array_returned_owned_computed_cleanup_missing_drop.or` now pins the returned
  descriptor variant of the owned computed missing-Drop rejection through pipeline and CLI `--emit-llvm` coverage.
- 2026-08-25: `tests/fixtures/dynamic_array_returned_owned_computed_for_cleanup_run.or` now pins a returned
  `DynamicArray<Payload>` descriptor consumed by a nested same-owner computed `for`, including returned-owner cleanup
  handoff, element Drop walks, deallocation, descriptor finalization, and object/link/run smoke coverage.
- 2026-08-25: `tests/fixtures/dynamic_array_owned_nested_computed_cleanup_missing_drop.or` now pins the matching
  nested computed missing-Drop rejection through CLI `--emit-llvm` diagnostic coverage.
- 2026-08-24: `examples/local_dynamic_array_owned_nested_computed_for.or` now pins executable nested same-owner
  `DynamicArray<Payload>` computed iteration with append/grow, source-backed final-use element Drop walks,
  deallocation, descriptor finalization, and CLI run/build smoke coverage.
- 2026-08-24: `examples/local_dynamic_array_nested_computed_for.or` now pins executable nested same-owner
  `DynamicArray<UInt32>` computed iteration with append/grow, final-use deallocation, descriptor finalization, and
  CLI run/build smoke coverage.
- 2026-08-18: Runtime-index cleanup IR-shape fault smoke coverage now uses explicit expectation rows and a shared
  table-driven assertion loop for the descriptor-backed and inline-storage fault cases.
- 2026-08-18: Driver smoke coverage now shares one assertion helper for the four test-only runtime-index cleanup
  IR-shape fault reports. Each fault wrapper still carries its command name and expected shape text explicitly.
- 2026-08-18: The driver now routes all four test-only runtime-index cleanup IR-shape fault commands through one
  internal helper that accepts the typed fault enum. Command names and report behavior stay unchanged.
- 2026-08-18: Driver smoke coverage now exercises condition-block omission through the typed runtime-index cleanup
  IR-shape fault injector. The descriptor-backed storage evidence remains present while the common-loop shape gate
  blocks module-IR readiness.
- 2026-08-18: Driver smoke coverage now exercises the typed runtime-index cleanup IR-shape fault injector for Drop-call
  omission. The descriptor-backed cleanup slice keeps descriptor load/GEP/deallocate evidence present, while
  missing `drop-call` evidence blocks common-loop and shared module-IR shape readiness.
- 2026-08-18: Driver smoke coverage now exercises the typed runtime-index cleanup IR-shape fault injector for both
  descriptor-backed deallocate-tail omission and fixed-array inline zero-store omission. Both cases must block
  `member-module-ir-shape` while preserving common loop/drop readiness.
- 2026-08-18: Runtime-index cleanup blocked-shape test seams now use a typed test-only IR-shape fault injection enum.
  The current driver seam selects the descriptor-deallocate-tail omission through that enum, while future negative
  coverage can target inline zero-store, Drop-call, or loop-shape blockers without adding one-off pipeline booleans.
- 2026-08-17: Shared runtime-index constructor owner-key coverage now compares fixed-array and source-backed
  `DynamicArray<Box>` member-transfer metadata. The smoke test asserts matching runtime index, element type, moved
  type, member path, cleanup strategy, and element sizing while preserving distinct owner storage metadata.
- 2026-08-16: Runtime-index constructor owner-key construction now lives in the ownership-transfer layer and is shared
  by expression lowering and report-only member-cleanup readiness pre-scan. Direct ownership-transfer smoke coverage
  pins the source-backed `DynamicArray<Box>` member-transfer key shape.
- 2026-08-16: Driver CLI smoke coverage now pins same-function runtime-index member-cleanup readiness aggregation for
  two source-backed `DynamicArray<Box>` owned member transfers. The ordinary production-readiness report shows both
  keyed default blockers without relying on split-function fixture shape.
- 2026-08-16: Runtime-index constructor-move production-readiness now pre-collects report-only member-cleanup
  candidates for annotated local `DynamicArray<T>` owners before ordinary lowering rejects the first unsupported owned
  member transfer. The CLI report can show multiple keyed default blockers without enabling the internal rewrite seam.
- 2026-08-16: Runtime-index member-cleanup helper Drop-binding refresh now propagates refreshed mutation readiness into
  readiness verdicts, rewrite authorization, rewrite execution plans, execution verdicts, and rewrite promotion status.
  Fully requested member-cleanup seams now report the guarded rewrite chain as ready/enabled from typed state.
- 2026-08-16: Runtime-index member-cleanup helper Drop-binding refresh now recomputes mutation promotion-summary and
  mutation production-readiness booleans after blocker removal. Fully requested member-cleanup seams report promotion
  and readiness as ready/enabled instead of retaining stale blocked fields with zero blockers.
- 2026-08-16: Runtime-index member-cleanup helper Drop-binding refresh now also updates typed promotion gate records
  and regenerated audit lines. Ready test-only gates no longer retain stale `member-helper-drop-bindings` blockers
  after concrete helper metadata exists.
- 2026-08-16: Runtime-index member-cleanup promotion state now lets a ready typed promotion gate supersede stale
  upstream production-readiness records whose only blockers are disabled module-mutation and production-member-cleanup
  gates. Missing records, real upstream blockers, and downstream mutation/rewrite blockers still block promotion.
- 2026-08-15: Runtime-index member-cleanup typed promotion gates now clear stale module-mutation and
  production-member-cleanup blockers when both internal IR-mutation and production-gate requests are enabled. Ready
  gates no longer report disabled-gate blockers; helper Drop-binding blockers remain independent until concrete
  helper evidence exists.
- 2026-08-15: Runtime-index member-cleanup keyed lookup, count, report-line append, diagnostics append, and dotted
  member-path formatting now live in the shared pipeline match-key utility. Readiness reports and execution summaries
  consume the same helpers.
- 2026-08-15: Runtime-index constructor-move production-readiness now prints keyed member-cleanup promotion blocker
  lines. The lines identify the owner, index, element type, moved type, member path, blocker kind, and missing or
  blocked keyed record detail.
- 2026-08-15: Runtime-index constructor-move production-readiness promotion state now lives in the pipeline and uses
  the shared member-cleanup match key. The headline can report `ready` only when every typed promotion gate has
  matching production-readiness, mutation-readiness, and rewrite-promotion records.
- 2026-08-15: Runtime-index constructor-move production-readiness member-cleanup detail lines now render through a
  pipeline helper that groups each promotion gate's readiness, mutation, rewrite, helper Drop-binding, and diagnostics
  records by the shared member-cleanup match key.
- 2026-08-15: Runtime-index member-cleanup matching now uses a reusable pipeline match-key helper. Summary derivation
  and tests share owner, index, element type, moved type, and moved member path comparison instead of open-coded field
  checks.
- 2026-08-15: Runtime-index member-cleanup execution summary derivation now emits one typed summary per promotion
  gate. Apply, rewrite, helper Drop-binding, and promotion records are matched by owner, index, element type, moved
  type, and moved member path rather than by vector position.
- 2026-08-15: Runtime-index member-cleanup execution summaries now flow as typed pipeline result records. Consumers can
  inspect promotion, apply, rewrite, helper Drop-binding, and production fields directly before formatting the compact
  summary line.
- 2026-08-15: Runtime-index member-cleanup execution-summary rendering now lives in the pipeline layer with direct
  pipeline smoke coverage. The driver consumes the shared report helper instead of assembling typed execution state
  locally.
- 2026-08-15: The former executable member-cleanup run seam appended a compact typed execution summary after
  successful host execution. The same summary fields are now asserted through pipeline records.
- 2026-08-15: Runtime-index constructor-move production-readiness now reports typed member-cleanup promotion state
  from member production-readiness, mutation production-readiness, and rewrite promotion-status records. The headline
  reports `member-cleanup-promotion none|blocked|ready` plus typed record counts without consulting audit text.
- 2026-08-15: Runtime-index member-cleanup mutation operation plan, operation validation, and conflict detection now
  flow through typed pipeline records and the driver production-readiness report. This removes another audit-text
  dependency from mutation-stage visibility.
- 2026-08-15: Runtime-index member-cleanup apply authorization, apply preview, post-apply verification, and promotion
  summary now flow through typed pipeline records and the driver production-readiness report. Driver output no longer
  needs audit-line filtering to expose those mutation-stage readiness details.
- 2026-08-15: Runtime-index member-cleanup helper binding refresh now updates the mutation readiness chain and
  regenerated audit lines. Operation validation, conflict detection, apply authorization, apply preview, post-apply
  verification, promotion summary, production readiness, and verdict reports remove `member-helper-drop-bindings` when
  concrete helper binding evidence exists.
- 2026-08-14: Runtime-index member-cleanup production readiness now records `production_gate_ready` and
  `production_enabled` separately. Helper Drop-binding refresh can recompute production readiness from explicit
  prerequisites instead of preserving stale readiness from the earlier report-only state.
- 2026-08-14: Runtime-index member-cleanup production readiness now requires concrete helper Drop-binding readiness
  for non-empty moved member paths. Whole-element paths treat helper bindings as not required, while member paths
  report `member-helper-drop-bindings` as an explicit blocker until concrete helper binding evidence is present.
- 2026-08-14: Runtime-index member-cleanup helper bindings now flow as typed LLVM/pipeline records. The
  constructor-move production-readiness report shows concrete nested sibling binding counts, definition readiness,
  helper-definition readiness, and production-disabled status without inspecting emitted helper IR.
- 2026-08-14: Runtime-index member-cleanup guarded-rewrite and rewrite-execution readiness now flow through typed
  lowering, LLVM emission, and pipeline result records. The constructor-move production-readiness report formats the
  mutation verdict, rewrite authorization, execution plan, execution verdict, and promotion status without audit-text
  filtering.
- 2026-08-14: Runtime-index member-cleanup mutation-production readiness now formats from typed pipeline records in
  the constructor-move production-readiness report. Driver coverage asserts the mutation gate blockers without reading
  them back out of audit text.
- 2026-08-14: Runtime-index member-cleanup production readiness now flows through typed lowering emission and pipeline
  result vectors. The driver formats those typed records directly instead of extracting production-readiness lines from
  the audit text.
- 2026-08-14: Runtime-index constructor-move production-readiness now surfaces member-cleanup readiness when a
  member-granular cleanup fixture reaches typed member readiness but remains blocked for default promotion. The report
  includes the blocked `member-cleanup-module-mutation` and `production-member-cleanup` details without enabling
  ordinary `--emit-llvm`.
- 2026-08-14: Driver smoke coverage originally pinned the runtime-index member-cleanup promotion boundary directly
  through a diagnostic executable seam. That seam has since been retired; production driver paths and direct pipeline
  smoke assertions now own the coverage.
- 2026-08-14: The former narrow executable seam for gated runtime-index member cleanup has been retired. Driver smoke
  coverage now stays on ordinary production paths, while pipeline smoke coverage owns compact typed-summary assertions.
- 2026-08-14: Runtime-index member cleanup now has executable smoke coverage for the nested source-backed
  `DynamicArray<T>` member-transfer path. The pipeline emits the gated mutated IR, compiles it to an object, links a
  native executable, and runs the fixture successfully while ordinary surface syntax remains unchanged.
- 2026-08-14: Runtime-index member cleanup rewrite mutation now emits the owner cleanup loop for source-backed
  `DynamicArray<T>` member transfers. The generated CFG loads the owner descriptor, walks initialized elements, invokes
  the member-preserving helper for the moved index, invokes the full element Drop for other indexes, deallocates the
  descriptor storage, and zeroes the consumed descriptor slot.
- 2026-08-14: Runtime-index member cleanup sibling metadata now supports nested moved member paths such as
  `items[index + zero].box.item`. The emitter records full sibling field paths, per-hop field indexes, and container
  LLVM type chains; helper generation renders chained `getelementptr` cleanup addresses for both root-level siblings
  and nested siblings.
- 2026-08-14: Runtime-index member cleanup helper generation now derives concrete sibling cleanup from parsed record
  fields and emitted source Drop definitions for top-level member transfers. The fixture-backed helper skips the moved
  `item` field, drops owned siblings on both sides, and zeroes each dropped sibling slot; nested paths and generic
  record layouts remain follow-up work.
- 2026-08-14: Runtime-index member cleanup sibling discovery now materializes `RuntimeIndexedMemberCleanupSiblingField`
  metadata in the lowering namespace before helper rendering. The pipeline still derives the metadata from parsed
  records and emitted IR today, but helper emission now consumes a typed cleanup-field artifact rather than ad hoc
  pipeline-local field data.
- 2026-08-14: Runtime-index member cleanup sibling metadata derivation now lives in LLVM lowering emission. The emitter
  uses lowered record layouts, planned member cleanup edit scripts, and source Drop definition symbols to populate
  `runtime_indexed_member_cleanup_sibling_fields`; the pipeline now only selects matching typed records while rendering
  the helper body.
- 2026-08-14: Pipeline smoke coverage now directly asserts the emitted
  `runtime_indexed_member_cleanup_sibling_fields` records for the two-sibling `Box.except.item` fixture, pinning owner,
  index expression, moved path, sibling field names, field indexes, LLVM field types, and Drop symbols separately from
  helper-body IR rendering.
- 2026-08-18: Runtime-index member cleanup mutation gates now use production-named pipeline options for IR mutation,
  production gate, apply authorization, and rewrite execution. The former external diagnostic seam has been retired,
  while the internal pipeline no longer depends on test-only option names for member-cleanup execution.
- 2026-08-18: Ordinary driver defaults now enable the first runtime-index member-cleanup mutation gate. Production
  readiness reports show IR mutation requested/enabled while keeping production-gate, apply authorization, and rewrite
  execution disabled, so owned member projections remain guarded until all promotion checks pass.
- 2026-08-18: Ordinary driver defaults now also enable the runtime-index member-cleanup production gate. Default
  readiness reports show mutation planning, validation, conflict checks, apply authorization readiness, and previews
  clean while still leaving apply authorization and rewrite execution disabled.
- 2026-08-18: Ordinary driver defaults now enable runtime-index member-cleanup apply authorization. Default readiness
  reports can verify applied mutation previews end-to-end, but rewrite execution remains disabled so ordinary
  `--emit-llvm` still rejects owned member projections.
- 2026-08-13: DynamicArray runtime-index constructor moves now cover nested scalar sibling reads after a computed
  whole-element move, such as moving `items[index + zero]` and reading `items[1].item.value`.
- 2026-08-13: nested owned member transfer from a runtime-indexed DynamicArray element, such as
  `items[index + zero].item`, remains pinned as rejected until cleanup can prove the moved member type matches the
  cleanup element boundary. Lowering smoke coverage now pins the underlying `type-match false` proof gate.
- 2026-08-13: runtime-index partial-owner metadata now carries moved member paths and exposes a report-only
  member-cleanup plan for future member-granular cleanup proof.
- 2026-08-13: runtime-index member cleanup now has a report-only proof artifact that proves the moved member scope
  while keeping whole-element cleanup and production acceptance blocked.
- 2026-08-13: runtime-index cleanup proof gates now consume member cleanup proof metadata and report
  member-proof-ready/member-blocks-whole-element separately from whole-element type matching.
- 2026-08-13: runtime-index member cleanup now exposes a report-only emission sketch for the future member-granular
  cleanup sequence: skip moved index, drop live sibling members, preserve moved member, then deallocate the owner.
- 2026-08-13: runtime-index member cleanup emission now has a typed gate that keeps production blocked on explicit
  member Drop metadata and member cleanup IR insertion support.
- 2026-08-13: runtime-index member cleanup now derives report-only sibling cleanup target metadata, letting the
  emission gate report member Drop metadata ready while IR insertion remains blocked.
- 2026-08-13: runtime-index member cleanup now has a report-only IR insertion plan naming future anchor, skip,
  sibling-drop, preserve, and exit blocks without emitting IR.
- 2026-08-13: runtime-index member cleanup now has a report-only IR composition plan that validates the planned
  anchor-to-entry, skip, sibling-drop, preserve, and exit topology while production emission remains disabled.
- 2026-08-13: runtime-index member cleanup now has a report-only CFG slice renderer for the verified topology. The
  slice is audit text only and still cannot mutate module IR.
- 2026-08-13: runtime-index member cleanup now has a disabled module-mutation gate that consumes the rendered CFG
  slice and reports missing slice, disabled module mutation, and disabled production member cleanup blockers.
- 2026-08-13: runtime-index member cleanup now has a non-mutating production-readiness report aggregating proof,
  target metadata, CFG slice, module mutation, and production-member-cleanup readiness.
- 2026-08-13: runtime-index member cleanup production-readiness blockers now render stable diagnostic detail lines
  for proof, Drop metadata, CFG slice, module mutation, and production-member-cleanup blockers.
- 2026-08-13: README now records the runtime-index member cleanup production-emission gap analysis: report-only
  readiness is covered, while real member Drop binding, verified rewrite insertion, and production gates remain open.
- 2026-08-13: source-derived record Drop definitions now emit nested source Drop dependencies before the definitions
  that call them, preventing undeclared nested Drop calls in runtime-index cleanup fixtures.
- 2026-08-13: runtime-index source-key rendering now lives in a shared lowering utility with direct smoke coverage.
  The behavior remains unchanged for computed DynamicArray keys and LLVM operand retargeting.
- 2026-08-12: DynamicArray runtime-index cleanup now distinguishes source expression keys from lowered LLVM index
  operands. Computed indexes such as `index + zero` lower on the default path, cleanup skips the lowered `%tmp`
  operand, and reuse diagnostics still report the source key `items[(index + zero)]`.
- 2026-08-12: DynamicArray runtime-index move tracking now has negative coverage for a valid sibling read followed by
  same computed-index reuse. `items[1].value` remains allowed after moving `items[index]`, while later
  `items[index].value` still reports `use after move: items[index]` on the default path.
- 2026-08-12: source-backed DynamicArray runtime-index cleanup now targets the function final block for descriptor
  owners. This preserves valid post-move sibling reads before skip-aware cleanup and deallocation, while fixed-array
  source-slot cleanup keeps its earlier constructor-argument predecessor behavior.
- 2026-08-12: source-backed `DynamicArray<T>` runtime-index constructor moves now lower on the ordinary driver path
  through a production-named verified function-IR rewrite gate. The emitted IR inserts skip-aware runtime cleanup into
  the owning function, drops remaining live elements, deallocates the descriptor, and keeps moved-index reuse rejected.
- 2026-08-12: fixed-array runtime-index constructor moves are enabled on the ordinary driver path with source-slot
  zeroing, while source-backed DynamicArray runtime-index owners use verified function cleanup CFG insertion.
- 2026-08-12: runtime-index cleanup proof/emission no longer implies source-derived Drop declaration/definition
  emission. The broader runtime-index Drop surface is now limited to module-IR insertion, mutation, or function-rewrite
  gates plus an explicit constructor-move run-seam opt-in, keeping the constructor-move cleanup gate narrow for future
  default-promotion work.
- 2026-08-12: default runtime-index constructor-move promotion previously needed a narrower production gate to avoid
  broad source-derived Drop emission. That gate now exists as verified function-IR rewrite insertion.
- 2026-08-12: runtime-index constructor-move production readiness has a non-test CLI report. The checked fixed-array
  and source-backed DynamicArray fixtures now report cleanup proof ready, cleanup emission enabled, constructor-move
  acceptance enabled, and ordinary LLVM emission accepted.
- 2026-08-02: scalar/non-owning `DynamicArray<T>` choice payloads now lower through the finite descriptor ABI
  `{ ptr, i64, i64 }` at return, parameter, annotated `let`, and annotated `var` boundaries. The
  `choice_dynamic_array_payload*.or` fixtures pin the accepted `Buffered.Ready(values: DynamicArray<UInt32>)` ABI and
  constructor payload moves now suppress source descriptor cleanup after insertion into the choice value.
- 2026-08-02: owned-element `DynamicArray<T>` choice payloads now lower through the same descriptor ABI for exact
  descriptor payload variants, and addressable choice owners emit tag-guarded nested descriptor cleanup. The
  `choice_dynamic_array_owned_payload.or` fixture pins `Buffered.Ready(values: DynamicArray<Payload>)` with
  source-backed element drops followed by descriptor deallocation; distinct byte-buffer choice payload storage remains
  outside this cleanup slice.
- 2026-08-02: computed DynamicArray cleanup handoff metadata now records whether cleanup-call authorization came from
  the production local-cleanup plan or the explicit fixture seam, and pipeline audit state exposes counts for each
  origin.
- 2026-08-02: the DynamicArray cleanup audit inserted-handoff summary now renders production and fixture authorization
  counts so enabled cleanup calls can be traced to their proof origin.
- 2026-08-02: production-capable computed DynamicArray cleanup pipeline smokes no longer opt into explicit
  authorization/insertion seam flags; the remaining authorization-only fixture keeps the seam isolated.
- 2026-08-02: test-only computed DynamicArray cleanup report commands now disable production local cleanup insertion
  so they exercise the explicit fixture seam while normal report commands prove the production origin.
- 2026-08-02: internal computed DynamicArray cleanup option fields now use fixture- and metadata-suppression names
  instead of broad `test_only_*` names; the explicit CLI report commands keep their test-only surface names.
- 2026-08-01: DynamicArray cleanup emission capability now has typed pipeline state, and the driver capability report
  renders from that state.
- 2026-08-02: pipeline results no longer expose raw semantic planned-drop, drop-implementation, drop-resolution,
  drop-diagnostic, drop-lowering-authorization, or drop-summary report strings. Semantic-drop consumers render from
  `SemanticDropState`, semantic drop-obligation summaries, and typed lowering authorizations.
- 2026-08-02: pipeline results no longer duplicate DynamicArray missing element-drop pairs as a standalone top-level
  vector; consumers use typed cleanup availability or cleanup emission capability state.
- 2026-08-02: pipeline results expose computed DynamicArray production sequence module comment IR through a named
  artifact state instead of a bare top-level string vector.
- 2026-08-02: DynamicArray allocation call rendered IR snippets now live under a named IR artifact state nested in the
  allocation call emission state, keeping readiness/count fields separate from artifact text.
- 2026-08-02: the remaining `CompilePipelineResult` string-vector payloads are classified as metadata identifiers,
  diagnostics, link libraries, or named IR artifacts; raw report-vector cleanup at the pipeline boundary is complete.
- 2026-08-02: the complete DynamicArray contract fixture now runs through the canonical pipeline smoke path
  (`--emit-llvm`, `--emit-object`, `run`, and `--build`) to pin receiver methods, append, replacement, projection,
  iteration, owned cleanup, and object/link coverage together.
- 2026-08-02: generic `DynamicArray<Payload>` parameters now specialize on the default path when source Drop proof
  authorizes `values.element`; the callee emits initialized-element drop walks plus descriptor deallocation, while the
  missing-Drop fixture is rejected at the owned-parameter proof boundary.
- 2026-08-02: unannotated generic record constructor locals now carry inferred source types into lowering, so generic
  receiver method specialization can discover calls such as `let box = Box(13 as UInt32); box.value()`. DynamicArray
  receiver methods with additional method-level generics are now pinned through CLI run and LLVM checks.
- 2026-08-02: generic function specialization now infers generic record constructor argument types directly, so
  `value(Box(13 as UInt32))` specializes to `value__UInt32` without requiring a named temporary.
- 2026-08-02: generic function specialization now infers ternary argument source types when both arms resolve to the
  same concrete generic record type, so `value(flag ? Box(...) : Box(...))` specializes and lowers through an aggregate
  phi.
- 2026-08-02: mismatched ternary generic-constructor argument arms, such as `Box<UInt32>` versus `Box<UInt64>`, remain
  unresolved and are pinned as a rejected generic specialization boundary.
- 2026-08-02: that rejected boundary now reports the conflicting ternary arm source types directly instead of falling
  through to a blank generic call return-type mismatch.
- 2026-08-02: generic call-resolution diagnostics now also report ordinary repeated generic-parameter conflicts, such as
  `T` first binding to `UInt32` and later seeing `UInt64`.
- 2026-08-02: ambiguous generic specialization matches now report all matching lowered candidate symbols instead of
  collapsing to a silent no-match.
- 2026-08-02: duplicate top-level functions and duplicate extension receiver/method pairs are now rejected during
  semantic analysis before lowering; the lowerer ambiguity diagnostic remains an internal guard for constructed
  duplicate specialization state.
- 2026-08-02: duplicate interface methods and duplicate implementation `(interface, receiver, method)` entries are now
  rejected during semantic analysis before method signature collection can create ambiguous downstream state.
- 2026-08-02: top-level type declarations now share a semantic namespace across `type`, `record`, `choice`, and
  `interface`; duplicate names are rejected before type and lowering metadata collection.
- 2026-08-02: record fields and choice variants now reject duplicate member names during semantic analysis before
  aggregate and variant metadata collection.
- 2026-08-02: function-like parameter lists and choice variant payload lists now reject duplicate names during semantic
  analysis before signature and variant metadata consumers run.
- 2026-08-02: generic parameter lists and `where` clauses now reject duplicate parameter names, duplicate constrained
  parameters, and duplicate requirements during semantic analysis before generic resolution runs.
- 2026-08-02: imports, constants, source functions, and type declarations now share a semantic top-level name collision
  check, so user-visible declaration names cannot diverge into ambiguous per-kind namespaces.
- 2026-08-02: foreign import local function names now participate in that top-level callable namespace collision check
  while source/foreign function name conflicts keep the existing single duplicate-function diagnostic.
- 2026-08-02: source function symbols plus foreign import/export ABI aliases using the compiler-reserved `__orison_`
  prefix are now rejected before LLVM module-prelude runtime declarations can collide with user-emitted symbols.
- 2026-08-02: semantic name hygiene versus lowering symbol collision risk is summarized in
  `docs/name-hygiene-gap-analysis.md`; the next implementation slice is a lowering-level module symbol registry.
- 2026-08-02: the lowering context now has an initial module symbol registry that rejects C foreign declaration aliases
  colliding with generated generic function specialization symbols or generated method symbols before IR emission.
- 2026-08-02: the lowering symbol registry now also rejects source function symbols colliding with generated generic
  specialization symbols and C foreign export aliases colliding with generated method symbols.
- 2026-08-02: the lowering symbol registry is now a reusable component with constructed-state smoke coverage for
  generated concurrency thunk, generated concurrency cleanup, and planned drop declaration collisions.
- 2026-08-02: production module emission now validates runtime prelude declarations, planned drop declarations,
  generated concurrency thunk/cleanup symbols, and generated DynamicArray cleanup helper symbols through the shared
  lowering module symbol registry before accepting generated LLVM IR.
- 2026-08-02: production module emission now validates emitted record LLVM type identifiers through a separate
  type-symbol namespace in the shared lowering module symbol registry.
- 2026-08-02: import bindings and foreign import local function names now reject duplicates during semantic analysis
  before callable signature collection.
- 2026-08-01: pipeline results no longer expose raw semantic DynamicArray descriptor-origin report strings; pipeline
  consumers render `SemanticAnalysisResult::dynamic_array_descriptor_origins` at the reporting edge.
- 2026-08-01: pipeline results no longer expose raw DynamicArray cleanup production-readiness report strings; pipeline
  consumers use typed DynamicArray cleanup production-readiness state.
- 2026-08-01: pipeline results no longer expose raw consumed descriptor finalization plan report strings; pipeline
  consumers use typed consumed descriptor finalization state.
- 2026-08-01: pipeline results no longer expose raw computed DynamicArray consumed cleanup descriptor or descriptor-model
  report strings; pipeline consumers use typed consumed cleanup descriptor states.
- 2026-08-01: pipeline results no longer expose raw computed DynamicArray inserted cleanup-call report strings; pipeline
  consumers use typed inserted cleanup-call state.
- 2026-08-01: pipeline results no longer expose raw computed DynamicArray inserted cleanup transition or inserted
  cleanup state verification report strings; pipeline consumers use typed inserted-cleanup transition and verification
  states.
- 2026-08-01: pipeline results no longer expose raw computed DynamicArray cleanup-call emission gate, cleanup-call plan,
  cleanup-call render, or cleanup-call insertion readiness report strings; pipeline consumers use typed cleanup-call
  states for those sections.
- 2026-08-01: pipeline results no longer expose raw computed DynamicArray production emission gate or production
  sequence report strings; pipeline consumers use typed production states for those sections.
- 2026-08-01: pipeline results no longer expose raw computed DynamicArray loop-render report strings for descriptor,
  loop-control, element-address, element-load, loop-continue, loop-render-sequence, loop-exit-cleanup, or
  cleanup-transition sections; pipeline consumers use typed states for those sections.
- 2026-08-01: the full DynamicArray cleanup audit now renders computed DynamicArray loop-exit-cleanup and
  cleanup-transition sections from typed pipeline state at the driver edge instead of appending those report vectors
  directly.
- 2026-08-01: the full DynamicArray cleanup audit now renders computed DynamicArray loop-continue and
  loop-render-sequence sections from typed pipeline state at the driver edge instead of appending those report vectors
  directly.
- 2026-08-01: the full DynamicArray cleanup audit now renders computed DynamicArray element-address and element-load
  render sections from typed pipeline state at the driver edge instead of appending those report vectors directly.
- 2026-08-01: the full DynamicArray cleanup audit now renders computed DynamicArray descriptor and loop-control render
  sections from typed pipeline state at the driver edge instead of appending those report vectors directly.
- 2026-08-01: the full DynamicArray cleanup audit now renders dynamic-array production readiness from typed pipeline
  state at the driver edge instead of appending the pipeline report vector directly.
- 2026-08-01: the full DynamicArray cleanup audit now renders computed DynamicArray production emission gates and
  production sequences from typed pipeline state at the driver edge instead of appending those report vectors directly.
- 2026-08-01: the full DynamicArray cleanup audit now renders consumed descriptor finalization plans and computed
  descriptor models from typed pipeline state at the driver edge instead of appending those report vectors directly.
- 2026-08-01: the full DynamicArray cleanup audit now renders cleanup-call plan and render summaries from typed
  pipeline state at the driver edge instead of appending those pipeline report vectors directly.
- 2026-08-01: the full DynamicArray cleanup audit now renders inserted cleanup state verification and cleanup-call
  emission gates from typed pipeline state at the driver edge instead of appending those pipeline report vectors
  directly.
- 2026-08-01: the full DynamicArray cleanup audit now includes the typed cleanup proof summary at the driver edge,
  exposing structured proof counters in the aggregate audit path.
- 2026-08-01: DynamicArray cleanup emission-capability typed state now carries function symbols, and the full cleanup
  audit renders capability lines from typed state instead of the raw pipeline report vector.
- 2026-08-01: lower-level emitted DynamicArray cleanup emission-capability metadata now travels as structured records
  instead of formatted report strings; pipeline state derives function symbols from those records.
- 2026-08-01: lower-level emitted DynamicArray cleanup obligation, sequence-plan, sequence-verification, and
  emission-gate metadata now travels as structured records; pipeline report population owns audit formatting.
- 2026-08-01: DynamicArray descriptor cleanup-plan and cleanup-obligation pipeline state is now typed, and the driver
  renders those audit sections from typed state instead of direct pipeline report vectors.
- 2026-08-01: DynamicArray cleanup sequence-plan and sequence-verification pipeline state is now typed, and the driver
  renders sequence-plan, sequence-verification, and emission-gate audit sections from typed state.
- 2026-08-01: the full DynamicArray cleanup audit now renders inserted cleanup handoffs from typed pipeline state at
  the driver edge instead of appending the inserted-cleanup transition report vector directly.
- 2026-08-01: the full DynamicArray cleanup audit now renders inserted cleanup calls and consumed cleanup descriptors
  from typed pipeline state at the driver edge instead of appending those pipeline report vectors directly.
- 2026-08-01: the full DynamicArray cleanup audit now renders cleanup-call insertion readiness from typed pipeline
  state at the driver edge instead of appending the pipeline report vector directly.
- 2026-07-30: aggregate projection access collection now uses an internal metadata-named option and typed access-plan
  records through lowering/pipeline boundaries; only the explicit CLI report command renders text.
- 2026-07-30: computed owned `DynamicArray<T>` `for` audit collectors now reserve production audit naming for result
  metadata and helper functions. DynamicArray snippet capture vectors now use fixture-named result fields, while the
  explicit `test_only_render_dynamic_array_*` options remain the opt-in rendering gates.
- 2026-08-02: DynamicArray fixture construction request fields now use fixture-named internal API surface instead of
  the prior broad test-only construction-request naming.
- 2026-08-02: DynamicArray cleanup derivation, fixture parameter descriptors, and fixture bound-parameter cleanup
  emission options now use fixture-named internal fields while production enablement keeps production names.
- 2026-07-30: `examples/local_dynamic_array_computed_for.or` now pins computed same-owner `DynamicArray<UInt32>` `for`
  iteration with final-use cleanup through normal CLI run/build coverage.
- 2026-07-30: the computed DynamicArray example smoke now also asserts CLI LLVM/object emission, including computed
  loop labels, enabled cleanup handoffs, the final-use deallocation call, and descriptor finalization.
- 2026-07-30: computed same-owner final-use cleanup now consumes the local cleanup plan after descriptor finalization,
  so the function-exit cleanup hook does not emit a duplicate zero-descriptor cleanup.
- 2026-07-30: `DynamicArray<T>.push(value)` now consumes owned element bindings and owned record-member element paths
  after a successful store, so later reads report `use after move` instead of reusing a value transferred into array
  storage.
- 2026-07-30: local `DynamicArray<T>` indexed assignment now lowers for scalar/non-owning elements with the normal
  bounds-failure branch.
- 2026-07-30: local `DynamicArray<T>` indexed assignment now also lowers owned-element replacement when `items.element`
  has authorized source Drop lowering, ordering the old-element drop before the replacement store and consuming owned
  RHS bindings.
- 2026-07-30: `examples/local_dynamic_array_owned_replacement.or` now pins local owned-element `DynamicArray<Payload>`
  indexed replacement through `orisonc run`, `--emit-llvm`, `--emit-object`, and `--build`, including source drop
  definition, replacement-drop/store ordering, and later cleanup drop coverage.
- 2026-08-11: local owned-element `DynamicArray<T>` RHS move-reuse diagnostics now have checked-in CLI fixtures for
  `.push(payload)`, `.push(box.payload)`, and `items[0] = payload`, pinning later reuse diagnostics for the moved
  source owner.
- 2026-07-30: computed same-owner final-use cleanup now emits a source-backed initialized-element drop walk for owned
  `DynamicArray<Payload>` elements before descriptor deallocation/finalization on the default pipeline path.
- 2026-07-30: `examples/local_dynamic_array_owned_computed_for.or` now pins that owned computed-loop cleanup path
  through CLI `run`, `--emit-llvm`, `--emit-object`, and `--build` coverage.
- 2026-07-30: computed same-owner final-use cleanup now rejects owned `DynamicArray<T>` element cleanup when no
  authorized element Drop exists, preventing descriptor deallocation from bypassing initialized owned elements.
- 2026-07-30: `tests/fixtures/dynamic_array_owned_computed_cleanup_missing_drop.or` now pins that rejection through
  CLI `--emit-llvm` diagnostic coverage.
- 2026-08-11: DynamicArray temp-fixture audit found the remaining `compile_pipeline_smoke.cpp` generated source files
  fall into checked-in user-facing coverage or intentionally pipeline-only metadata/runtime/test-seam coverage. No
  additional surface syntax or spec/tour updates are required.

## Scope

This file tracks which source-language frontend slices are reflected in the current native compiler scaffold.

## Current status

### Implemented

- lexing for package, import, type, record, choice, interface, implements, extend, function, public, private, from, as, shared, exclusive, let, var, return, switch, default, guard, if, else, while, for, in, defer, break, continue, repeat, where, `async`, `await`, `task`, `thread`, `and`, `or`, `not`, `bit_and`, `bit_or`, `bit_xor`, `bit_not`, `shift_left`, `shift_right`, `true`, and `false` keywords
- indentation-sensitive block structure with explicit `indent` and `dedent` tokens
- package declarations, import blocks, type aliases, record declarations, choice declarations, interface declarations, `implements` declarations, `extend` declarations, function headers, and single-line `where` clauses
- parsed top-level visibility modifiers for supported declarations plus field visibility modifiers in records
- parsed choice variants including payload-bearing variants and generic choice parameter lists
- parsed interface method signatures including generic interface parameter lists, `implements Interface for Type` method blocks, and `extend Type` method blocks with method visibility
- parsed record fields, typed parameters, return types, generic `where` constraints, nested generic type syntax, and `shared`/`exclusive`-qualified type names
- statement parsing for `let`, `var`, plain `=` assignment, compound `+=`, `-=`, `*=`, `/=`, and `%=` assignment, `return`, `break`, `continue`, expression statements, inline and block-arm `switch`, `guard ... else`, `if` with an optional `else` block, `while`, `repeat ... while`, `for ... in`, block `unsafe`, and block `defer`
- expression parsing for names, decimal/hex/binary integer literals, string literals, boolean literals, array literals, `task` and `thread` block expressions, unary `-`, `not`, `bit_not`, and `await`, calls, member access, null-safe member access, index access, ternary `?:`, and binary `+`, `-`, `*`, `%`, `/`, `==`, `!=`, `<`, `<=`, `>`, `>=`, `and`, `or`, `bit_and`, `bit_or`, `bit_xor`, `shift_left`, and `shift_right`
- first semantic validation for concurrency surface rules: `await` and `task` now produce frontend diagnostics when used outside `async` functions or methods, `await` now also requires a structural task value or a value produced by a declared `async` call, member-call awaitability no longer falls through the global top-level async-function name bucket, consume-site diagnostics now distinguish `thread`, `task`, and declared-async-call misuse (`await` on thread values, `join()` on task values, and `join()` on declared-async-call results), return sites now also reject forwarding bare thread values and task/declared-async-call values directly, plain-name assignments preserve local provenance, ternary expressions preserve provenance when both branches carry the same structural origin, `if`/`else` plus `switch` branch assignment shaping now merges same-origin provenance back into outer locals, `guard ... else` failure blocks now analyze for diagnostics without leaking failure-path provenance into the continuing path, `switch` constructor-pattern payload names now bind as case-local immutable names in semantics across nested constructor subpatterns, including generic choice payload specialization from the switched value type, and both top-level plus nested call-shaped constructor-pattern head and arity validation are now resolved against the concrete switched choice type or payload choice type instead of a single global variant-name map, while non-constructor value patterns now also reject obvious switched-type mismatches using the same shallow integer compatibility policy already used elsewhere, so same-width integer casts still pass but cases like `switch flag` with a `Text` arm do not, and exact repeated literal value patterns like duplicate `true` or duplicate `"ready"` arms are now rejected explicitly, while mixed value-versus-constructor arm kinds, unknown constructor heads, unsupported constructor payload shapes, duplicate payload bindings, declared-variant arity mismatches, and semantic `default` cardinality/placement violations are rejected, `break` and `continue` now also produce semantic diagnostics when used outside `while`/`repeat`/`for` loops, receiver-only `this`/`This` now also produce semantic diagnostics outside `implements`/`extend` method contexts, declared `unsafe` functions and methods now require an active `unsafe` function or `unsafe` block at call sites, placeholder `Pointer(...)` construction now also requires an active `unsafe` function or `unsafe` block, exactly one source argument, and a structurally address-like source operand, while explicit `Pointer<...>`-typed bindings and pointer-returning functions now also require pointer-like expressions and explicit `Address`-typed bindings plus address-returning functions now also require address-like expressions, with those low-level checks now preferring shallow inferred binding types over raw shape alone, preserving explicit pointee types for `Pointer(...)` in annotated binding and return contexts, and using pointee-aware placeholders for `raw_read`, `raw_write`, `volatile_read`, and `volatile_write` when `Pointer<T>` is already known, unsafe intrinsics like `raw_read`, `raw_write`, `raw_offset`, `address_of`, `volatile_read`, and `volatile_write` now require an active `unsafe` function or `unsafe` block plus structurally valid storage/address operands, `while` and `for` loop shaping now preserve only provenance that survives both the zero-iteration and body-executed paths, and `repeat` loop shaping now preserves provenance established by the guaranteed first body execution, while `task`/`thread` bodies must end in a value-producing statement shape, concurrency bodies reject captures of mutable outer locals and receiver `this`, and the semantics pass now classifies captured outer values with provisional type names plus split marker recognition so `thread` captures and result values require placeholder `Transferable` support while `task` captures and result values still accept placeholder `Transferable` or `Shareable` markers across both generic constraints and concrete implementations
- CLI parse output for import/type/choice/interface/implementation/extension counts, declaration visibility, implementation/extension targets, function `where` constraints, and first-statement nested/alternate/switch-arm counts

### Pending

- additional top-level forms and modifiers from the updated docs
- richer expression, literal, and pattern grammar beyond the current narrow subset
- semantic analysis beyond the current validation subset, full type checking, ownership checking, and backend code generation
- lowering gaps after the current recursive statement path: aggregate construction and assignment outside the pinned
  scalar, record, fixed-array, and source-backed `DynamicArray<T>` paths; computed owned `DynamicArray<T>` iterables
  beyond proven local and bound-parameter same-owner descriptor paths, including nested same-owner ternary leaves;
  mutable `exclusive.View<T>` operations; future standard-library iterator abstractions; and production backend
  completeness beyond the current LLVM/object/link/run smoke paths

## Latest update

- 2026-07-29: computed local same-owner `DynamicArray<T>` cleanup-call insertion now has a conservative last-use
  production gate. Cleanup emission plus a lowered-local descriptor cleanup owner, verified acquire/resume handoff,
  proven cleanup operands, and no later sibling owner reference now enable default deallocation/finalization for the
  final computed local use; repeated-owner blocks keep earlier loops cleanup-call disabled.
- 2026-07-29: computed local same-owner `DynamicArray<T>` last-use proof now carries outer continuation statements
  through nested blocks. A computed loop inside an `if` remains cleanup-call disabled when a later statement after the
  `if` references the owner, while the later final computed loop can still emit cleanup.
- 2026-07-29: computed local same-owner `DynamicArray<T>` last-use proof now covers switch-case continuations and
  conservatively blocks cleanup insertion while lowering inside an active loop body, preventing deallocation before a
  possible later iteration can reuse the owner.
- 2026-07-29: computed local same-owner `DynamicArray<T>` cleanup insertion now has explicit post-loop coverage:
  after a loop exits, a final computed local use can still emit deallocation/finalization when no later owner reference
  exists.
- 2026-07-29: constructed-local nested same-owner `DynamicArray<T>` `for` coverage now mirrors the bound-parameter
  nested same-owner path. `flag ? items : other_flag ? items : items` lowers through the normal local descriptor
  construction/iteration gates with computed cleanup calls still disabled.
- 2026-07-29: constructed-local nested owner-mismatch `DynamicArray<T>` `for` coverage now mirrors the
  bound-parameter rejection boundary. `flag ? items : other_flag ? items : other` stays blocked after local descriptor
  construction and reports every recursive ternary leaf owner.
- 2026-07-29: nested computed `DynamicArray<T>` owner-mismatch coverage now pins the rejection boundary for recursive
  ternary leaves. `flag ? items : other_flag ? items : other` remains blocked with all leaf owners reported.
- 2026-07-29: computed same-owner `DynamicArray<T>` `for` ownership planning now recursively proves nested ternary
  leaves when every reachable branch is the same named descriptor owner with cleanup proof. Mismatched owners and
  non-name computed leaves remain rejected.
- 2026-07-29: computed same-owner bound-parameter `DynamicArray<T>` `for` iterables now lower on the normal path when
  the callee descriptor spill proves the single cleanup owner. The proof feeds computed-loop ownership planning without
  adding an extra cleanup-emission plan, so the function-exit descriptor cleanup remains the only production
  deallocation and computed-loop cleanup-call insertion stays test-only.
- 2026-07-29: computed same-owner local `DynamicArray<T>` `for` iterables now lower on the normal path when the
  descriptor owner is proven by local descriptor cleanup state. The existing production gate and cleanup-transition
  checks are reused, while cleanup-call authorization/insertion remains explicitly test-only.
- 2026-07-29: normal LLVM emission now promotes semantically resolved owned-element `DynamicArray<T>` cleanup sites into
  authorized source-drop lowering for the DynamicArray descriptor path only. This keeps ordinary parsed `Drop` lowering
  gated while allowing source-backed owned-element `DynamicArray<T>` parameters to lower without a test-only option.
- 2026-07-29: driver now exposes computed inserted-cleanup-handoff reports with transition/verification/pairing counts,
  metadata provenance, cleanup-call enablement, and owner acquire/resume detail lines for default and explicitly
  test-only enabled paths.
- 2026-07-28: driver now exposes a dedicated
  `--computed-dynamic-array-cleanup-call-insertion-capability` report so computed cleanup-call insertion authorization
  can be inspected without running the full dynamic-array cleanup audit.
- 2026-07-28: driver smoke coverage now also exercises the explicitly test-only enabled computed cleanup-call
  insertion capability report, keeping default metadata reports disabled while preserving a positive authorization path.
- 2026-07-28: driver now exposes dedicated computed cleanup-call insertion readiness reports with gate counts,
  verification/proof/authorization flags, and owner/operation detail lines for both default and test-only enabled paths.
- 2026-07-28: driver now exposes computed inserted-cleanup-call state reports with call/proof counts plus owner,
  data-pointer, and capacity detail lines for default absent and explicitly test-only inserted paths.
- 2026-07-28: driver now exposes computed consumed-cleanup-descriptor state reports with descriptor/proof counts plus
  owner and descriptor-storage detail lines for default absent and explicitly test-only finalized paths.
- 2026-07-28: computed cleanup report command dispatch now uses shared driver helpers for collector-backed and
  emission-backed single-file reports, reducing duplicate CLI routing without changing report behavior.
- 2026-07-28: computed cleanup state report formatting now uses shared driver summary/detail helpers for insertion
  readiness, inserted cleanup calls, and consumed cleanup descriptors while preserving existing report text.
- 2026-07-28: computed cleanup state report formatting now lives in a dedicated driver report component, keeping
  `compiler_app.cpp` focused on CLI command orchestration while preserving existing report text.
- 2026-07-28: computed cleanup driver report formatting now has focused smoke coverage that constructs typed pipeline
  states directly, pinning formatter output independently from full CLI execution.
- 2026-07-28: computed cleanup driver report smoke coverage now pins `<unknown>` detail fallbacks when optional
  operation, data, capacity, or descriptor vectors are shorter than cleanup-owner vectors.
- 2026-07-29: driver now exposes computed cleanup proof summary reports with model, verified-pair, structured-proof,
  and IR-fallback counters for default and explicitly test-only inserted cleanup paths.
- 2026-07-28: computed dynamic-array cleanup-transition metadata now populates typed pipeline state with transition
  counts, pairing readiness, function names, owners, source/element types, acquisition owners/operations, and
  resumption owners/operations.
- 2026-07-28: computed dynamic-array loop-exit cleanup metadata now populates typed pipeline state with cleanup counts,
  snippet counts, cleanup-resumption readiness, function names, owners, source/element types, exit blocks, loop-entry
  and loop-exit cleanup owners, and cleanup-resumption operation names.
- 2026-07-28: computed dynamic-array loop-render sequence metadata now populates typed pipeline state with sequence
  counts, snippet counts, body-block readiness, function names, owners, source/element types, and loop body block names.
- 2026-07-28: computed dynamic-array loop-continue render metadata now populates typed pipeline state with render
  counts, snippet counts, loop-continue input readiness, function names, owners, source/element types, continue and
  condition blocks, and current/next index names.
- 2026-07-28: computed dynamic-array element-load render metadata now populates typed pipeline state with render counts,
  snippet counts, element-load input readiness, function names, owners, source/element types, lowered LLVM element
  types, element-address names, and loaded item value names.
- 2026-07-28: computed dynamic-array element-address render metadata now populates typed pipeline state with render
  counts, snippet counts, element-address input readiness, function names, owners, source/element types, lowered LLVM
  element types, data pointers, loop indexes, and element-address names.
- 2026-07-28: computed dynamic-array loop-control render metadata now populates typed pipeline state with render counts,
  snippet counts, control-flow-name readiness, function names, owners, source/element types, block labels, loop indexes,
  and bounds-check names.
- 2026-07-28: computed dynamic-array descriptor-render metadata now populates typed pipeline state with render counts,
  snippet counts, projection readiness, function names, owners, source/element types, descriptor storage, and projected
  descriptor value/data/length/capacity names.
- 2026-07-28: computed consumed-cleanup descriptor model metadata now populates typed pipeline state with descriptor
  model counts, finalization readiness counts, function names, owners, descriptor storage, cleanup operations, source
  types, and element types.
- 2026-07-28: computed inserted-cleanup transition and state-verification reports now also have separate typed
  pipeline states, so transition endpoints and verification outcomes are available without parsing audit strings.
- 2026-07-28: computed `DynamicArray<T>` `for` production readiness now consumes typed inserted-cleanup transition
  and state-verification state, including sequence/transition and transition/verification count checks.
- 2026-07-28: computed `DynamicArray<T>` `for` smoke coverage now runs production-sequence collection and inserted
  cleanup lowering together, proving the typed sequence/transition and transition/verification count matches.
- 2026-07-28: computed `DynamicArray<T>` `for` production-emission readiness now turns on only when emission
  metadata is collected under the explicit test-only cleanup-call authorization plus insertion gate, with pipeline
  smoke coverage.
- 2026-07-28: computed cleanup-call insertion now has a named internal capability object, consumed by production
  emission metadata, runtime deallocate declaration registration, and the actual test-only insertion branch.
- 2026-07-28: computed cleanup-call insertion capability now also populates pipeline-visible typed state, including
  disabled, authorization-only, and fully enabled smoke coverage.
- 2026-07-28: computed `DynamicArray<T>` `for` production readiness now consumes the pipeline-visible cleanup-call
  insertion capability for production-emission enablement, while gate/sequence metadata remains required evidence.
- 2026-07-28: driver dynamic-array cleanup audit output now includes computed cleanup-call insertion capability state,
  so CLI users can see disabled authorization/insertion without inferring it from downstream reports.
- 2026-07-28: computed inserted-cleanup handoff verification now populates typed pipeline state with
  transition/verification counts, paired/blocked counts, metadata provenance, cleanup-call enablement, owners, and
  acquire/resume operation names from proof-model events.
- 2026-07-28: computed cleanup-proof summary state is now the sole pipeline API for proof counters; the legacy scalar
  counter fields and compatibility parity helper have been removed.
- 2026-07-28: computed cleanup-call emission gates now populate typed pipeline state with gate counts,
  ready-vs-blocked counts, state-verification and cleanup-call enablement booleans, owners, and handoff operation names.
- 2026-07-28: computed cleanup-call plan/render reports now populate typed pipeline state with plan/render counts,
  renderability, aggregate operand readiness, cleanup-call enablement, cleanup owners, operations, and operands.
- 2026-07-28: computed cleanup-call insertion gates now populate typed pipeline state with gate counts, ready-vs-blocked
  counts, aggregate readiness booleans, cleanup owners, and cleanup operation names from proof-model decisions.
- 2026-07-28: computed inserted cleanup calls now populate typed pipeline state with call counts, structured-vs-IR
  proof counts, cleanup owners, and deallocation operand names from proof-model events.
- 2026-07-28: computed consumed cleanup descriptors now populate typed pipeline state with descriptor counts,
  structured-vs-IR proof counts, owner names, and descriptor storage names from proof-model events.
- 2026-07-28: consumed descriptor finalization now also populates typed pipeline state with computed descriptor,
  emitted finalization, ready, and blocked plan counts plus owner/descriptor names.
- 2026-07-28: consumed descriptor finalization now exposes typed readiness state, and cleanup emission plus computed
  descriptor metadata collection branch on that state instead of a boolean-only finalization helper.
- 2026-07-28: test-only computed dynamic-array loop insertion now uses shared typed lowering predicates for production
  gate readiness and cleanup-transition consistency instead of duplicating local boolean chains.
- 2026-07-28: computed dynamic-array production readiness now composes typed gate and sequence state, checking gate
  readiness, sequence availability, count/snippet/owner consistency, and production-emission enablement without report
  parsing.
- 2026-07-28: computed dynamic-array production-emission gate metadata now populates typed pipeline state with
  ownership, loop-render, cleanup-resumption, exit-cleanup, sequence-planning, and emission-enable booleans.
- 2026-07-28: computed dynamic-array production-sequence metadata now populates typed pipeline state with sequence,
  snippet, comment-emission, and cleanup-owner counts so downstream consumers do not need to parse audit strings.
- 2026-07-28: dynamic-array cleanup production readiness now consumes typed cleanup availability state populated from
  semantic and lowering metadata instead of deriving availability from formatted report vectors.
- 2026-07-28: computed cleanup-call report inputs now live as structured proof events, with the private report
  companion rendering plan, render, insertion-gate, inserted-call, and consumed-descriptor audit text from those events.
- 2026-07-28: inserted cleanup state analysis now stores structured transition and verification events, with the
  private report companion rendering those events into audit text for pipeline consumers.
- 2026-07-27: inserted cleanup state transition and verification report formatting now also lives in the private
  computed cleanup proof report companion, leaving the core model with parsing, analysis, and proof construction.
- 2026-07-27: computed cleanup proof report formatting now lives in a private companion module, keeping the core proof
  model focused on typed state while preserving the prebuilt report bundle for pipeline consumers.
- 2026-07-27: the computed cleanup-proof model now carries its cleanup-call report bundle, so pipeline report population
  copies prebuilt proof reports instead of assembling computed cleanup report inputs manually.
- 2026-07-27: the computed cleanup-proof model now exposes aggregate summary counts, so pipeline report population
  reads proof-model counters instead of deriving structured/fallback counts from raw emission metadata.
- 2026-07-27: verified computed cleanup calls now cache insertion, inserted-call, and consumed-descriptor decisions at
  proof-model construction time so downstream reports and counters read stable proof state.
- 2026-07-27: inserted computed cleanup-call and consumed-descriptor proof checks now flow through typed proof-model
  decisions, keeping report generation and fallback counters out of proof ownership.
- 2026-07-27: computed cleanup-call insertion readiness is now exposed as a typed proof-model decision, so report
  formatting consumes reusable compiler state instead of recomputing gate booleans locally.
- 2026-07-27: pipeline smoke coverage now consumes the reusable computed cleanup-proof model directly, proving the
  typed proof bundle can be used outside lowering-emission report formatting.
- 2026-07-26: computed owned `DynamicArray<T>` cleanup-call emission now has an internal verifier-driven gate that
  remains blocked while inserted cleanup state handoffs declare cleanup calls disabled.
- 2026-07-26: verified computed owned `DynamicArray<T>` cleanup-call gates now expose a disabled cleanup-call plan that
  records the post-resumption operation seam while descriptor cleanup operands remain pending.
- 2026-07-26: computed owned `DynamicArray<T>` cleanup-call plans initially derive available operands from inserted IR,
  proving data pointer and scalar element-size operands before capacity projection is added.
- 2026-07-26: computed owned `DynamicArray<T>` descriptor rendering now projects capacity for proven computed loops, so
  cleanup-call plans can prove data pointer, scalar element size, and capacity while cleanup emission remains disabled.
- 2026-07-26: computed owned `DynamicArray<T>` cleanup-call rendering now formats the exact disabled
  `__orison_dynamic_array_deallocate(ptr, i64, i64)` call from proven operands while keeping module IR unchanged.
- 2026-07-26: computed owned `DynamicArray<T>` cleanup-call insertion now has an explicit gate requiring verified
  inserted state, proven operands, and cleanup-call authorization before module IR insertion is allowed.
- 2026-07-26: a test-only computed owned `DynamicArray<T>` cleanup-call authorization option now flips inserted
  handoffs to enabled so the insertion gate can report ready without enabling production cleanup-call insertion.
- 2026-07-26: pipeline emission reports now verify computed owned `DynamicArray<T>` inserted cleanup state handoff
  sequences, reporting valid acquire/resume pairs separately from inserted-transition observability.
- 2026-07-26: computed owned `DynamicArray<T>` cleanup acquisition/resumption markers now render through a shared
  internal cleanup state handoff model while still emitting no cleanup calls, deallocation, or element drops.
- 2026-07-26: pipeline emission reports now derive a computed owned `DynamicArray<T>` inserted cleanup-transition line
  from actual test-only lowered IR markers, separate from metadata-only cleanup-transition readiness.
- 2026-07-26: test-only computed owned `DynamicArray<T>` `for` lowering now checks the paired cleanup transition before
  insertion and emits the disabled loop-entry cleanup-acquisition marker ahead of descriptor rendering.
- 2026-07-26: computed owned `DynamicArray<T>` `for` cleanup-transition metadata now pairs the disabled loop-entry
  cleanup acquisition with the disabled loop-exit cleanup resumption in lowering, pipeline, and driver audit reports.
- 2026-07-26: computed owned `DynamicArray<T>` cleanup sequencing now names the disabled loop-entry cleanup-acquisition
  operation and requires it before production gates report loop cleanup ownership ready.
- 2026-07-26: computed owned `DynamicArray<T>` loop-exit cleanup now renders a named disabled cleanup-resumption
  operation, preserving audit visibility of the loop-owner-to-function-owner transition without enabling cleanup calls.
- 2026-07-26: computed owned `DynamicArray<T>` `for` production-emission gates now report and require explicit loop
  cleanup-ownership plus function cleanup-resumption readiness before test-only executable insertion.
- 2026-07-26: computed owned `DynamicArray<T>` `for` executable test-only lowering now uniquifies emitted internal
  labels and SSA names, with smoke coverage for two computed loops over the same local owner in one function.
- 2026-07-26: computed owned `DynamicArray<T>` `for` lowering now uses the actual incoming block for loop-control phi
  construction, with smoke coverage for insertion after a lowered `if`/`else` merge.
- 2026-07-26: computed owned `DynamicArray<T>` `for` lowering now has a first test-only executable insertion path for
  the proven local same-owner entry-block case, with default lowering still rejecting computed owned iterables.
- 2026-07-26: computed owned `DynamicArray<T>` production-sequence snippets now have a test-only metadata-IR comment
  emission seam, keeping executable lowering disabled while proving the output boundary is wired.
- 2026-07-26: computed owned `DynamicArray<T>` smoke coverage now shares canonical local same-owner audit expectation
  strings across lowering, pipeline, driver, and examples tests to keep report parity assertions synchronized.
- 2026-07-26: computed owned `DynamicArray<T>` report formatting and rendered-snippet aggregation now share internal
  lowering helpers, preserving existing audit text while reducing repetition before the next production-emission seam.
- 2026-07-26: pipeline lowering-emission reports now carry computed owned `DynamicArray<T>` `for`
  production-sequence report lines, including intentionally rejected lowering attempts and audit output.
- 2026-07-26: driver CLI smoke coverage now pins `--dynamic-array-cleanup-audit` output for computed local same-owner
  `DynamicArray<T>` `for` production-sequence report lines end-to-end.
- 2026-07-26: computed owned `DynamicArray<T>` `for` descriptor-render metadata is now surfaced separately from the
  full production sequence through lowering, pipeline, and driver audit reports.
- 2026-07-26: computed owned `DynamicArray<T>` `for` descriptor-render and production-sequence collectors now share
  traversal and local descriptor-binding setup while keeping their report artifacts separate.
- 2026-07-26: computed owned `DynamicArray<T>` `for` loop-control-render metadata is now surfaced separately from the
  full production sequence through lowering, pipeline, and driver audit reports.
- 2026-07-26: computed owned `DynamicArray<T>` `for` element-address-render metadata is now surfaced separately from
  the full production sequence through lowering, pipeline, and driver audit reports.
- 2026-07-26: computed owned `DynamicArray<T>` `for` element-load-render metadata is now surfaced separately from the
  full production sequence through lowering, pipeline, and driver audit reports.
- 2026-07-26: computed owned `DynamicArray<T>` `for` loop-continue-render metadata is now surfaced separately from the
  full production sequence through lowering, pipeline, and driver audit reports.
- 2026-07-26: computed owned `DynamicArray<T>` `for` loop-render-sequence metadata is now surfaced separately from the
  full production sequence through lowering, pipeline, and driver audit reports.
- 2026-07-26: computed owned `DynamicArray<T>` `for` loop-exit-cleanup metadata is now surfaced separately from the
  full production sequence through lowering, pipeline, and driver audit reports.
- 2026-07-26: computed owned `DynamicArray<T>` `for` production-emission-gate metadata is now surfaced separately from
  the full production sequence through lowering, pipeline, and driver audit reports.
- 2026-07-26: computed owned `DynamicArray<T>` `for` production-sequence metadata now has a report formatter that
  surfaces function, line, owner, source type, element type, and snippet count for audit consumers.
- 2026-07-26: computed owned `DynamicArray<T>` `for` production-sequence metadata now records per-gate provenance:
  function name, source line, cleanup owner, source type, element type, and aggregated snippets.
- 2026-07-26: LLVM emission now has a production audit metadata collector for ready computed owned `DynamicArray<T>`
  `for` production gates. The collector records aggregated snippets on the result but still keeps them out of module
  IR.
- 2026-07-26: computed owned `DynamicArray<T>` production-emission gates now expose the aggregated loop-render and
  exit-cleanup snippets for ready gates as an internal seam, while keeping production emission disabled.
- 2026-07-26: computed owned `DynamicArray<T>` `for` rejection diagnostics now include the production-emission gate
  report. The report surfaces ownership, loop-render, and exit-cleanup readiness while keeping production emission
  disabled.
- 2026-07-25: computed owned `DynamicArray<T>` loop lowering now has a disabled production emission gate. The gate
  consumes ownership, composed loop rendering, and loop-exit cleanup readiness while still keeping production emission
  disabled.
- 2026-07-25: computed owned `DynamicArray<T>` `for` rejection diagnostics now include the loop-exit cleanup report.
  The report surfaces exit-block and cleanup-resumption readiness without enabling cleanup emission.
- 2026-07-25: computed owned `DynamicArray<T>` loop exit cleanup now has a disabled internal plan. It records the
  future loop exit block and function cleanup ownership resumption without enabling cleanup sequence emission.
- 2026-07-25: computed owned `DynamicArray<T>` `for` rejection diagnostics now include the composed loop render
  sequence report. The report surfaces descriptor, control, body, element, and continuation readiness without enabling
  render emission.
- 2026-07-25: computed owned `DynamicArray<T>` loop rendering now has a composed disabled internal sequence plan. It
  aggregates descriptor rendering, loop control, the body block label, element addressing, item loading, and loop
  continuation without enabling render emission.
- 2026-07-25: computed owned `DynamicArray<T>` `for` rejection diagnostics now include the loop-continue render report.
  The report distinguishes blocked, unproven, unlowerable, and planned-but-disabled loop continuation without enabling
  render emission.
- 2026-07-25: computed owned `DynamicArray<T>` loop-continue rendering now has a disabled internal plan. Proven element
  loads can record the future continue block, next-index increment, and condition backedge while keeping render emission
  disabled.
- 2026-07-25: computed owned `DynamicArray<T>` `for` rejection diagnostics now include the element-load render report.
  The report distinguishes blocked, unproven, unlowerable, and planned-but-disabled loop item loading without enabling
  render emission.
- 2026-07-25: computed owned `DynamicArray<T>` element-load rendering now has a disabled internal plan. Proven element
  addresses can record the future loop item value and scalar `load` while keeping render emission disabled.
- 2026-07-25: computed owned `DynamicArray<T>` `for` rejection diagnostics now include the element-address render
  report. The report distinguishes blocked, unproven, unlowerable, and planned-but-disabled element address rendering
  without enabling render emission.
- 2026-07-25: computed owned `DynamicArray<T>` element-address rendering now has a disabled internal plan. Proven
  loop-control renders can record the future element LLVM type, descriptor data pointer, loop index, and element
  `getelementptr` while keeping render emission disabled.
- 2026-07-25: computed owned `DynamicArray<T>` `for` rejection diagnostics now include the loop-control render report.
  The report distinguishes blocked, unproven, and planned-but-disabled entry branch, index phi, bounds check, and loop
  branch rendering without enabling render emission.
- 2026-07-25: computed owned `DynamicArray<T>` loop-control rendering now has a disabled internal plan. Proven
  descriptor renders can record the future entry branch, condition/body/continue/exit blocks, index phi, bounds check,
  and conditional branch while keeping render emission disabled.
- 2026-07-25: computed owned `DynamicArray<T>` `for` rejection diagnostics now include the descriptor render report.
  The report distinguishes blocked, unproven, and planned-but-disabled descriptor load/projection rendering without
  enabling render emission.
- 2026-07-25: computed owned `DynamicArray<T>` descriptor rendering now has a disabled internal plan. Proven same-owner
  handoffs can record the future descriptor load plus data and length projections while keeping render emission
  disabled.
- 2026-07-25: computed owned `DynamicArray<T>` `for` rejection diagnostics now include the cleanup sequence report.
  The report distinguishes blocked, unproven, and planned-but-disabled loop cleanup ownership without enabling cleanup
  sequence emission.
- 2026-07-25: computed owned `DynamicArray<T>` cleanup sequencing now has a metadata-only internal plan. Proven
  same-owner descriptor handoffs can record loop-entry cleanup ownership and function cleanup resumption while keeping
  cleanup sequence emission disabled.
- 2026-07-25: computed owned `DynamicArray<T>` `for` rejection diagnostics now include the descriptor handoff report.
  Same-owner local descriptors can report a planned handoff owner and descriptor storage, but the diagnostic still
  records `[lowering disabled]`.
- 2026-07-25: computed owned `DynamicArray<UInt32>` descriptor handoff now has a metadata-only internal plan. It
  distinguishes ownership-join blockers, cleanup-owner proof blockers, and the positive same-owner local descriptor
  handoff state while keeping computed owned loop lowering disabled.
- 2026-07-24: computed `View<T>` descriptor-loop lowering is now pinned for helper-returned
  `shared.View<UInt32>` values. The lowered loop consumes the computed `{ ptr, i64 }` descriptor directly and keeps
  owned `DynamicArray<T>` iteration restricted to named descriptor storage.
- 2026-07-24: method-returned `shared.View<UInt32>` descriptor-loop lowering is now pinned through scalar receiver
  method calls. The same computed descriptor path handles `seed.forward_view(values)` without adding syntax or
  changing owned `DynamicArray<T>` restrictions.
- 2026-07-24: method-returned `shared.View<UInt32>` descriptor-loop lowering now also covers member-derived receivers:
  `wrapper.bucket.forward_view(values)` and `shelf.buckets[0].forward_view(values)` both lower through the computed
  descriptor loop and preserve the owned `DynamicArray<T>` boundary.
- 2026-07-24: computed owned `DynamicArray<UInt32>` iterables were explicitly rejected when no named descriptor owner
  existed. This restriction was later narrowed by the 2026-10-15 branch-selected descriptor work.
- 2026-10-15: direct distinct-owner `DynamicArray<UInt32>` ternary iteration now lowers through compiler-generated
  descriptor storage. Each branch transfers its selected descriptor, finalizes the unselected scalar array, and joins
  with both source owners consumed; nested and projected distinct-owner shapes remain rejected.
- 2026-10-16: direct distinct-owner owned-element `DynamicArray<T>` ternary iteration now lowers when semantic element
  cleanup is authorized. The unselected branch walks initialized elements before deallocation, while the selected
  descriptor uses the existing automatic post-iteration element cleanup. The former branch-returned and switch-returned
  owner-mismatch fixtures are now positive distinct-owner run fixtures; this supersedes their 2026-08-25 rejection entries.
- 2026-10-16: distinct-owner owned-element `DynamicArray<T>` ternary iteration now lowers direct record-field
  projections. Pipeline and generic CLI coverage pin projected descriptor zeroing, unselected element cleanup,
  descriptor PHI formation, object emission, executable linking, and both runtime branch outcomes. Indexed
  distinct-owner projections remain rejected.
- 2026-10-16: nested member-only distinct-owner `DynamicArray<T>` projections now have pipeline and generic CLI
  production coverage. The positive fixture validates both runtime branch outcomes and nested descriptor cleanup;
  separate negative fixtures prove that both candidate field owners are consumed after selection. Nested computed and
  indexed distinct-owner arms remain rejected.
- 2026-10-16: finite static-indexed distinct-owner `DynamicArray<T>` ternary arms now lower for direct and nested
  fixed-array aggregate paths. Former owner-mismatch fixtures now exercise both runtime branch outcomes plus LLVM,
  object, and executable production paths. Runtime-indexed arms remain rejected before selected-owner proof.
- 2026-10-16: static-indexed distinct-owner transfer safety now has direct and nested fixed-array negative coverage.
  Reusing either candidate projection after ternary iteration reports its canonical projected use-after-move owner in
  `run`, LLVM, object, and executable production modes.
- 2026-10-16: runtime-indexed distinct-owner `DynamicArray<T>` ternary iteration now lowers for structurally matching
  fixed-array projections from different same-typed named roots when both arms use the same name-only runtime index.
  Production coverage pins branch-local bounds checks, unselected owned-element cleanup, descriptor PHI formation,
  object emission, linking, and both branch outcomes. Mismatched index identities remain rejected in every mode.
- 2026-10-16: runtime-indexed distinct-root ternary coverage now includes nested fixed-array paths plus direct and
  nested post-transfer reuse rejection for both candidates. Symbolic owner paths remain stable across `run`, LLVM,
  object, and executable production modes.
- 2026-10-16: runtime-indexed distinct-root ternary bounds coverage now exercises direct and nested out-of-range
  indexes for both branch outcomes. Emitted guards and trap calls remain present through LLVM, object, executable,
  and runtime production paths.
- 2026-10-16: runtime-indexed distinct-root ternaries now lower matching pure computed indexes with one evaluation per
  selected branch and shared SSA reuse across both candidate projections. Production coverage includes arithmetic
  indexes through run, LLVM, object, and build modes plus continued rejection of call-based indexes.
- 2026-10-17: nested distinct-root ternaries now verify two matching pure computed indexes with lazy, path-ordered SSA
  reuse. The outer guard precedes inner evaluation, each row and column expression evaluates once per selected branch,
  and a mismatched nested column expression remains rejected across production modes.
- 2026-07-24: `exclusive.View<T>` parameter descriptors now lower checked indexed element assignment. The descriptor
  path projects data/length, traps through `__orison_dynamic_array_bounds_failed()` on out-of-bounds indexes, and
  stores the scalar element without adding new source syntax.
- 2026-07-24: CLI and pipeline final control-flow failure tests now pin structured arm/case detail. The driver,
  compile-pipeline, and drop-report smoke paths require `if then arm lowering failed: unsupported operator: <` and
  `switch case lowering failed: unsupported operator: <`.
- 2026-07-24: CLI and pipeline return-expression failure tests now pin structured cast detail for negative unsigned
  literal casts. The driver, compile-pipeline, and drop-report smoke paths require
  `unsupported cast: negative value to UInt32`.
- 2026-07-24: CLI and pipeline return-expression failure tests now also pin unary operator detail for unsupported
  unsigned negation. The driver, compile-pipeline, and drop-report smoke paths require `unsupported operator: -`
  instead of only proving comparison-operator detail.
- 2026-07-24: CLI and pipeline return-expression failure tests now pin the structured expression detail for unsupported
  operators. The driver, compile-pipeline, and drop-report smoke paths require `unsupported operator: <` instead of only
  the generic return-expression prefix.
- 2026-07-24: CLI aggregate assignment diagnostics now explicitly pin the semantic/lowering boundary. The driver
  aggregate-lowering smoke confirms scalar member/index assignment targets remain semantic errors and do not leak the
  lowerer-only aggregate assignment path failure messages.
- 2026-07-24: aggregate assignment target diagnostics now reuse the shared aggregate-path error renderer. Statement
  smoke coverage pins scalar member/index assignment targets as `expected record` and `expected array` failures instead
  of generic unsupported target messages.
- 2026-07-24: aggregate path expression lowering now records a structured `unsupported aggregate path` failure for
  member/index layout failures instead of flattening them into generic unsupported-expression details. The expression
  emitter smoke pins `address_of(device.missing)` as `address_of member path: unknown field`.
- 2026-07-24: choice-constructor expression lowering now records a structured `unsupported choice ABI` failure when a
  matched choice layout lacks a usable payload ABI. `orison_expression_emitter_smoke` pins the direct failure detail so
  callers can append a specific ABI reason instead of losing context behind a generic expression rejection.
- 2026-07-24: unsupported choice payload ABI diagnostics now use a shared lowering diagnostic helper across function
  and statement emitters. Return, parameter, annotated `let`, and annotated `var` boundaries keep the same pinned
  diagnostics; assignment/reassignment cannot yet reach an unsupported choice ABI value since those boundary checks
  reject the value before mutable storage exists.
- 2026-07-24: unsupported choice payload ABI diagnostics were pinned for descriptor-backed payloads at return,
  parameter, annotated `let`, and annotated `var` boundaries. This historical rejection was superseded on 2026-08-02
  for scalar/non-owning `DynamicArray<T>` descriptor payloads; owned-element descriptor payload cleanup inside choices
  remains outside the accepted boundary.
- 2026-07-24: nested fixed arrays of records containing multi-payload choice fields are now pinned through nested
  array literals, multi-level indexed record-field assignment, calls, and downstream indexed field-read payload
  recovery. `local_result_multi_payload_choice_nested_array_record.or` exercises `Array<Array<Holder, 2>, 2>` where
  `Holder.result` is `Result<UInt32>`.
- 2026-07-24: fixed arrays of records containing multi-payload choice fields are now pinned through array literals,
  indexed record-field assignment, calls, and downstream indexed field-read payload recovery.
  `local_result_multi_payload_choice_array_record.or` exercises `Array<Holder, 2>` where `Holder.result` is
  `Result<UInt32>`.
- 2026-07-24: nested record-field fixed arrays containing multi-payload choice values are now pinned through record
  construction, nested indexed assignment, calls, and downstream nested indexed-read payload recovery.
  `local_result_multi_payload_choice_record_array.or` exercises `Holder.results: Array<Result<UInt32>, 2>`.
- 2026-07-24: fixed arrays containing multi-payload choice values are now pinned through array literals, indexed
  assignment, function calls, and downstream indexed-read payload recovery. `local_result_multi_payload_choice_array_element.or`
  exercises `Array<Result<UInt32>, 2>` values whose elements use the finite tagged payload-buffer ABI.
- 2026-07-24: record fields containing multi-payload choice values are now pinned through construction, field
  assignment, and field-access `switch` recovery. `local_result_multi_payload_choice_record_field.or` exercises a
  `Holder.result: Result<UInt32>` field across ternary record construction, mutable field stores, and payload-pattern
  recovery from `holder.result`.
- 2026-07-24: mutable local reassignment is now pinned for multi-payload choice values across `if` and `switch`
  branches. `local_result_multi_payload_choice_reassignment.or` exercises reassignment into a `Result<UInt32>` local
  before downstream payload-pattern recovery.
- 2026-07-24: multi-payload choice values are now pinned through final ternary and `switch` branch production. The
  checked-in `local_result_multi_payload_choice_branch_flow.or` example exercises branch-produced `Result<UInt32>`
  values through function calls and downstream payload-pattern `switch` recovery.
- 2026-07-24: expected-choice semantic validation now distinguishes ordinary declared function calls from choice
  constructor calls. `consume(make_ok())` where `make_ok() -> Result<UInt32>` no longer reports an unknown
  constructor, and `local_result_multi_payload_choice_function_flow.or` pins multi-payload choice values across
  function returns, parameters, calls, and downstream `switch` recovery.
- 2026-07-24: concrete choice variants with multiple fixed payload fields now lower by first building a per-variant
  payload aggregate and then storing that aggregate in the existing tagged payload-buffer choice ABI when needed.
  `examples/local_result_multi_payload_choice_switch.or` pins generic `Result<UInt32>` construction plus explicit
  `switch` recovery of both payload bindings through the backend.
- 2026-07-20: pipeline/lowering boundary review after the pipeline facade extraction found the next highest-payoff
  implementation gap is not another facade split. The current default backend path covers local `DynamicArray<UInt32>`,
  scalar/non-owning `DynamicArray<T>` parameters, and read-only `View<T>` descriptor length/index/iteration. The
  remaining dynamic-sequence blocker is owned-element `DynamicArray<T>` parameters on the production path: lowering
  already has an authorization seam keyed to `owner.element`, but default compilation still rejects those parameters
  until source-derived Drop proof, initialized-element cleanup ordering, and descriptor deallocation are all proven
  together.
- 2026-07-20: `tests/fixtures/dynamic_array_owned_parameter_source_drop.or` now pins the first source-backed positive
  owned-element `DynamicArray<T>` parameter path. With the production-facing source Drop lowering gate enabled,
  `implements Drop for Payload` authorizes `items.element`, the parameter lowers as `{ ptr, i64, i64 }`, and generated
  IR orders initialized-element drop calls before dynamic-array descriptor deallocation and return.
- 2026-07-30: source-backed owned-element `DynamicArray<T>` parameter lowering now runs on the default compile path
  when semantic Drop proof authorizes the `owner.element` cleanup site. Pipeline smoke pins initialized-owner transfer
  and forwarding through descriptor ABI emission, single callee-side descriptor deallocation, and linked execution.
- 2026-07-30: `examples/dynamic_array_owned_parameter.or` is the checked-in CLI demo for owned-element
  `DynamicArray<Payload>` parameter transfer. Array CLI smoke now covers `run`, `--emit-llvm`, `--emit-object`, and
  retained `--build` executable paths for the default source-backed cleanup path.
- 2026-07-30: owned-element `DynamicArray<T>` parameter descriptor `.length()` is now pinned on the default path.
  The checked-in owned-parameter demo returns success only after reading the callee descriptor length, then emits
  source-backed element drops and a single descriptor deallocation.
- 2026-07-30: owned-element `DynamicArray<T>` parameter checked index reads are now pinned on the default path for
  aggregate elements. The owned-parameter demo validates bounds checks, `%record.Payload` loads, field extraction, and
  cleanup ordering before returning success.
- 2026-07-30: owned-element `DynamicArray<T>` parameter descriptor `for` iteration is now pinned on the default path.
  The owned-parameter demo validates descriptor loop control, `%record.Payload` loop-item loads, record-field reads,
  length checks, and source-backed cleanup ordering.
- 2026-08-11: owned-element `DynamicArray<T>` parameter branch-transfer behavior now has checked-in CLI fixtures.
  `tests/fixtures/dynamic_array_owned_parameter_branch_join_run.or` pins the valid all-branches-transfer case, while
  `tests/fixtures/dynamic_array_owned_parameter_branch_cleanup_run.or` pins final scalar branch cleanup when only one
  continuing branch transfers the owned descriptor.
- 2026-08-11: owned-element `DynamicArray<T>` parameter branch-cleanup reuse diagnostics now have checked-in CLI
  fixtures for final scalar `if` and `switch` consumers; both reject caller-side `items.length()` after transfer.
- 2026-08-25: preexisting local `DynamicArray<T>` final-control-flow cleanup now has checked-in CLI fixtures for scalar
  `if` and `switch` consumers. One arm/case transfers the local descriptor into an owned parameter while the sibling
  emits local element Drop, descriptor deallocation, and descriptor finalization before merge.
- 2026-08-25: lowering smoke now pins the internal post-merge negative path for the same preexisting local cleanup
  shape: after final `if`/`switch` cleanup ownership merges, reading `items` reports `use after move: items`.
- 2026-08-11: owned-element `DynamicArray<T>` parameter forwarding now has checked-in CLI fixtures. Straight
  forwarding links and runs through `tests/fixtures/dynamic_array_owned_parameter_forwarding_run.or`; forwarding then
  reading the moved parameter reports `use after move: items`.
- 2026-08-11: statement-level owned-parameter branch mismatch now has checked-in CLI coverage. Moving `items` in one
  branch and reading it after the branch reports the continuing-branch ownership mismatch.
- 2026-08-11: owned-element `DynamicArray<T>` parameter post-move diagnostics now have checked-in CLI fixtures for a
  second owned call, descriptor `.length()` after move, and descriptor `.push(...)` after move. Each fixture pins
  `use after move: items` on the default CLI path.
- 2026-07-30: `tests/fixtures/dynamic_array_owned_parameter_iteration_missing_drop.or` now pins the negative CLI
  boundary for owned-element parameter iteration without source-backed Drop proof. The driver still rejects the
  unproven `items.element` cleanup site before production lowering.
- 2026-07-30: DynamicArray backend gap review after owned-parameter read coverage: default-path coverage now spans
  local scalar construction/append/grow/length/index/for/cleanup, source-backed owned local replacement and computed
  final-use cleanup, scalar/non-owning parameter descriptors, and authorized owned-parameter transfer/read/iteration
  with callee cleanup. Remaining implementation gaps are parameter mutation policy (`push` and indexed assignment on
  parameter descriptors), broader generic DynamicArray lowering beyond concrete examples, productionizing the remaining
  computed-cleanup authorization/insertion seams, and fuller runtime/allocator surface beyond allocate/grow/deallocate
  plus bounds failure.
- 2026-07-30: DynamicArray parameter mutation policy is now pinned as an explicit rejection boundary. Bound
  `DynamicArray<T>` descriptors remain readable/iterable/cleaned up, while `items[index] = value` and
  `items.push(value)` on parameters stay out of lowering; mutable parameter-style element writes remain represented by
  the existing `exclusive.View<T>` indexed-assignment path.
- 2026-08-11: DynamicArray parameter mutation diagnostics now report that explicit policy rather than generic
  assignment/member-call lowering failures. Indexed assignment points to `exclusive.View<T>` and push points to an
  owned local descriptor or view-style mutable element writes.
- 2026-07-30: Generic `DynamicArray<T>` function use now has an explicit CLI boundary fixture. A generic function
  `first<T>(values: DynamicArray<T>) -> T` can parse, but instantiating it from a concrete `DynamicArray<UInt32>`
  call still fails before backend emission with an unconcretized return-type mismatch. This pins the current gap as
  generic function monomorphization/type substitution rather than descriptor read/index lowering.
- 2026-07-30: The first generic function specialization slice is now lowered for a same-module call with named
  arguments carrying known source types. `tests/fixtures/dynamic_array_generic_parameter.or` proves
  `first<T>(values: DynamicArray<T>) -> T` specializes to `first__UInt32`, accepts a `DynamicArray<UInt32>` descriptor,
  performs a checked index read, returns `UInt32`, transfers cleanup to the callee, and links/runs through the generic
  CLI smoke. Broader generic dispatch, multiple simultaneous instantiations, non-name argument inference, methods, and
  generic owned-element Drop proof remain pending.
- 2026-07-30: Generic function call dispatch now selects a matching concrete specialization by argument source types
  at the call site. The DynamicArray generic fixture now emits and runs both `first__UInt32` and `first__UInt64` in the
  same module, with each call using the matching descriptor element width, bounds check, return type, and callee-side
  descriptor cleanup. Remaining generic gaps are non-name argument inference, ambiguous overload diagnostics, methods,
  and generic owned-element Drop proof.
- 2026-07-20: source-derived finite Drop implementations now emit narrow no-op LLVM ABI bodies such as
  `define void @__orison_drop.Payload(ptr %value)` for proven empty/naked-return `implements Drop` bodies. Pipeline
  smoke now links and runs the source-drop owned-parameter path for an empty local `DynamicArray<Payload>` passed to
  `use_items`. Initialized owned transfer still needs move/consume analysis before the caller can safely suppress local
  descriptor cleanup after passing ownership to the callee.
- 2026-07-20: straight-line owned local `DynamicArray<T>` calls now mark exact source-typed local arguments as consumed
  when passed to owned dynamic-array parameters, and local cleanup planning skips those transferred owners. Pipeline
  smoke now links and runs an initialized `DynamicArray<Payload>` local passed to `use_items` with only the callee-side
  descriptor cleanup remaining. Broader ownership diagnostics for post-move uses, branch joins, and parameter
  forwarding remain pending.
- 2026-07-20: straight-line post-move diagnostics now reject additional uses of a consumed owned local
  `DynamicArray<T>` through repeated owned calls, `length()` reads, and `push(...)` mutation. This remains a local
  descriptor ownership check rather than full borrow/move analysis across branch joins or parameter forwarding.
- 2026-07-21: owned `DynamicArray<T>` parameter forwarding now uses the same consumed-binding tracking as local moves:
  forwarding an owned parameter to another owned-parameter function suppresses cleanup in the forwarding function, while
  later parameter reuse is rejected with `use after move`. Branch-join ownership analysis remains pending.
- 2026-07-21: final and non-value branch joins now require matching consumed owned `DynamicArray<T>` binding state
  across every continuing arm/case. Matching moves in all arms remain valid and suppress post-branch cleanup, while
  move/no-move branch mismatches are rejected instead of emitting unconditional cleanup or suppression.
- 2026-07-21: consumed owned binding tracking now lives in a reusable lowering ownership-transfer state instead of a
  dynamic-array-specific function state field. `DynamicArray<T>` remains the first producer/consumer, but branch joins,
  post-move diagnostics, and cleanup suppression now depend on a generic consumed-owned-binding API.
- 2026-07-21: reusable ownership-transfer metadata now identifies owned record fields and choice payloads by stable
  member keys such as `box.payload` and `maybe.Some.value`. Lowered record-field reads consult those keys and report
  use-after-move before emitting aggregate-load IR; source-level aggregate move production remains future work.
- 2026-07-21: direct record-field call arguments now produce ownership-transfer state when the callee parameter expects
  that owned field type. Passing `box.payload` to an owned `Payload` parameter marks `box.payload` consumed, so later
  record-field reads reuse the same use-after-move diagnostic path.
- 2026-07-21: record-field ownership-transfer production and read diagnostics now support nested member-only aggregate
  paths such as `box.inner.payload`. Index-containing paths remain outside this slice until element ownership transfer
  has a separate proven model.
- 2026-07-21: choice constructor-pattern payload binding now produces ownership-transfer state for named owned choice
  subjects. Destructuring a `Some(value: Payload)`-style variant marks keys such as `maybe.Some.value` consumed while
  leaving switch pattern syntax and exhaustiveness behavior unchanged.
- 2026-07-21: expression lowering now rejects whole-binding reuse when any owned descendant key has been consumed.
  After destructuring an owned choice payload, later reads or moves of the original choice binding fail with the precise
  consumed payload key, such as `maybe.Some.value`.
- 2026-07-21: driver-level choice coverage now pins the same post-destructure diagnostic through source lowering:
  after `switch holder` binds and consumes `Loaded(payload: Payload)`, parameter forwarding or local rebinding fails with
  `use after move: holder.Loaded.payload`.
- 2026-07-21: contextual function signatures now have driver coverage for module-local choice parameters with aggregate
  payload ABI. `function consume_holder(holder: Holder)` accepts the same `{ i32, %record.Payload }` layout used for
  choice locals and returns, and a positive runnable fixture now passes `Holder` to `classify(holder)` where the callee
  switches over `Loaded(payload)`.
- 2026-07-21: final `switch` ownership joins now normalize owned choice-payload destructure keys across continuing
  cases for the switched subject, so `Loaded(payload)` and `Empty` arms can merge while preserving the post-switch
  consumed subject state.
- 2026-07-21: direct control-flow smoke coverage now verifies that the normalized final `switch` state still rejects a
  later read of the original choice subject with `use after move: holder.Loaded.payload`.
- 2026-07-21: non-value `switch` ownership joins now normalize consumed descendants of the named switched subject,
  including owned choice-payload destructure keys, and driver coverage pins post-switch source reuse as `use after move`.
- 2026-07-21: ownership-transfer smoke coverage now pins that normalization below the CLI path by merging a consumed
  `holder.Loaded.payload` case with an otherwise empty continuing case.
- 2026-07-21: final and non-value `switch` joins now share the ownership-transfer descendant normalization helper
  instead of carrying parallel switch-specific implementations.
- 2026-07-21: ownership-join mismatch diagnostics now say `owned transfers must match` instead of naming only
  `DynamicArray`, matching the broader aggregate-descendant transfer model.
- 2026-07-22: driver aggregate-field coverage now pins that generalized `if branch ownership mismatch` diagnostic for
  a non-`DynamicArray` record-field transfer mismatch across continuing branches.
- 2026-07-22: driver aggregate-field coverage now also pins the generalized `switch case ownership mismatch`
  diagnostic for a non-`DynamicArray` record-field transfer mismatch across continuing cases.
- 2026-07-22: direct control-flow smoke coverage now pins the same aggregate-descendant `if` and `switch` ownership
  mismatch diagnostics below the CLI layer.
- 2026-07-22: direct control-flow smoke coverage now also pins balanced aggregate-descendant `if` and `switch`
  ownership joins below the CLI layer.
- 2026-07-22: direct control-flow smoke coverage now pins post-merge whole-owner reuse rejection after balanced
  aggregate-descendant `if` and `switch` transfers.
- 2026-07-22: driver aggregate-field coverage now pins the same post-merge whole-owner reuse rejection after balanced
  aggregate-descendant `if` and `switch` transfers through the CLI lowering path.
- 2026-07-22: driver aggregate-field coverage now pins nested aggregate-descendant post-merge reuse rejection for
  `nested.box.payload` after balanced `if` and `switch` transfers.
- 2026-07-22: driver aggregate-field coverage now pins nested aggregate-descendant `if` and `switch` ownership
  mismatch diagnostics for `nested.box.payload`.
- 2026-07-22: driver aggregate-field coverage now pins scalar-terminal nested member call success for
  `nested.box.count`, proving scalar field arguments do not trigger ownership-transfer diagnostics.
- 2026-07-22: driver aggregate-field coverage now pins scalar-terminal nested member failure paths for
  `nested.box.count` and `nested.box.count.payload`, proving invalid scalar paths stay out of ownership-transfer
  diagnostics at the CLI lowering boundary.
- 2026-07-22: semantic analysis now rejects scalar member paths such as `total.status` and
  `nested.box.count.payload` with source-level `type 'UInt32' has no member 'status'` and
  `type 'UInt32' has no member 'payload'` diagnostics before lowering.
- 2026-07-22: semantic and CLI coverage now reject known record receivers with unknown fields, such as
  `header.missing`, while unresolved placeholder receiver types continue to avoid cascade diagnostics.
- 2026-07-22: semantic and CLI coverage now pin the same unknown-field diagnostic for concrete generic record
  receivers such as `Box<UInt32>` through `box.missing`.
- 2026-07-22: semantic and CLI coverage now reject unknown fields on pointer-backed declared-record receivers such as
  `Pointer<Registers>` through `regs.missing`, while preserving existing valid pointer aggregate field access.
- 2026-07-22: semantic type inference now resolves pointer-backed record fields before validating chained member
  access, so `regs.status.missing` reports `type 'UInt32' has no member 'missing'` before lowering.
- 2026-07-22: semantic and CLI coverage now pin the same pointer-backed field inference for concrete generic records,
  so `Pointer<Box<UInt32>>.value.missing` resolves `value` to `UInt32` before reporting the missing member.
- 2026-07-22: semantic and CLI coverage now reject unknown fields in null-safe member chains, so
  `user?.profile?.missing` reports `type 'Profile' has no member 'missing'` before lowering.
- 2026-07-22: semantic and CLI coverage now reject scalar continuations in null-safe member chains, so
  `user?.profile?.rating?.missing` reports `type 'UInt32' has no member 'missing'` before lowering.
- 2026-07-22: semantic and CLI coverage now reject null-safe access on non-`Maybe` receivers, so `profile?.rating`
  reports `null-safe access requires Maybe base: Profile` before lowering.
- 2026-07-23: semantic and CLI coverage now pin concrete generic payload inference in null-safe chains, so
  `box?.value?.missing` through `Maybe<Box<UInt32>>` reports `type 'UInt32' has no member 'missing'` before lowering.
- 2026-07-23: semantic and CLI coverage now unwrap concrete generic `Maybe` payloads for null-safe member-call lookup,
  so `box?.missing()` reports `type 'Box<UInt32>' has no method 'missing'` and `box?.value?.missing()` reports
  `type 'UInt32' has no method 'missing'` before lowering.
- 2026-07-23: semantic and CLI coverage now pin argument checking for concrete generic null-safe member calls, so
  `box?.scale(true)` through `Maybe<Box<UInt32>>` reports
  `method argument 'delta' type 'Bool' does not match declared type 'UInt32'` before lowering.
- 2026-07-23: semantic and CLI coverage now pin arity checking for concrete generic null-safe member calls, so
  `box?.scale()` and `box?.scale(1 as UInt32, 2 as UInt32)` report expected-versus-actual method argument counts
  before lowering.
- 2026-07-23: semantic and CLI coverage now pin positive lowering for concrete generic null-safe member calls, so
  `box?.scale(5 as UInt32)` through `Maybe<Box<UInt32>>` emits the monomorphized
  `method.Box_UInt32_.scale` call and merges the result as `Maybe<UInt32>`.
- 2026-07-23: semantic and CLI coverage now pin aggregate-return lowering for concrete generic null-safe member calls,
  so `box?.bump(5 as UInt32)` and `box?.pair(7 as UInt32)` wrap `Box<UInt32>` and
  `Array<Box<UInt32>, 2>` method results in `Maybe` merge IR.
- 2026-07-23: semantic and CLI coverage now pin approved chained field access after concrete generic null-safe
  aggregate-return calls, so `box?.bump(5 as UInt32)?.value` lowers to `Maybe<UInt32>` without introducing any
  null-safe index syntax.
- 2026-07-23: semantic and CLI coverage now reject ordinary indexing on concrete generic null-safe aggregate-return
  values before lowering, so `box?.pair(7 as UInt32)[0 as UInt64]` reports that
  `Maybe<Array<Box<UInt32>, 2>>` is not an indexable base.
- 2026-07-23: source-type query coverage now pins the same concrete generic null-safe aggregate-return chain metadata:
  `box?.bump(5 as UInt32)` recovers `Maybe<Box<UInt32>>`, `box?.bump(5 as UInt32)?.value` recovers
  `Maybe<UInt32>`, `box?.pair(7 as UInt32)` recovers `Maybe<Array<Box<UInt32>, 2>>`, and direct indexing that
  `Maybe` result has no element source type.
- 2026-07-23: null-safe plan and expression-emitter coverage now pin `box?.bump(5 as UInt32)?.value` below the CLI
  layer, including the `Box<UInt32>` field segment and monomorphized `method.Box_UInt32_.bump` call feeding a
  `Maybe<UInt32>` merge.
- 2026-07-23: runnable CLI coverage now consumes `box?.bump(5 as UInt32)?.value` through explicit `switch` handling
  for both present and empty `Maybe<Box<UInt32>>` inputs, pinning the generic null-safe aggregate-return path through
  linked execution.
- 2026-07-23: `examples/local_null_safe_generic_aggregate.or` now exposes the same path as a checked-in canonical
  pipeline demo across LLVM emission, object emission, direct `run`, and retained `--build` execution.
- 2026-07-23: semantic and CLI coverage now reject ordinary field access after a concrete generic null-safe
  aggregate-return call, so `box?.bump(5 as UInt32).value` reports that `Maybe<Box<UInt32>>` has no `value` member
  before lowering.
- 2026-07-23: semantic and CLI coverage now reject ordinary method calls after a concrete generic null-safe
  aggregate-return call, so `box?.bump(5 as UInt32).scale(1 as UInt32)` reports that `Maybe<Box<UInt32>>` has no
  `scale` method before lowering.
- 2026-07-23: semantic and CLI coverage now pin declared choice receiver diagnostics beyond `Maybe<T>`, so
  `Result<UInt32>.value` and `Result<UInt32>.scale(1 as UInt32)` report missing member/method diagnostics before
  lowering.
- 2026-07-23: `examples/local_result_choice_switch.or` now pins generic `Result<UInt32>` construction and explicit
  switch payload consumption as a checked-in frontend example while backend generic choice local lowering remains
  pending.
- 2026-07-23: generic concrete choice instantiations with the existing finite single-payload ABI now lower for
  function returns, local constructors, and explicit switch payload consumption. `local_result_choice_switch.or` now
  emits and runs through the backend while `Maybe<T>` remains on its dedicated null-safe `{ i1, payload }` ABI path.
- 2026-07-23: concrete generic choices whose single-payload variants use distinct finite scalar/fixed LLVM payload
  types now lower through an explicit `{ i32, [N x i8] }` tagged payload-buffer ABI. The checked-in
  `local_result_distinct_choice_switch.or` example pins `Result<UInt32, Bool>` construction and switch payload
  recovery through linked execution.
- 2026-07-24: distinct concrete generic choice payload buffering now sizes record payload variants with full lowering
  context record layouts. `local_result_distinct_record_choice_switch.or` pins `Result<Payload, Flag>` construction and
  switch payload recovery through linked execution.
- 2026-07-24: distinct concrete generic choice payload buffering now also covers fixed-array payload variants whose
  elements are records. `local_result_array_payload_choice_switch.or` pins `Result<Array<Payload, 2>, Payload>`
  construction and array payload recovery through linked execution.
- 2026-07-22: direct control-flow smoke coverage now pins nested aggregate-descendant mismatch, balanced join, and
  post-merge reuse diagnostics for `nested.box.payload` below the CLI layer.
- 2026-07-22: direct control-flow aggregate ownership smoke coverage now uses shared helpers for seeded aggregate
  states and post-merge reuse diagnostics, reducing fixture drift risk.
- 2026-07-22: driver aggregate-field ownership smoke coverage now uses shared source-line helpers for `box.payload`
  and `nested.box.payload` mismatch/reuse fixtures, reducing CLI fixture drift risk.
- 2026-07-22: ownership-transfer smoke coverage now pins nested record-member transfer rejection for missing fields,
  scalar terminal fields, and paths that attempt to continue through a scalar field.
- 2026-07-22: call-emitter smoke coverage now pins the same nested record-member call-argument transfer boundaries,
  including scalar terminal success without ownership consumption.
- 2026-07-21: non-generic single-payload choices now accept lowerable aggregate payload ABI shapes, such as
  `{ i32, %record.Payload }`, instead of being limited to scalar LLVM payload types. Multi-payload variants and generic
  choice ABI lowering remain unsupported.
- 2026-07-17: dynamic iterable gap boundaries are now pinned: `DynamicArray<UInt32>` remains an unsupported lowered
  function-signature parameter type, while `View<UInt32>` parameters lower far enough to reject `for ... in` with the
  fixed-size-array-only iterable diagnostic instead of implying view iteration support.
- 2026-07-17: ADR-0006 and source-type query smoke coverage now pin the internal dynamic sequence model:
  `DynamicArray<T>` is classified as owned contiguous storage, while `View<T>`/`shared.View<T>`/`exclusive.View<T>`
  are classified as non-owning contiguous views with access-mode metadata. Emitters still reject dynamic iteration
  until descriptor ABI lowering is implemented.
- 2026-07-17: `View<T>`/qualified view function parameters and returns now lower through the descriptor ABI
  `{ ptr, i64 }`; view parameter indexing extracts the descriptor data pointer before element addressing, while
  length-aware bounds and dynamic `for ... in` lowering remain pending.
- 2026-07-17: dynamic-array descriptor layout is now pinned internally as `{ ptr, i64, i64 }`, and target layout can
  size literal LLVM structs such as view and dynamic-array descriptors. `DynamicArray<T>` lowered signatures remain
  intentionally rejected until ownership/allocation/drop invariants are implemented.
- 2026-07-17: dynamic-array lowering invariants are now pinned in smoke coverage: signatures stay disabled until a
  unique owning descriptor, allocator path, `length <= capacity` invariant, and initialized-element drop walk are
  proven. Drop declaration emission remains metadata-only under ADR-0005.
- 2026-07-17: dynamic-array runtime ABI entry points are now modeled internally as finite allocate/grow/deallocate
  calls over descriptor and `i64` scalar operands. The declarations are intentionally not emitted until construction,
  ownership, and cleanup lowering consume them.
- 2026-07-17: module prelude emission now has opt-in dynamic-array runtime declaration support, deduplicated by
  symbol, while the default operation list remains empty so ordinary lowering still emits no dynamic-array runtime
  declarations.
- 2026-07-17: refreshed pending lowering-gap wording after the nested non-generic aggregate expansion; record and
  fixed-array aggregate construction/assignment coverage is now broad enough that the remaining aggregate wording
  points to forms outside the pinned scalar, record, and fixed-array paths.
- 2026-07-17: nested non-generic record/fixed-array aggregate loop-built returns now have lowering smoke coverage:
  records containing records and records containing fixed arrays of records lower through `while`-built and fixed-array
  `for`-built return paths with caller-side nested reads.
- 2026-07-17: nested non-generic record/fixed-array aggregate final `switch` returns now have lowering smoke coverage:
  records containing records and records containing fixed arrays of records lower through switch merges and caller-side
  nested reads.
- 2026-07-17: nested non-generic record/fixed-array aggregate function control and early-return paths now have lowering
  smoke coverage: records containing records and records containing fixed arrays of records lower through final `if`,
  guard failure, deferred cleanup, and caller-side nested reads.
- 2026-07-17: nested non-generic record/fixed-array aggregate receiver-method boundaries now have lowering smoke
  coverage: records containing records and records containing fixed arrays of records cross method parameter and
  return boundaries with caller/callee nested field reads.
- 2026-07-17: nested non-generic record/fixed-array aggregate function boundaries now have lowering smoke coverage:
  records containing records and records containing fixed arrays of records cross parameter and return boundaries with
  caller/callee nested field reads.
- 2026-07-17: nested local non-generic aggregate assignment now has lowering smoke coverage: records containing records
  and records containing fixed arrays of records lower nested field writes, nested indexed field writes, and subsequent
  reads through address-backed local storage.
- 2026-07-17: stale negative lowering smoke fixtures were refreshed after boolean equality and null-safe member-call
  progress; pipeline/driver failure checks now use an intentionally unsupported `<` Bool expression, and the
  expression-emitter diagnostic check now expects the current non-`Maybe` receiver failure.
- 2026-07-17: refreshed pending lowering-gap wording after the generic aggregate coverage expansion; the stale
  generic-record parameter/return, pointer-backed, mutable-local, and fixed-array iterable gaps now point to the
  remaining broader aggregate, dynamic iterable, and backend-completeness work.
- 2026-07-17: generic aggregate lowering gap review found nested plain-function final `switch` returns were the next
  unpinned peer of existing one-level coverage; `Array<Array<Tag<UInt32>, 2>, 2>` and `Array<Tag<Tag<UInt32>>, 2>`
  now lower through final `switch` merge paths.
- 2026-07-17: underconstrained bare inline nested generic record constructor array literals in `for` iterables now
  preserve generic inference diagnostics instead of falling through to unknown lowered functions.
- 2026-07-17: bare inline nested concrete generic record constructor array literals in `for` iterables now have
  coverage: nested `Tag(...)` constructor arrays synthesize concrete item types and support nested field reads.
- 2026-07-17: nested concrete generic record fixed-array `for` iterables now have coverage:
  `Array<Array<Tag<UInt32>, 2>, 2>` loop items and `Array<Tag<Tag<UInt32>>, 2>` loop items become addressable and
  support nested field reads.
- 2026-07-17: nested concrete generic record mutable-local assignments now have coverage:
  `Array<Array<Tag<UInt32>, 2>, 2>` and `Array<Tag<Tag<UInt32>>, 2>` locals lower nested indexed field writes and
  subsequent reads.
- 2026-07-17: nested concrete generic record pointer-backed unsafe paths now have coverage:
  `Pointer<NestedArrayLog>` and `Pointer<NestedRecordLog>` lower nested generic aggregate `address_of(...)` plus
  `raw_read(...)` paths and direct pointer-backed nested field assignments.
- 2026-07-17: nested concrete generic record array plain function loop-built returns now have coverage:
  `Array<Array<Tag<UInt32>, 2>, 2>` and `Array<Tag<Tag<UInt32>>, 2>` lower through `while`-built and fixed-array
  `for`-built return paths.
- 2026-07-17: nested concrete generic record array plain function final-control and early-return paths now have
  coverage: `Array<Array<Tag<UInt32>, 2>, 2>` and `Array<Tag<Tag<UInt32>>, 2>` lower through final `if`, guard
  failure, and deferred-cleanup returns.
- 2026-07-17: nested concrete generic record array plain function boundaries now have coverage:
  `Array<Array<Tag<UInt32>, 2>, 2>` and `Array<Tag<Tag<UInt32>>, 2>` parameters and returns lower nested
  `Tag(...)` constructors plus caller/callee indexed field reads.
- 2026-07-17: nested concrete generic record array receiver method parameters now have coverage:
  `Array<Array<Tag<UInt32>, 2>, 2>` and `Array<Tag<Tag<UInt32>>, 2>` parameter contexts lower nested `Tag(...)`
  arguments and address-backed callee field reads.
- 2026-07-17: nested concrete generic record array receiver method returns now have coverage:
  `Array<Array<Tag<UInt32>, 2>, 2>` and `Array<Tag<Tag<UInt32>>, 2>` return contexts lower nested `Tag(...)`
  constructors and caller-side indexed field reads.
- 2026-07-17: concrete generic record array receiver method loop-built returns now have coverage: `while`-built and
  fixed-array `for`-built `Array<Tag<UInt32>, 2>` returns lower `Tag(...)` elements through declared method return
  context.
- 2026-07-17: concrete generic record array receiver method returns now have final-control-flow and early-return
  coverage: `Array<Tag<UInt32>, 2>` methods lower `Tag(...)` elements through final `if`, guard failure, and
  deferred-cleanup returns.
- 2026-07-16: generic record constructor receiver method loop-built returns now have expected-return-context coverage:
  `while`-built and fixed-array `for`-built values return `Tag(...)` through a declared `Tag<UInt32>` method return.
- 2026-07-16: generic record constructor receiver method early returns now have expected-return-context coverage:
  guard failure returns and deferred-cleanup returns lower `Tag(...)` through a declared `Tag<UInt32>` method return.
- 2026-07-16: generic record constructor receiver method returns now have final control-flow expected-return-context
  coverage: final `if` and `switch` arms lower `Tag(...)` through a declared `Tag<UInt32>` method return type.
- 2026-07-16: generic record constructor receiver method-call arguments now have expected-parameter-context lowering
  coverage: `receiver.take(Tag(...))` lowers when the method declares `Tag<UInt32>`.
- 2026-07-16: generic record constructor call arguments now have expected-parameter-context lowering coverage:
  `take(Tag(...))` lowers when `take` declares `Tag<UInt32>`, while scalar mismatches remain semantic diagnostics.
- 2026-07-16: direct underconstrained generic record constructor inferred `let` and `var` bindings now preserve the
  generic parameter inference diagnostic instead of reporting only broad unsupported binding messages.
- 2026-07-16: underconstrained generic record constructor diagnostics now retain template parameter metadata without
  exposing generic templates as lowerable layouts, so array literal `for` failures identify the missing generic
  parameter instead of surfacing only an unknown lowered function fallback.
- 2026-07-16: lowering context no longer exposes uninstantiated generic record templates as lowerable record layouts;
  underconstrained generic record constructor array literal `for` iterables now fail instead of falling back to a
  template-shaped `%record.Name` layout.
- 2026-07-16: CLI generic diagnostics now pin safe refusal for inline generic-record constructor array literal `for`
  iterables when repeated generic field bindings conflict, preventing the lowering path from treating an unprovable
  constructor instantiation as concrete.
- 2026-07-16: checked-in CLI coverage now pins bare inline generic-record constructor array literal `for` iterables
  across LLVM emission, object emission, direct `run`, and retained `--build` using
  `examples/local_generic_record_array_literal_for.or`.
- 2026-07-16: bare inline generic-record constructor array literals now participate in fixed-array `for` lowering when
  constructor arguments prove a single concrete instantiation: `[Box(7 as UInt32), Box(9 as UInt32)]` synthesizes
  `Box<UInt32>` layout metadata, makes each loop item addressable, and lowers `item.value`.
- 2026-07-15: concrete generic record aggregates now participate in fixed-array `for` item reads in lowering smoke
  coverage: iterating `Array<Box<UInt32>, 2>` makes each `item` addressable so `item.value` lowers inside the loop body.
- 2026-07-15: concrete generic record aggregates now participate in pointer-backed unsafe writes in lowering smoke
  coverage: `Pointer<Box<UInt32>>.value = value` and `Pointer<GenericLog>.entries[index].value = value` lower through
  the same direct pointer-backed assignment path as non-generic aggregates.
- 2026-07-15: concrete generic record aggregates now participate in pointer-backed unsafe reads in lowering smoke
  coverage: `Pointer<Box<UInt32>>.value` and `Pointer<GenericLog>.entries[index].value` lower through
  `address_of(...)`, `Pointer(...)`, and `raw_read(...)`.
- 2026-07-15: concrete generic record aggregates now cross guard/defer early-return paths in lowering smoke coverage:
  callers read fields from a guard-failure `Box<UInt32>` return and a deferred-cleanup
  `Array<Box<UInt32>, 2>` early return.
- 2026-07-15: concrete generic record aggregates now cross loop-built return paths in lowering smoke coverage: callers
  read fields from a `while`-built `Box<UInt32>` return and a `for`-built `Array<Box<UInt32>, 2>` return.
- 2026-07-15: concrete generic record aggregates now cross final control-flow return merges in lowering smoke
  coverage: callers read fields from final `if` and final `switch` functions returning `Box<UInt32>` and
  `Array<Box<UInt32>, 2>`.
- 2026-07-15: concrete generic record aggregates now cross plain function return boundaries in lowering smoke
  coverage: callers read fields from functions returning `Box<UInt32>` and `Array<Box<UInt32>, 2>` through the
  existing temporary aggregate spill/read path.
- 2026-07-15: concrete generic record aggregates now cross method-return boundaries in lowering smoke coverage:
  callers read fields from scalar methods returning `Box<UInt32>` and `Array<Box<UInt32>, 2>` through the existing
  temporary aggregate spill/read path.
- 2026-07-15: concrete generic record aggregates now cross method-parameter boundaries in lowering smoke coverage:
  scalar receiver methods read fields from `Box<UInt32>` parameters and `Array<Box<UInt32>, 2>` parameters using the
  same read-only aggregate parameter storage path as plain functions.
- 2026-07-15: concrete generic record receiver methods are now pinned in lowering smoke coverage: `extend Box<UInt32>`
  methods can read `this.value`, and direct member calls pass the monomorphized receiver through the same read-only
  aggregate parameter storage path.
- 2026-07-15: concrete generic record aggregates now cross plain function boundaries in lowering smoke coverage:
  callees read fields from `Box<UInt32>` parameters and from `Array<Box<UInt32>, 2>` parameters using the same
  read-only aggregate parameter storage path as non-generic records and fixed arrays.
- 2026-07-15: mutable fixed arrays of concrete generic records are now pinned: annotated
  `var boxes: Array<Box<UInt32>, 2>` retains source-type metadata, `boxes[0].value = ...` lowers through the mixed
  index-plus-field aggregate assignment path, and a later `boxes[0].value` read observes the stored value.
- 2026-07-15: fixed arrays of concrete generic records are now pinned: `Array<Box<UInt32>, 2>` literals materialize
  as fixed LLVM arrays of monomorphized record values, and `boxes[0].value` lowers through indexed element recovery
  followed by record-field extraction.
- 2026-07-15: nested concrete generic record lowering is now pinned: `Box<Box<UInt32>>` annotations synthesize both
  inner and outer monomorphized layouts, nested constructors materialize both aggregate values, and
  `outer.value.value` lowers through chained record-field reads.
- 2026-07-15: concrete generic record mutable-local field assignment is now pinned: annotated
  `var box: Box<UInt32>` initialization retains monomorphized source-type metadata, `box.value = ...` lowers through
  the existing aggregate assignment path, and a later `box.value` read observes the stored value.
- 2026-07-15: concrete generic record field extraction is now pinned for annotated immutable aggregate locals:
  `Box<UInt32>` constructor lowering retains source-type metadata and `box.value` lowers through the existing
  address-backed record field read path.
- 2026-07-15: lowering now synthesizes monomorphized layouts for concrete generic record types discovered from
  source annotations/signatures, emits deterministic LLVM struct declarations such as `%record.Box_UInt32_`, and
  lowers the simplest `Box<UInt32>` constructor `let` path end-to-end.
- 2026-07-15: generic record constructor lowering was pinned as an explicit unsupported aggregate-construction
  gap before the first monomorphized-layout slice: semantic analysis could recognize `Box<UInt32>` constructor
  use while LLVM lowering still rejected the concrete generic `let` type.
- 2026-07-15: fixed-array `for` iterable lowering audit confirmed helper-returned, scalar-method-returned,
  record-method-returned, member-receiver method-returned, nested record-backed, indexed record-field, and
  ternary-selected fixed-array sources are implemented; lowering smoke now pins helper-returned plus scalar-method
  returned fixed-array iterables end-to-end.
- 2026-07-15: loop-nested branch-local `defer` cleanup replay now covers record-receiver `Unit` member-call
  statements with signed negative `Int32` ternary argument lowering and unsigned negative `UInt32` ternary argument
  rejection for `while` body `if`/`continue` and block-arm `switch`/`break` paths.
- 2026-07-15: statement-level `if` and block-arm `switch` branch-local `defer` cleanup replay now covers
  record-receiver `Unit` member-call statements with signed negative `Int32` ternary argument lowering and unsigned
  negative `UInt32` ternary argument rejection.
- 2026-07-15: `for` continue and `repeat` break `defer` cleanup replay now cover record-receiver `Unit` member-call
  statements with signed negative `Int32` ternary argument lowering and unsigned negative `UInt32` ternary argument
  rejection.
- 2026-07-15: nested `unsafe` block `defer` cleanup replay now covers record-receiver `Unit` member-call statements
  with signed negative `Int32` ternary argument lowering and unsigned negative `UInt32` ternary argument rejection
  across loop `break` and loop `continue`.
- 2026-07-15: early-exit `defer` cleanup replay now covers record-receiver `Unit` member-call statements with signed
  negative `Int32` ternary argument lowering and unsigned negative `UInt32` ternary argument rejection across explicit
  `return`, loop `break`, and loop `continue`.
- 2026-07-15: `defer` cleanup replay now covers record-receiver `Unit` member-call statements with signed negative
  `Int32` ternary argument lowering and unsigned negative `UInt32` ternary argument rejection.
- 2026-07-15: statement-level `if`/`switch` record-receiver `Unit` member-call statement paths now cover signed
  negative `Int32` argument lowering and unsigned negative `UInt32` argument rejection.
- 2026-07-15: `repeat` and `for` record-receiver `Unit` member-call statement paths now cover signed negative
  `Int32` ternary argument lowering and unsigned negative `UInt32` ternary argument rejection.
- 2026-07-15: scoped record-receiver `Unit` member-call statement paths now cover signed negative `Int32` ternary
  argument lowering and unsigned negative `UInt32` ternary argument rejection inside `while`, `guard`, and `unsafe`.
- 2026-07-15: record-receiver `Unit` member-call statement argument paths now cover signed negative `Int32`
  direct and ternary argument lowering plus unsigned negative `UInt32` direct and ternary argument rejection.
- 2026-07-15: final `if`/`switch` record-receiver member-call argument paths now cover signed negative `Int32`
  argument lowering and unsigned negative `UInt32` argument rejection.
- 2026-07-15: record-receiver member-call argument paths now cover signed negative `Int32` ternary argument
  lowering through aggregate receiver method calls and unsigned negative `UInt32` ternary argument rejection.
- 2026-07-14: null-safe member-call argument paths now cover signed negative `Int32` ternary argument
  lowering through the null-safe call merge and unsigned negative `UInt32` ternary argument rejection.
- 2026-07-14: scalar member `Unit` call statement argument paths now cover signed negative `Int32` ternary argument
  lowering into the discarded method-call operand and unsigned negative `UInt32` ternary argument rejection.
- 2026-07-14: direct `Unit` call statement argument paths now cover signed negative `Int32` ternary argument lowering
  into the discarded call operand and unsigned negative `UInt32` ternary argument rejection.
- 2026-07-14: `unsafe` fixed-array element assignment paths now cover signed negative `Int32` ternary RHS lowering and
  unsigned negative `UInt32` ternary RHS rejection inside the unsafe block, completing the scoped assignment wrapper slice.
- 2026-07-14: `guard ... else` record-field assignment paths now cover signed negative `Int32` ternary RHS lowering
  and unsigned negative `UInt32` ternary RHS rejection inside the failure block.
- 2026-07-14: `repeat` loop record-field assignment paths now cover signed negative `Int32` ternary RHS lowering and
  unsigned negative `UInt32` ternary RHS rejection inside the loop body.
- 2026-07-14: `for` loop fixed-array element assignment paths now cover signed negative `Int32` ternary RHS lowering
  and unsigned negative `UInt32` ternary RHS rejection inside the loop body.
- 2026-07-14: explicit same-target casts now lower nested expressions, preserving parsed ternary RHS casts in
  assignment contexts; `while` loop record-field assignments cover signed negative `Int32` ternary lowering and
  unsigned negative `UInt32` ternary rejection inside the loop body.
- 2026-07-14: fixed-array literal method returns now cover signed negative `Int32` ternary arm lowering through the
  aggregate method return ABI and unsigned negative `UInt32` ternary arm rejection.
- 2026-07-14: record-constructor method returns now cover signed negative `Int32` ternary arm lowering through the
  aggregate method return ABI and unsigned negative `UInt32` ternary arm rejection.
- 2026-07-14: remaining ternary negative-cast coverage audit found method-return aggregate ternaries are the next
  highest-value slice: loop/scoped assignment wrappers mostly rewrap already-covered assignment RHS lowering, while
  aggregate method returns combine method emission, aggregate return ABI shape, and ternary merge behavior.
- 2026-07-14: fixed-array element assignment RHS paths now cover signed negative `Int32` ternary arm lowering through
  the merged assignment value and unsigned negative `UInt32` arm rejection.
- 2026-07-14: record-field assignment RHS paths now cover signed negative `Int32` ternary arm lowering through the
  merged assignment value and unsigned negative `UInt32` arm rejection.
- 2026-07-14: fixed-array element call-argument paths now cover signed negative `Int32` ternary arm lowering through
  array construction, element extraction, and the final direct-call operand, plus unsigned negative `UInt32` arm rejection.
- 2026-07-14: record-field aggregate call-argument paths now cover signed negative `Int32` ternary arm lowering through
  record construction, field extraction, and the final direct-call operand, plus unsigned negative `UInt32` arm rejection.
- 2026-07-14: scalar member-call ternary argument paths now cover signed negative `Int32` arm lowering into the merged
  method-call operand and unsigned negative `UInt32` arm rejection.
- 2026-07-14: direct-call ternary argument paths now cover signed negative `Int32` arm lowering into the merged call
  operand and unsigned negative `UInt32` arm rejection.
- 2026-07-14: scalar ternary return paths now cover signed negative `Int32` arm lowering and unsigned negative `UInt32`
  arm rejection, closing the first audited `?:` negative-cast carrier gap.
- 2026-07-14: negative-cast lowering coverage audit found the next highest-value missing slice is ternary `?:`
  expression carriers: existing tests cover general ternary lowering plus signed/unsigned negative casts through returns,
  methods, calls, aggregate access, and aggregate assignments, but not signed negative ternary arms or unsigned negative
  rejection through ternary arms.
- 2026-07-14: aggregate assignment control-flow smoke tests now share record-field and array-element signed assertion
  helpers, matching the call-argument helper pattern while keeping source fixtures explicit.
- 2026-07-14: record-field and array-element assignment RHS paths now have paired `if`/`switch` signed negative
  lowering and unsigned negative rejection coverage.
- 2026-07-14: aggregate-access final control-flow call-argument smoke tests now share record-field and array-element
  signed assertion helpers, preserving explicit source fixtures while reducing repeated IR-shape checks.
- 2026-07-14: final `if`/`switch` call-argument paths now cover signed negative values flowing through record-field
  and array-element arguments plus unsigned negative rejection for the same aggregate access forms.
- 2026-07-14: direct-call and member-call final control-flow argument smoke tests now share a named signed negative
  argument assertion helper while keeping direct/member call prefixes and source fixtures explicit.
- 2026-07-14: final `if`/`switch` direct-call return paths now cover signed negative argument lowering and unsigned
  negative argument rejection for ordinary scalar function calls.
- 2026-07-14: final `if`/`switch` member-call return paths now cover signed negative argument lowering and unsigned
  negative argument rejection for scalar receiver methods.
- 2026-07-14: control-flow method-return lowering smoke assertions now share named helpers for final `if`/`switch`
  block shape plus signed scalar and aggregate method return shape, preserving existing coverage with less repetition.
- 2026-07-14: aggregate-valued method control flow now has signed negative cast lowering and unsigned negative cast
  rejection coverage for final `if`/`switch` record-constructor and array-literal return paths.
- 2026-07-14: value-producing method control flow now has signed negative cast lowering and unsigned negative cast
  rejection coverage for final `if` and `switch` scalar return paths.
- 2026-07-14: negative method-return smoke coverage now uses named helpers for method definition fragments and
  aggregate insertion fragments, preserving scalar, record-receiver, and aggregate-valued method coverage while
  reducing repeated substring checks.
- 2026-07-14: aggregate-valued method bodies now have signed negative cast lowering and unsigned negative cast
  rejection coverage for record constructor returns and fixed-array literal returns.
- 2026-07-14: record receiver method bodies now have signed negative `Int32` return lowering and unsigned negative
  `UInt32` return rejection coverage for supported non-generic record layouts.
- 2026-07-14: scalar method bodies now have signed negative `Int32` return lowering and unsigned negative `UInt32`
  return rejection coverage, extending negative cast checks beyond top-level functions.
- 2026-07-14: negative call-argument smoke coverage now uses named assertion helpers for lowered signed `Int32`
  temporary operands and null-safe member-call diagnostic/result fragments, preserving direct/member/null-safe coverage
  while reducing duplicated substring checks.
- 2026-07-14: null-safe member-call arguments now have signed negative cast lowering and unsigned negative cast
  rejection coverage through the driver LLVM smoke path.
- 2026-07-14: scalar member-call arguments now have signed negative cast lowering and unsigned negative cast rejection
  coverage for both value-returning calls and `Unit` statement calls.
- 2026-07-14: aggregate-derived call arguments now have signed negative cast lowering and unsigned negative cast
  rejection coverage for record-field and fixed-array element reads.
- 2026-07-14: negative aggregate cast smoke coverage now uses shared local assertion helpers for repeated signed
  lowering and unsigned rejection checks, preserving coverage while reducing duplicated assertions.
- 2026-07-14: scoped aggregate assignment now has signed negative cast lowering and unsigned negative cast rejection
  coverage across `guard ... else` and `unsafe` block statement paths.
- 2026-07-14: loop-body aggregate assignment now has signed negative cast lowering and unsigned negative cast rejection
  coverage across `while`, `for`, and `repeat` statement paths.
- 2026-07-14: branch-local aggregate assignment now has signed negative cast lowering and unsigned negative cast
  rejection coverage across `if` record-field and `switch` fixed-array element paths.
- 2026-07-14: aggregate field/index assignment now has signed negative cast lowering coverage and unsigned negative
  cast rejection coverage for record fields and fixed-array elements.
- 2026-07-14: unsigned negative integer casts now have aggregate rejection coverage for record fields and fixed-array
  elements, preserving the targeted `negative value to UInt32` diagnostic detail.
- 2026-07-14: signed negative integer casts now have aggregate construction/extraction coverage for record fields and
  fixed-array elements.
- 2026-07-14: signed negative integer casts now have explicit return-expression and call-argument lowering coverage in
  addition to `let`/`var` initializer coverage.
- 2026-07-14: unsigned negative integer casts such as `-1 as UInt32` remain rejected with a targeted
  `unsupported cast: negative value to UInt32` lowering diagnostic.
- 2026-07-14: signed unary integer operands now lower inside explicit cast contexts such as `-27 as Int32`, unblocking
  negative signed integer `let`/`var` initializers and signed compound-assignment fixtures that start negative.
- 2026-07-14: signed integer compound assignment smoke coverage now pins `/=` and `%=` to LLVM `sdiv` and `srem`,
  matching signed expression lowering while preserving direct load/compute/store assignment lowering.
- 2026-07-14: compound assignment lowering now rejects non-integer targets with a dedicated diagnostic before
  emitting arithmetic, covering both mutable local `Bool` and aggregate `Bool` field targets.
- 2026-07-14: compound assignment tokens and statements now parse for the EBNF-listed `+=`, `-=`, `*=`, `/=`, and
  `%=` forms; mutable-local and supported aggregate target lowering now emits direct target-pointer
  load/compute/store sequences without re-evaluating member/index assignment targets.
- 2026-07-14: unsupported unary negation contexts now fail with `unsupported operator: -` diagnostics instead of
  falling through generic unsupported-expression reporting, with unsigned integer and boolean return-expression
  regression coverage.
- 2026-07-14: signed integer unary negation now lowers for fixed-width `Int*` operands as LLVM `sub 0, value`, with
  `tour_05_bindings_operators.or` covering `-value`; unsigned negation remains intentionally unsupported pending an
  explicit overflow/wrapping policy.
- 2026-07-14: integer modulo now lowers for fixed-width integer operands, emitting unsigned `urem` and signed `srem`;
  `tour_05_bindings_operators.or` now exercises `%` through backend example coverage.
- 2026-07-14: boolean equality and inequality now lower directly as `icmp eq/ne i1`, while unsupported boolean
  relational operators remain rejected with explicit unsupported-operator diagnostics.
- 2026-07-14: non-void null-safe member-call statements now lower by reusing the null-safe expression path and
  discarding the produced `Maybe<T>` value; void-returning null-safe member-call statements remain unsupported until a
  `Maybe<Unit>` ABI policy is accepted.
- 2026-07-14: void-returning null-safe member-call statements gained a dedicated `Maybe<Unit>` ABI diagnostic before
  statement-only tag-control lowering replaced that diagnostic on 2026-08-31.
- 2026-07-05: source-type recovery now propagates through ternary expressions when both branches have the same source
  type, allowing fixed-array `for` iterables selected by `?:`; `local_ternary_array_for.or` pins backend validation.
- 2026-07-05: source-type recovery now recognizes lowerable explicit casts and homogeneous explicitly typed array
  literals, enabling ternary-selected fixed-array literal `for` iterables; `local_ternary_array_literal_for.or` pins
  backend validation.
- 2026-07-05: source-type recovery now recognizes record constructor calls as their record source type, enabling
  ternary-selected fixed-array record literal `for` iterables; `local_ternary_record_array_literal_for.or` pins backend
  validation.
- 2026-07-05: inferred `let`/`var` initializer metadata now delegates to shared expression source-type recovery before
  falling back to LLVM type reconstruction, preserving pointee-aware `raw_offset` bindings for later unsafe intrinsic
  lowering.
- 2026-07-05: initializer source-type recovery now lives in the shared source-query component instead of as a private
  statement-emitter helper, so expression and binding metadata recovery share one API.
- 2026-07-05: shared source-type queries now recover value-producing final `if`/`switch` statement result types when
  all branches resolve to the same source type, including branch-local inferred aggregate bindings.
- 2026-07-05: shared source-type queries now recover `Pointer<T>` from the bounded `Pointer(address_of(value))`
  constructor shape when the addressed value has a known source type, preserving pointee metadata for inferred unsafe
  intrinsic bindings.
- 2026-07-05: source-type recovery now pins the composed `raw_offset(Pointer(address_of(value)), n)` path, preserving
  the recovered `Pointer<T>` pointee through direct offset chains without requiring an intermediate annotated binding.
- 2026-07-05: direct function-call arguments now have regression coverage for
  `raw_offset(Pointer(address_of(value)), n)`, ensuring pointee metadata survives into expected `Pointer<T>` parameters.
- 2026-07-05: receiver-aware member-call arguments now have matching regression coverage for
  `raw_offset(Pointer(address_of(value)), n)`, ensuring the explicit receiver path preserves expected pointer pointees.
- 2026-06-26: the pthread-backed concurrency runtime now invokes the optional spawn cleanup callback after entry
  completion and on spawn setup failure; direct ABI smoke coverage pins post-entry cleanup for joined and abandoned
  handles.
- 2026-06-26: removed the accidental C runtime/test translation units; the concurrency runtime is now C++23 with
  explicit `extern "C"` ABI exports for generated LLVM calls.
- 2026-06-26: added deterministic direct ABI smoke coverage for spawn setup failure cleanup through a test-only
  runtime seam.
- 2026-06-26: scalar task/thread lowering now emits deterministic private cleanup thunks for captured environments and
  passes them through the runtime cleanup callback slot; the thunk body is currently a no-op pending owned-capture drop
  lowering.
- 2026-06-26: added lowering smoke coverage that no-capture scalar task/thread expressions still pass `ptr null` for
  the runtime cleanup slot and do not emit unnecessary cleanup thunks.
- 2026-06-26: concurrency planning now records cleanup drop candidates for non-scalar captured environment fields;
  current cleanup thunk emission remains metadata-only/no-op until owned-capture drop lowering exists.
- 2026-06-26: target-layout sizing now resolves named record LLVM types through the lowering context, so aggregate
  capture environments can report concrete byte sizes instead of falling back to zero for known records.
- 2026-06-26: added lowering smoke coverage for record-returning scalar task/thread bodies, pinning context-sized
  `%record.*` result storage and runtime result-size operands.
- 2026-06-26: cleanup thunks now compute deterministic field addresses for non-scalar cleanup-candidate captures,
  giving future owned-capture drop lowering a concrete insertion point while remaining no-op for drops today.
- 2026-06-26: cleanup candidate plans now carry deterministic type-specific drop symbol names, surfaced in cleanup
  thunk comments without emitting drop calls yet.
- 2026-06-26: added lowering smoke coverage that cleanup candidate drop symbols remain metadata-only today: aggregate
  cleanup thunks may mention planned `__orison_drop.*` symbols in comments, but must not declare or call them until
  drop semantics are accepted.
- 2026-06-26: module prelude emission now has an explicit disabled-by-default drop declaration seam for future
  `__orison_drop.<Type>` declarations, with smoke coverage proving planned declarations do not emit unless explicitly
  enabled.
- 2026-06-26: LLVM IR emission now discovers cleanup-candidate drop declarations end-to-end as disabled metadata, and
  lowering smoke coverage pins both the discovered `__orison_drop.Payload` symbol and the absence of emitted drop ABI.
- 2026-06-26: lowering metadata scans now share one syntax traversal helper for runtime-symbol discovery and disabled
  drop-declaration discovery, reducing duplicated recursion without changing generated IR.
- 2026-06-26: added dedicated syntax traversal smoke coverage for assignment targets, switch patterns/cases, nested
  task/thread bodies, `await`, `.join()`, implementation methods, and extension methods.
- 2026-06-26: planned drop declarations now retain source type and concurrency expression line metadata, giving future
  diagnostics a precise discovery site without emitting drop declarations or calls.
- 2026-06-26: added a pure formatter for planned drop declaration metadata so future diagnostics can reuse a stable
  message shape without wiring it into normal compilation yet.
- 2026-06-26: expanded lowering smoke coverage for multiple aggregate captures so planned drop metadata now pins
  per-type symbol discovery, shared discovery lines, and metadata-only IR behavior for more than one capture.
- 2026-06-26: added same-type aggregate capture coverage proving planned drop declarations dedupe per drop symbol while
  cleanup thunks still retain one cleanup candidate per captured environment field.
- 2026-06-26: factored planned drop declaration deduplication into a shared helper so future metadata producers can
  reuse the pinned one-entry-per-drop-symbol behavior.
- 2026-06-27: split planned drop metadata types and helpers out of module prelude into a dedicated lowering module so
  future diagnostics and ownership/drop planning can reuse them without depending on prelude emission.
- 2026-06-27: renamed the planned drop metadata type to `PlannedDropDeclaration`, removing the outdated prelude-specific
  name now that the helper lives in a general lowering metadata module.
- 2026-06-27: aligned planned-drop local and parameter naming with `PlannedDropDeclaration` so prelude emission and
  concurrency metadata collection no longer use stale generic drop-declaration wording.
- 2026-06-27: added dedicated drop metadata smoke coverage for planned-drop formatting and deduplication, keeping
  module prelude smoke focused on declaration emission behavior.
- 2026-06-27: added a planned-drop reporting seam on lowering results so diagnostics/tooling can inspect formatted
  drop metadata without changing the normal diagnostic stream or emitted LLVM IR.
- 2026-06-27: added an explicit `orisonc --planned-drops <file>` inspection command that prints planned-drop metadata
  reports while leaving normal compile, run, and LLVM/object emission output unchanged.
- 2026-06-29: expanded `orisonc --planned-drops` smoke coverage for multiple aggregate captures and same-type capture
  deduplication, matching the lower-level planned-drop metadata guarantees through the CLI inspection path.
- 2026-06-29: split planned-drop metadata into per-cleanup-site actions plus deduped declaration metadata, preserving
  metadata-only IR behavior while giving future owned-drop lowering concrete cleanup action records.
- 2026-06-29: added a dedicated planned-drop action report formatter on lowering results so future cleanup/drop lowering
  can inspect per-capture field actions separately from deduped declaration reports.
- 2026-06-29: added explicit `orisonc --planned-drop-actions <file>` CLI inspection for per-cleanup-site planned drop
  actions, mirroring `--planned-drops` while preserving normal compilation output.
- 2026-06-29: shared driver report-line rendering between `--planned-drops` and `--planned-drop-actions`, keeping both
  explicit inspection commands behaviorally aligned without changing their output.
- 2026-06-29: added metadata-only drop cleanup plans to concurrency cleanup thunks, preserving per-field planned drop
  actions at the thunk boundary while still avoiding emitted drop calls.
- 2026-06-29: added a focused formatter for concurrency drop cleanup plans so thunk-scoped planned drop metadata can be
  inspected separately from global planned-drop action reports.
- 2026-06-29: modeled drop-call emission eligibility on concurrency drop cleanup plans, defaulting it to disabled so
  cleanup thunks remain metadata-only while future owned-drop lowering has an explicit switch.
- 2026-06-29: added an isolated smoke-only cleanup thunk emission seam that manually enables planned drop calls and pins
  the guarded LLVM call shape without enabling drop calls through normal lowering.
- 2026-06-29: strengthened CLI `emit-llvm` smoke coverage for aggregate thread captures so normal compilation must keep
  cleanup thunk drop actions metadata-only, with no emitted drop declarations or calls.
- 2026-06-29: replaced the raw cleanup drop-call flag with an explicit declaration-gated eligibility helper; smoke
  coverage now proves drop calls only enable when every cleanup action has a matching emitted drop declaration.
- 2026-06-29: added an internal allowlist-based drop declaration producer and combined smoke coverage proving emitted
  drop declarations and authorized cleanup thunk calls line up for an explicit test payload type.
- 2026-06-29: added an explicitly test-only LLVM emission option that wires the drop declaration allowlist through
  module emission, preserving normal metadata-only output while integration smoke coverage exercises declaration plus
  cleanup-call IR.
- 2026-06-30: added negative integration smoke coverage for mixed aggregate cleanup actions, proving a partial
  declaration allowlist may emit one declaration but still does not enable any calls for that cleanup thunk.
- 2026-06-30: added a drop cleanup authorization report seam that identifies missing emitted drop declarations per
  cleanup action, giving future diagnostics/tooling an explanation for blocked cleanup-call emission.
- 2026-06-30: exposed drop cleanup authorization blockers through `orisonc --drop-cleanup-authorization <file>`, keeping
  normal compilation output unchanged while matching the existing planned-drop inspection style.
- 2026-06-30: made drop cleanup authorization reports cleanup-site aware, so CLI blocker reports now include the actual
  generated cleanup thunk symbol instead of only a module-wide summary.
- 2026-06-30: accepted ADR-0005 to pin owned-drop semantics and ABI gating direction: normal lowering remains
  metadata-only until source-level drop semantics and emitted finite declarations are accepted together.
- 2026-06-30: added a neutral semantic drop model scaffold for future source-derived drop implementations and planned
  drop sites without adding parser syntax or changing normal lowering behavior.
- 2026-06-30: semantic analysis now records metadata-only planned drop sites for owned source-declared bindings at
  scope exit, excluding scalar, shared/exclusive, pointer, address, receiver, constant, and concurrency-handle bindings.
- 2026-06-30: added a semantic planned-drop report path and `orisonc --semantic-planned-drops <file>` so source-derived
  drop sites can be inspected without running lowering or enabling LLVM drop declarations/calls.
- 2026-06-30: added `orisonc --semantic-drop-resolution <file>` as an analyze-only report that marks semantic planned
  drop sites missing until source-derived, proven drop implementations exist.
- 2026-06-30: extended the internal semantic drop implementation representation with origin and finite body-summary
  metadata so future source-derived drop bodies can be modeled without adding source syntax or lowering authorization.
- 2026-06-30: added an explicitly test-only semantic drop implementation injection path for analyze-only pipeline
  coverage, proving semantic resolution can report both resolved and missing drop sites without exposing source syntax.
- 2026-06-30: added mixed semantic drop-resolution coverage where a test-only implementation resolves one owned source
  type while another owned type remains missing, keeping partial readiness visible before source syntax exists.
- 2026-06-30: added a pure semantic drop-resolution summary helper that groups resolved and missing planned drop sites
  by source type and ABI symbol for future diagnostics.
- 2026-06-30: exposed semantic drop-resolution summary lines on the analyze-only pipeline result, while keeping CLI
  output unchanged pending an explicit inspection-command decision.
- 2026-06-30: added `orisonc --semantic-drop-summary <file>` as an explicit analyze-only inspection command for
  grouped semantic drop-resolution counts.
- 2026-06-30: added a pure internal semantic collector for source-derived drop implementation candidates, including
  stable first-candidate wins deduplication and finite-body proof preservation.
- 2026-06-30: threaded source-derived drop implementation candidates through the analyze-only pipeline's test-only
  options so candidate metadata can drive semantic drop resolution without adding syntax or lowering authorization.
- 2026-06-30: added an analyze-only semantic drop implementation report on pipeline results so diagnostics can inspect
  the internal implementations considered for resolution.
- 2026-07-01: added analyze-only discovery provenance to semantic drop implementation report lines, distinguishing
  explicit test injection from candidate collection without changing source syntax or resolution behavior.
- 2026-07-01: added semantic drop diagnostic classification for unresolved planned drop sites, distinguishing missing
  implementation discovery from discovered-but-unproven implementations in analyze-only pipeline results.
- 2026-07-01: exposed semantic drop diagnostics through `orisonc --semantic-drop-diagnostics <file>` as an explicit
  analyze-only inspection command while keeping normal compile, build, run, and LLVM output unchanged.
- 2026-07-01: added a pure semantic extractor for source-derived drop implementation candidates from existing parsed
  `implements Drop for Type` metadata with a `drop` method, leaving finite proof and pipeline wiring as future work.
- 2026-07-01: threaded parsed source-derived drop implementation candidates through analyze-only pipeline reports so
  semantic drop diagnostics can distinguish discovered-but-unproven source metadata from undiscovered implementations.
- 2026-07-01: added a conservative finite-body proof scaffold for parsed source-derived drop implementations; all
  parsed bodies remain unproven until explicit proof rules are accepted and tested.
- 2026-07-01: added the first narrow parsed drop finite-body proof rule: empty drop bodies and naked-return-only drop
  bodies are semantically proven finite, still without authorizing LLVM drop declarations or calls.
- 2026-07-01: added driver smoke coverage proving semantically proven parsed drop implementations still do not emit
  `__orison_drop.*` declarations or calls in normal LLVM output.
- 2026-07-01: added an analyze-only semantic drop lowering-authorization report that distinguishes semantic planning
  resolution from blocked LLVM drop emission while source drop lowering remains unaccepted.
- 2026-07-01: exposed semantic drop lowering authorization through
  `orisonc --semantic-drop-lowering-authorization <file>` as an explicit analyze-only inspection command.
- 2026-07-01: added an internal semantic drop lowering authorization transition object requiring both semantic proof
  and an explicit source-drop-lowering gate, with the gate disabled by default.
- 2026-07-01: threaded structured semantic drop lowering authorizations into the lowering-facing metadata path while
  leaving the source-drop-lowering gate disabled and generated LLVM IR unchanged.
- 2026-07-01: connected semantic drop lowering authorizations to cleanup authorization reports so blocked cleanup thunks
  distinguish disabled semantic/source lowering gates from missing emitted drop ABI declarations.
- 2026-07-01: added a pure bridge from authorized semantic drop lowering sites to planned drop declarations, preserving
  disabled-by-default behavior while current source-drop-lowering authorizations remain blocked.
- 2026-07-01: added lowering smoke coverage for explicitly authorized semantic drop metadata, proving declarations can
  appear from semantic authorization while cleanup calls still require full per-thunk authorization.
- 2026-07-01: added a lowering/pipeline report seam for emitted drop declarations so tooling can inspect
  source-derived declaration readiness separately from cleanup action readiness.
- 2026-07-01: added an internal drop readiness snapshot that groups semantic drop authorization, emitted declaration
  readiness, and cleanup authorization readiness for future diagnostics.
- 2026-07-01: added `orisonc --drop-readiness <file>` as an explicit debug inspection command for the internal drop
  readiness snapshot while preserving normal compile/run output.
- 2026-07-01: added `tests/fixtures/drop_readiness.or` as a stable checked-in source for `--drop-readiness` CLI smoke
  coverage instead of relying only on temporary fixtures.
- 2026-07-02: extended pipeline smoke coverage to pin the checked-in `drop_readiness.or` fixture below the CLI through
  `CompilePipeline::emit_llvm` readiness snapshot reports.
- 2026-07-02: added a pure drop readiness summary helper and report that count authorized/blocked semantic drops,
  emitted declarations, and authorized/blocked cleanup sites for future compact diagnostics.
- 2026-07-02: exposed `orisonc --drop-readiness-summary` as an explicit diagnostics-only CLI command for the compact
  drop readiness counts while leaving detailed `--drop-readiness` output unchanged.
- 2026-07-02: added CLI smoke coverage proving `--drop-readiness-summary` propagates lowering failures with no stdout,
  matching the other diagnostics-only inspection commands.
- 2026-07-02: added pipeline smoke coverage proving drop readiness snapshot and summary reports remain empty when LLVM
  emission fails before readiness aggregation.
- 2026-07-02: consolidated driver smoke failure assertions for diagnostics/report commands that must fail with no
  stdout and an expected stderr diagnostic.
- 2026-07-02: extended the shared driver smoke failure helper to nearby scalar aggregate-assignment lowering
  diagnostics so failure-shape checks stay consistent.
- 2026-07-02: routed parse-failure smoke helpers through the same no-stdout failure assertion while keeping
  object-write and host-link failures explicit.
- 2026-07-02: added `orisonc --emitted-drops <file>` as a diagnostics-only CLI inspection command for emitted drop
  declaration reports; normal sources still report none until drop lowering is accepted.
- 2026-07-02: added a drop readiness relation report and `orisonc --drop-readiness-relations <file>` to correlate
  cleanup sites with semantic blockers, emitted declarations, and missing declarations without changing normal output.
- 2026-07-02: factored diagnostics-only driver report command routing through shared analyze/LLVM report helpers to
  reduce copy/paste across planned-drop, semantic-drop, and drop-readiness inspection commands.
- 2026-07-02: consolidated driver smoke single-file command wrappers through one helper while preserving named wrappers
  for readable call sites.
- 2026-07-02: expanded drop readiness relation reports with per-symbol semantic blocker and missing declaration detail
  lines so blocked cleanup sites identify the exact capture/type requiring future drop readiness work.
- 2026-07-03: added `tests/fixtures/drop_readiness_multi.or` so multi-capture blocked readiness relation output is
  pinned through checked-in pipeline and CLI smoke coverage.
- 2026-07-03: replaced the overlapping temporary multi-drop CLI smoke source with the checked-in
  `drop_readiness_multi.or` fixture for planned-drop, action, and cleanup-authorization report coverage.
- 2026-07-03: expanded pipeline smoke coverage for `drop_readiness_multi.or` to pin planned-drop, action,
  cleanup-authorization, readiness snapshot, and readiness summary reports below the CLI.
- 2026-08-01: removed the pipeline-level drop-readiness summary report vector; pipeline consumers now render summary
  report text from typed `DropReadinessSummary` state.
- 2026-08-01: removed the pipeline-level drop-readiness snapshot report vector; pipeline consumers now render snapshot
  report text from typed `DropReadinessSnapshot` state.
- 2026-08-01: removed the pipeline-level drop-readiness relation report vector; pipeline consumers now render relation
  report text from typed `DropReadinessSnapshot` state.
- 2026-08-01: removed the pipeline-level drop-readiness blocker report vector; pipeline consumers now render blocker
  report text from typed `DropReadinessBlockerSummary` state.
- 2026-08-01: removed the pipeline-level drop-readiness source-correlation report vector; pipeline consumers now render
  source-correlation report text from typed `DropReadinessSnapshot` state.
- 2026-07-03: replaced the remaining single-capture planned-drop/readiness temporary CLI smoke source with the
  checked-in `drop_readiness.or` fixture and removed redundant fixture-only readiness assertions.
- 2026-07-03: isolated `orison_driver_smoke` generated temp files under a per-process `TMPDIR`, preventing direct
  binary and CTest wrapper invocations from deleting or overwriting each other's fixed temp filenames.
- 2026-07-04: isolated `orison_pipeline_smoke` generated temp files under a per-process `TMPDIR` as well, removing
  the same direct binary versus CTest wrapper race for pipeline smoke fixtures.
- 2026-07-04: isolated `orisonc_cli_smoke` generated source/object/executable files under a per-process `TMPDIR`,
  covering the shell-out CLI smoke surface with the same concurrent-run protection.
- 2026-07-04: isolated `orison_module_parser_smoke` generated parser fixtures under a per-process `TMPDIR`, removing
  fixed-name parser fixture races for concurrent direct and CTest runs.
- 2026-07-04: isolated `orison_semantics_smoke` generated semantic-analysis fixtures under a per-process `TMPDIR`,
  extending fixed-temp race protection to the largest generated-fixture smoke binary.
- 2026-07-04: isolated `orison_lowering_smoke` generated lowering fixtures and object output under a per-process
  `TMPDIR`, matching the parser and semantic smoke isolation pattern.
- 2026-07-04: isolated `orison_statement_emitter_smoke` under a per-process `TMPDIR`, covering its generated statement
  lowering fixture.
- 2026-07-04: isolated `orison_function_emitter_smoke` generated function-lowering fixtures under a per-process
  `TMPDIR`.
- 2026-07-05: isolated `orison_expression_emitter_smoke` under a per-process `TMPDIR`, covering its generated
  expression lowering fixture.
- 2026-07-05: isolated `orison_control_flow_emitter_smoke` under a per-process `TMPDIR`, covering its generated final
  control-flow lowering fixture.
- 2026-07-05: isolated `orison_examples_smoke` under a per-process `TMPDIR`, covering its generated example-boundary
  validation fixtures.
- 2026-07-05: isolated `orison_host_linker_smoke` under a per-process `TMPDIR`, covering its generated executable and
  host-link temporary object path.
- 2026-07-05: isolated `orison_lexer_smoke` under a per-process `TMPDIR`, covering its generated keyword/token fixture.
- 2026-07-05: isolated `orison_canonical_pipeline_smoke` under a per-process `TMPDIR`, covering retained
  object/executable outputs plus driver-created temporary link artifacts.
- 2026-07-05: isolated `orison_concurrency_plan_smoke` under a per-process `TMPDIR`, covering its generated
  concurrency-planning fixture.
- 2026-07-05: added `orison_smoke_temp_isolation_guard` so CTest now fails if any smoke source uses
  `std::filesystem::temp_directory_path()` without first setting `TMPDIR`.
- 2026-06-26: added direct runtime ABI smoke coverage for pthread-backed thread join, task await, destroy-after-sync,
  and abandoned-handle destroy waiting behavior.
- 2026-06-26: added `examples/concurrency_thread_main.or` as a checked-in runnable scalar thread/join demo and promoted
  it into canonical compile/link/run smoke coverage.
- 2026-06-26: added `examples/concurrency_task_main.or` as a checked-in runnable scalar task/await demo and promoted it
  into canonical compile/link/run smoke coverage.
- 2026-06-25: host linking now includes a minimal pthread-backed concurrency runtime archive that resolves the accepted
  task/thread/await/join/destroy/spawn-failed ABI, allowing scalar task programs to link and execute through
  `orisonc run`.
- 2026-06-25: scalar task lowering now reuses the thread path for capture environments, result storage, entry thunks,
  spawn failure checks, abandoned-handle cleanup, and `await` result loads; `async function` lowering is still a narrow
  scalar backend admission rule rather than a real async ABI or suspension model.
- 2026-06-25: scalar thread spawn lowering now checks the returned handle for `null` and branches to
  `__orison_concurrency_spawn_failed()` plus `unreachable` before any join or abandoned-handle cleanup can observe the
  binding.
- 2026-06-25: abandoned scalar thread handles that reach a normal lowered function return without `.join()` now emit
  `__orison_concurrency_handle_destroy(handle)` before returning, without loading a result value.
- 2026-06-25: scalar `.join()` cleanup now emits `__orison_concurrency_handle_destroy(handle)` after loading the joined
  thread result, making successfully joined handles explicitly released.
- 2026-06-25: scalar `.join()` expressions for lowered thread bindings now emit `__orison_thread_join(handle)`, load the
  typed result from compiler-owned result storage, and return that value through ordinary expression lowering.
- 2026-06-25: scalar `thread` let-bindings now emit private entry thunks that load captures from the planned
  environment, lower the final scalar body expression, and store into compiler-owned result storage; spawn calls now
  pass the thunk pointer instead of `null`.
- 2026-06-25: scalar `thread` let-bindings now lower the planned capture environment allocation, capture stores, result
  storage allocation, and `__orison_thread_spawn(..., i64 result_size, ...)` call shape.
- 2026-06-25: concurrency planning now sizes capture environments and result storage through the lowering target
  layout helper; the first scalar `Int64` task/thread plans record 8-byte environments and 8-byte result storage.
- 2026-06-25: concurrency planning now records concrete LLVM capture-environment type strings, capture field indexes,
  and result-storage type strings.
- 2026-06-25: concurrency lowering now has a planning model for `task` and `thread` expressions that records the
  runtime spawn operation, deterministic thunk symbol, inferred lowered result type, and semantic captures without
  emitting runtime calls or thunk IR yet.
- 2026-06-25: module prelude emission can now declare the exact concurrency runtime symbols requested by lowering,
  deduplicated in first-use order, while ordinary modules still emit no concurrency runtime declarations.
- 2026-06-25: accepted ADR-0004 for the initial concurrency runtime lowering contract and added a pinned lowering
  model for opaque concurrency handles plus spawn/join/await/destroy runtime symbols; `tour_11_concurrency.or` remains
  frontend-only until thunk, environment, result-storage, and runtime-linking work lands.
- 2026-06-25: concurrency lowering remains intentionally frontend-only until async/task/thread runtime representation
  is designed; lowering diagnostics now report unsupported `task`, `thread`, and `await` expression shapes directly
  instead of falling back to generic let-binding or expression failures.
- 2026-06-25: uninstantiated generic function and method definitions are now accepted as metadata-only during LLVM
  module emission, so generic-only examples can emit object files before monomorphization exists; this promotes
  `tour_04_generics_ownership.or` to backend validation without claiming generic body lowering.
- 2026-06-25: `View<T>` parameters now lower as pointer operands for supported element types, view indexing lowers
  through `getelementptr`/`load`, and hex/binary integer literals normalize to LLVM decimal constants, so
  `tour_08_collections.or` is now backend-validated.
- 2026-06-25: modules with implementation or extension methods no longer require a top-level function before LLVM IR
  emission, so `tour_03_interfaces_methods.or` is now backend-validated through method body lowering.
- 2026-06-25: `tour_01_packages_imports.or`, `tour_02_records_choices.or`, `tour_06_control_flow.or`,
  `tour_07_recursion.or`, and `tour_10_unsafe_memory.or` are now backend-validated examples as their existing
  lowering paths emit object code successfully.
- 2026-06-25: integer bitwise and shift expressions now lower to LLVM, `bit_not` lowers through an all-bits XOR, and
  unannotated scalar `let` bindings can infer supported binary/unary initializer types; `tour_05_bindings_operators.or`
  is now backend-validated.
- 2026-06-25: `address_of(...)` aggregate path lowering now advances member/index path steps through one local helper
  that keeps index expression lowering and diagnostic mapping together.
- 2026-06-25: `address_of(...)` aggregate path lowering now resolves pointer-backed and mutable-local base storage
  through a dedicated base helper before walking the shared aggregate cursor path.
- 2026-06-25: `Pointer(...)` construction lowering now lives behind a dedicated expression helper, keeping constructor
  validation and `Address`-to-pointer conversion out of the main expression dispatcher.
- 2026-06-25: `raw_offset` lowering now shares local address-offset and pointer-offset emission helpers, keeping
  temporary allocation and LLVM instruction formatting centralized while retaining existing result-type validation.
- 2026-06-25: raw and volatile low-level read/write lowering now share LLVM load/store emission helpers, keeping
  volatile spelling and temporary allocation centralized while preserving intrinsic-specific validation.
- 2026-06-25: pointer/address conversion emission is centralized inside expression lowering, so `address_of`, generic
  address operands, and `Pointer(...)` construction share the same `ptrtoint`/`inttoptr` instruction shape.
- 2026-06-25: aggregate assignment target lowering now uses the shared member/index cursor-advancement helpers, keeping
  temporary naming centralized while preserving assignment-specific diagnostics.
- 2026-06-24: storage-backed aggregate path reads now consistently call the shared member/index cursor-advancement
  helpers from expression lowering, keeping temporary naming policy centralized.
- 2026-06-24: aggregate index-step temporary naming and cursor advancement now live in the shared aggregate path helper;
  expression lowering still owns recursive lowering of the index operand.
- 2026-06-24: aggregate member-step temporary naming and cursor advancement now live in the shared aggregate path helper;
  index-step handling remains in expression lowering since index operands recursively lower expressions.
- 2026-06-24: aggregate path cursor load emission now lives in the shared aggregate path helper, while expression
  lowering retains expected-type validation, index-expression lowering, and diagnostics.
- 2026-06-24: aggregate path collection now exposes named-base and temporary-base classifiers, removing duplicated
  path-shape checks from expression lowering while preserving storage-backed versus temporary-spill behavior.
- 2026-06-24: named aggregate path reads now receive storage plus optional source-type metadata from the shared
  aggregate resolver, preserving the distinction between non-addressable paths and addressable paths missing metadata.
- 2026-06-24: named aggregate path reads now resolve mutable storage and read-only addressable storage through the
  shared aggregate helper module, preserving mutable-over-read-only precedence while reducing expression-emitter policy.
- 2026-06-24: temporary aggregate path reads and runtime-index fixed-array value reads now share the aggregate spill
  helper module, preserving emitted IR shape while reducing duplicated alloca/store lowering setup.
- 2026-06-24: read-only aggregate addressable binding setup now uses a shared lowering helper, keeping parameter,
  immutable aggregate `let`, and aggregate `for` item storage conventions aligned without changing emitted IR shape.
- 2026-06-24: aggregate `for` iteration values now become read-only addressable bindings when the element type is a
  lowered record or fixed array; checked-in CLI coverage pins `%record.Entry` loop item storage and field loads inside
  a returned-container `for` body.
- 2026-06-20: immutable record and fixed-array aggregate `let` bindings now retain read-only storage alongside their SSA
  value so later member/index reads reuse the address-backed aggregate path; checked-in CLI coverage pins inferred
  record-array, array-record, nested mixed, and branch-local inferred aggregate lets.
- 2026-06-20: helper-returned and method-returned record/fixed-array aggregate values that are immediately read through
  member/index paths now store the returned aggregate once and walk the collected path with `getelementptr`/`load`;
  checked-in CLI coverage pins helper, scalar-method, record-method, and member-receiver method aggregate access.
- 2026-06-20: aggregate record and fixed-array parameters now receive read-only function-entry storage so member/index
  reads can reuse address-backed `getelementptr`/`load` paths instead of repeatedly extracting from SSA aggregate
  values; checked-in CLI coverage pins plain function, method, control-flow, loop, guard, defer, FFI, and returned-container paths.
- 2026-06-20: mutable local aggregate member/index expression reads now reuse storage-derived aggregate paths with
  direct `getelementptr`/`load` operations instead of loading the whole aggregate and extracting from the value;
  checked-in backend and CLI coverage pins constant and runtime nested mutable aggregate reads.
- 2026-06-20: dynamic value-aggregate indices now spill the aggregate value to temporary storage, use `getelementptr`
  with the runtime index, and load the selected element; checked-in backend and CLI coverage now pins dynamic-index
  `while`-built returned record containers plus `for`-built returned fixed-array containers from aggregate-derived
  scalar operands.
- 2026-06-20: checked-in backend and CLI coverage now pins branch-local returned record and fixed-array containers
  built from aggregate-derived scalar operands through final `if` and `switch` merges.
- 2026-06-20: checked-in backend and CLI coverage now pins aggregate-derived scalar operands used to construct
  returned nested record-with-array and fixed-array containers.
- 2026-06-20: checked-in backend and CLI coverage now pins aggregate-derived scalar operands used to construct
  returned record and fixed-array containers.
- 2026-06-20: checked-in backend and CLI coverage now pins aggregate-derived scalar operands passed to explicit
  fixed-parameter source-level C FFI adapter calls.
- 2026-06-20: checked-in backend and CLI coverage now pins aggregate-derived scalar operands passed directly to
  plain function and member method call arguments.
- 2026-06-20: checked-in backend and CLI coverage now pins aggregate-derived scalar values from pointer-backed
  aggregate `address_of` plus `raw_read` paths inside an `unsafe` block.
- 2026-06-19: checked-in backend and CLI coverage now pins aggregate-derived scalar values through deferred cleanup
  replay and early/final returns.
- 2026-06-19: checked-in backend and CLI coverage now pins aggregate-derived scalar guard conditions, guard failure
  returns, and final expressions after guard merges.
- 2026-06-19: checked-in backend and CLI coverage now pins aggregate-derived scalar arithmetic through `while` and
  `for` loop-body accumulation.
- 2026-06-19: checked-in backend and CLI coverage now pins aggregate-derived scalar arithmetic through final `if` and
  `switch` expression merges.
- 2026-06-19: aggregate member/index expression lowering now preserves scalar type inference and record-field
  signedness, so binary expressions can combine aggregate-derived values with receiver fields inside methods.
- 2026-06-19: checked-in backend and CLI coverage now pins field and index extraction from record and fixed-array
  aggregate parameters across both plain function and method call boundaries.
- 2026-06-19: checked-in backend and CLI coverage now pins field and index extraction from method-returned record and
  fixed-array aggregates when the receiver is recovered through member and index access.
- 2026-06-19: checked-in backend and CLI coverage now pins field and index extraction from record-method-returned
  record and fixed-array aggregates.
- 2026-06-19: checked-in backend and CLI coverage now pins field and index extraction from scalar-method-returned
  record and fixed-array aggregates.
- 2026-06-19: checked-in backend and CLI coverage now pins field and index extraction from helper-returned record and
  fixed-array aggregates.
- 2026-06-19: checked-in backend and CLI coverage now pins switch-local nested fixed-array element assignment on an
  inferred mutable aggregate followed by post-switch nested index access.
- 2026-06-19: checked-in backend and CLI coverage now pins branch-local nested fixed-array element assignment on an
  inferred mutable aggregate followed by post-branch nested index access.
- 2026-06-19: checked-in backend and CLI coverage now pins switch-local nested field assignment on an inferred mutable
  aggregate followed by post-switch nested field/index access.
- 2026-06-19: checked-in backend and CLI coverage now pins branch-local nested field assignment on an inferred mutable
  aggregate followed by post-branch nested field/index access.
- 2026-06-19: checked-in backend and CLI coverage now pins switch-local whole-value reassignment of an inferred mutable
  aggregate followed by post-switch nested field/index access.
- 2026-06-19: checked-in backend and CLI coverage now pins branch-local whole-value reassignment of an inferred
  mutable aggregate followed by post-branch nested field/index access.
- 2026-06-18: checked-in backend and CLI coverage now pins inferred mutable aggregate whole-value reassignment followed
  by nested field/index access, proving `var` source-type metadata survives direct aggregate stores.
- 2026-06-18: CLI smoke coverage now pins LLVM branch/aggregate extraction shape, object emission, direct `run`, and
  retained `--build` execution for branch-local inferred aggregate `let` bindings in final `if` arms.
- 2026-06-18: checked-in backend coverage now pins branch-local inferred aggregate `let` bindings inside final `if`
  arms, proving branch scopes preserve aggregate source metadata within each arm and restore it afterward.
- 2026-06-18: CLI smoke coverage now emits an object file and builds plus executes a retained binary for the nested
  inferred mixed aggregate demo, completing `--emit-llvm`, `--emit-object`, `run`, and retained `--build` coverage.
- 2026-06-18: CLI smoke coverage now pins user-facing LLVM IR extraction shapes for the nested inferred mixed aggregate
  demo, covering record-field-to-array-index-to-record-field immutable `let` metadata composition.
- 2026-06-18: checked-in backend coverage now pins nested inferred mixed aggregate extraction through
  record-field-to-array-index-to-record-field immutable `let` metadata composition.
- 2026-06-18: CLI smoke coverage now builds and executes retained binaries for the mixed inferred aggregate demos,
  completing `--emit-llvm`, `--emit-object`, `run`, and retained `--build` coverage for both metadata-composition
  directions.
- 2026-06-18: CLI smoke coverage now emits object files for the mixed inferred aggregate demos after the pinned
  `--emit-llvm` extraction checks, extending record-field-to-array-index and array-index-to-record-field coverage
  through host object generation.
- 2026-06-18: CLI smoke coverage now pins user-facing LLVM IR extraction shapes for the mixed inferred aggregate
  demos, covering both record-field-to-array-index and array-index-to-record-field immutable `let` paths.
- 2026-06-18: checked-in backend coverage now pins immutable record-field extraction from an inferred fixed array of
  records, proving fixed-array element metadata composes into record field extraction.
- 2026-06-18: checked-in backend coverage now pins immutable array-field index extraction from an unannotated
  record-constructor `let`, proving constructor-derived metadata composes from record fields into fixed-array elements.
- 2026-06-18: checked-in backend coverage now pins nested immutable field extraction from an unannotated
  record-constructor `let`, proving constructor-derived source metadata composes across record field chains.
- 2026-06-18: checked-in backend coverage now pins unannotated record-constructor `let` source-type recovery through
  immutable field extraction, proving constructor-derived source metadata survives beyond aggregate materialization.
- 2026-06-18: checked-in backend coverage now pins inferred nested immutable fixed-array `let` bindings with explicit
  leaf element types, exercising recursive array-literal inference plus retained source-type metadata through nested
  index access.
- 2026-06-18: immutable `let` lowering now prefers annotated or inferred initializer types over the enclosing return
  fallback, enabling unannotated fixed-array aggregate bindings with explicit element types and preserving inferred
  source type names for later indexed use.
- 2026-06-18: README development workflow now advertises the `canonical_pipeline` CTest label, so contributors can
  discover the focused compiler pipeline smoke path from the main repo entry point.
- 2026-06-18: added a dedicated `orison_canonical_pipeline_smoke` CTest with the `canonical_pipeline` label so
  contributors can quickly run the canonical `minimal.or`, local aggregate assignment, and pointer-backed aggregate
  assignment demos across `--emit-llvm`, `--emit-object`, `run`, and retained `--build` paths.
- 2026-06-18: examples documentation now identifies `minimal.or`, `local_record_field_assignment.or`, and
  `pointer_record_field_assignment.or` as the canonical compiler pipeline demos for the currently pinned IR, object,
  run, and retained build paths.
- 2026-06-18: CLI smoke coverage now also builds and executes a retained binary for the focused pointer-backed
  array-of-record field assignment example, completing local/pointer parity across `--emit-llvm`, `--emit-object`,
  `run`, and retained `--build` paths.
- 2026-06-18: CLI smoke coverage now builds and executes a retained binary for the focused local array-of-record field
  assignment example, pinning the compile-link-run path beyond `orisonc run`.
- 2026-06-18: CLI smoke coverage now also emits object files for the focused local and pointer-backed
  array-of-record field assignment examples, pinning host object generation after the already-pinned user-facing LLVM
  IR path.
- 2026-06-18: CLI smoke coverage now emits LLVM for the focused local and pointer-backed array-of-record field
  assignment examples, pinning the user-facing GEP/store shape for `log.entries[index].status = value` in both
  mutable-local and `Pointer<Log>` paths.
- 2026-06-18: compiler-app and CLI smoke coverage now pin source-reachable aggregate assignment lowering failures for
  scalar member and scalar index targets, so user-facing `--emit-llvm` diagnostics stay aligned with the direct
  statement-emitter diagnostics.
- 2026-06-18: statement-emitter smoke coverage now pins aggregate assignment diagnostics for missing source-type
  metadata plus scalar member/index targets, so unsupported aggregate assignment shapes fail explicitly instead of
  silently drifting while happy-path local and pointer-backed assignment coverage expands.
- 2026-06-18: checked-in example coverage now includes a focused backend demo for local array-of-record field
  assignment, pinning `log.entries[index].status = value` through mutable local record storage separately from the
  pointer-backed aggregate assignment demos.
- 2026-06-18: checked-in example coverage now includes a focused backend demo for pointer-backed array-of-record field
  assignment, pinning `log.entries[index].status = value` through a `Pointer<Log>` source separately from the mixed
  pointer-backed aggregate assignment demo.
- 2026-06-18: checked-in example coverage now includes a focused backend demo for pointer-backed nested fixed-array
  assignment, pinning `matrix.rows[index][inner] = value` through a `Pointer<Matrix>` source separately from the mixed
  pointer-backed aggregate assignment example.
- 2026-06-18: checked-in example coverage now includes a small backend demo for pointer-backed nested record and
  fixed-array addressing, pinning `address_of(log.entries[index].status)` through a `Pointer<Log>` source and
  `address_of(matrix.rows[index][inner])` through a `Pointer<Matrix>` source separately from local record-backed
  addressing and pointer-backed assignment examples.
- 2026-06-17: record/member/index aggregate path collection and LLVM `getelementptr` cursor advancement now live in a
  shared lowering helper consumed by both `address_of(...)` expression lowering and aggregate assignment lowering, with
  direct smoke coverage for path collection, cursor transitions, GEP text, and primary error outcomes.
- 2026-06-17: source-type recovery for record fields, fixed arrays, pointers, lowered LLVM types, call returns, and
  member-call returns now lives in a shared lowering query component consumed by member-call receiver inference,
  expression emission, statement emission, and function `for` iterable recovery.
- 2026-06-17: lowering now resolves fixed-size arrays returned by methods on non-generic record receivers with
  supported layouts, so shapes like `wrapper.view()` lower through the same single-array-lower plus
  per-element-extract path.
- 2026-06-17: member-call receiver inference now recovers source types through record member access, fixed-array index
  access, function-call returns, and method-call returns, so method-returned fixed-array iteration can lower shapes like
  `wrapper.bucket.view()` and `shelf.buckets[0].view()`.
- 2026-06-16: lowering now also resolves fixed-size arrays returned by methods for `for` loops, so shapes like
  `value.triple()` on scalar receivers lower through the same single-array-lower plus per-element-extract path.
- 2026-06-16: lowering now also resolves fixed-size arrays returned by helper calls for `for` loops, so shapes like
  `make_values()` lower through the same single-array-lower plus per-element-extract path.
- 2026-06-16: lowering now also resolves fixed-size arrays reached through indexed record fields for `for` loops, so
  shapes like `grid.rows[0].values` lower through the same single-array-lower plus per-element-extract path.
- 2026-06-16: lowering now materializes immutable aggregate `let` bindings for lowerable non-generic record
  constructor calls and fixed-array literals, so immutable locals can hold supported record and array values without
  introducing a mutable stack slot; broader aggregate construction remains pending.
- 2026-06-16: lowering now unrolls `for` loops over named fixed-size array values too, by lowering the array once and
  extracting each element per iteration; inline array literals still use the existing per-element path, and broader
  iterable support remains pending.
- 2026-06-16: lowering now also resolves nested record-backed fixed-size array sources for `for` loops, so member
  chains like `wrapper.bucket.values` follow the same single-lower plus per-element-extract path as local array names.
- 2026-06-16: lowering now also resolves index-derived fixed-size array sources for `for` loops, so indexed shapes
  like `grid.rows[0]` lower through the same single-array-lower plus per-element-extract path.
- 2026-06-16: checked-in example coverage now also includes a small backend demo for nested immutable aggregate `let`
  bindings, pinning nested record and array literals on a single immutable local separate from the flat record and
  array binding example.
- 2026-06-16: checked-in example coverage now includes a small backend demo for nested pointer-backed aggregate
  assignment, using a local record/pointer round-trip to keep the `pointer.items[index].field = value` and
  `pointer.rows[index][inner] = value` slice pinned outside the frozen spec and tour documents.
- 2026-06-16: checked-in example coverage now also includes a small backend demo for local record and fixed-array
  reassignment, pinning the whole-value aggregate path independently from the pointer-backed demo.
- 2026-06-16: checked-in example coverage now also includes a small backend demo for record-value-backed nested
  addressing, pinning `address_of(local.entries[index].status)` and `address_of(local.rows[index][inner])` as a
  separate runnable example.
- 2026-06-16: checked-in example coverage now also includes a small backend demo for nested record-field addressing on
  local values, pinning `address_of(local.registers.status)` and `address_of(local.buffer.bytes[index])` separately
  from the array-backed addressing examples.
- 2026-06-16: checked-in example coverage now also includes a small backend demo for nested record-field and
  fixed-array assignment on a local value, pinning `device.registers.status = value` and
  `device.buffer.bytes[index] = value` separately from the address-only examples.
- 2026-06-16: lowering now materializes lowerable non-generic record constructor calls as LLVM aggregate values via
  `insertvalue`, allows those values in mutable local `var` storage, and lowers `address_of(local.field)` through the
  same record-layout metadata already used by pointer-backed aggregate paths; immutable aggregate `let` bindings and
  broader aggregate construction remain pending.
- 2026-06-16: lowering now materializes fixed array literals as LLVM aggregate values when an expected fixed-array
  shape is already known, which extends mutable local aggregate coverage to local record fields such as
  `address_of(local.items[index])`, nested local arrays such as `address_of(local.rows[index][inner])`, array-of-record
  local fields such as `address_of(local.entries[index].status)`, and direct annotated mutable local arrays such as
  `address_of(bytes[index])`; immutable aggregate `let` bindings remain pending.
- 2026-06-16: whole-value mutable-local aggregate reassignment now lowers for the same supported non-generic
  record/fixed-array subset as aggregate initialization, so `var regs = ...; regs = ...` and
  `var bytes: Array<Byte, 4> = ...; bytes = ...` now emit direct aggregate stores before later field/index address use;
  broader aggregate assignment shapes remain pending.
- 2026-06-16: parser assignment statements now accept indexed targets such as `items[index] = value`, and lowering now
  supports supported aggregate field/index assignment on the current non-generic record/fixed-array subset for both
  mutable-local storage and pointer-backed unsafe paths, including `local.field = value`, `local.items[index] = value`,
  `pointer.field = value`, `pointer.items[index] = value`, and nested pointer-backed mixed paths like
  `pointer.items[index].field = value` plus `pointer.rows[index][inner] = value`.
- 2026-06-16: fixed `Array<T, N>` record fields now lower to LLVM array field types when `T` is supported, and
  `address_of(pointer.array[index])` plus `address_of(pointer.inner.array[index])` lower through terminal array element
  GEPs for known `Pointer<Record>` sources; array-of-record element field paths like
  `address_of(pointer.items[index].field)` and nested-array shapes like `address_of(pointer.rows[index][inner])` now
  lower through the same mixed member/index walker.
- 2026-06-16: `address_of(pointer.inner.field)` now lowers for chained record-field paths on known `Pointer<Record>`
  sources by emitting one struct GEP per field hop; general indexed aggregate chains and record-value-backed field
  addresses remain pending.
- 2026-06-16: lowering context now collects record field layout metadata from parsed records, preserving field order,
  source type names, supported LLVM field types, and named LLVM struct type names; non-generic records with fully
  supported fields now emit named LLVM structs, and `address_of(pointer.field)` lowers through a struct GEP for known
  `Pointer<Record>` sources while record value and array layout emission remain pending.
- 2026-06-16: the initial raw/MMIO backend slice now lowers `Pointer<T>`-proven `raw_read`, `raw_write`,
  `raw_offset`, `volatile_read`, and `volatile_write`; volatile operations emit LLVM volatile loads/stores, while
  record-value forms of `address_of` remain pending.
- 2026-06-16: ordinary non-`Unit` function bodies now also accept leading `repeat`, `for`, and `unsafe` statements
  before the final expression, while still rejecting statements after a terminating non-`Unit` statement.
- 2026-06-16: `unsafe function` declarations now lower identically to ordinary functions; the unsafe marker remains a
  semantic boundary and does not affect emitted LLVM signatures.
- 2026-06-11: expression lowering now records structured first-failure reasons for unsupported expressions, names, type/signedness mismatches, casts, operators, branch mismatches, and call lookup/type/arity/argument failures; let/return diagnostics include rendered detail.
- 2026-06-11: function definitions now consume the authoritative shared lowered signature for return/parameter types and signedness; unsupported ordinary signatures remain in context for targeted diagnostics, eliminating parallel syntax-to-LLVM remapping without changing IR.
- 2026-06-11: LLVM local, temporary, and indexed block naming now use a shared stateless utility with direct counter/collision coverage; expression, control-flow, and function output remain unchanged.
- 2026-06-11: final value-producing `if`/`switch` CFG emission, nested value blocks, and branch-local immutable bindings now compile in a dedicated control-flow component; function assembly and generated IR remain unchanged.
- 2026-06-11: recursive LLVM expression lowering now compiles in a dedicated translation unit; function statement/control-flow emission consumes shared expression, inference, and literal APIs with direct and full-suite output preserved.
- 2026-06-11: expression lowering now exposes a dedicated API plus a shared SSA value/state model for bindings, temporary names, block identities, and current-block tracking; direct ternary/arithmetic coverage pins deterministic IR while full module output remains unchanged.
- 2026-06-11: per-function LLVM signature, SSA expression, branch, switch, and return emission now live behind a dedicated component with direct success and diagnostic coverage; module orchestration and generated IR remain unchanged.
- 2026-06-11: LLVM string-global and foreign-declaration formatting now live in a dedicated module-prelude component with independent fixed and adapted declaration coverage; complete emitter output remains unchanged.
- 2026-06-11: string literal decoding, null termination, deduplication, nested module traversal, and LLVM byte encoding now live in a dedicated lowering component with independent escape and ordering coverage; emitted globals remain unchanged.
- 2026-06-11: module-wide callable collection and foreign ABI adaptation now live in a dedicated lowering-context builder with independent success and diagnostic coverage; the LLVM emitter retains only IR-specific string-global state and generated IR remains unchanged.
- 2026-06-11: lowered function signatures now use a shared structured model and builder across ordinary context collection and C ABI adaptation, with independent coverage for complete, adapted, and unsupported signatures; generated IR remains unchanged.
- 2026-06-11: Orison-to-LLVM scalar type mapping, integer signedness, and parameter-vector lowering now live in a dedicated shared lowering module with independent smoke coverage; emitter output remains unchanged.
- 2026-06-11: C ABI adapter lookup, fixed-prefix/trailing-type validation, and promotion classification now live in a dedicated lowering module with independent smoke coverage; LLVM IR emission consumes the policy without changing generated output.
- 2026-06-11: fixed-to-variadic C adapter declarations now reject unsupported trailing parameter representations before function lowering; targeted coverage rejects `Text` while retaining pointers, integers through 64 bits, `Float32`, and `Float64`.
- 2026-06-11: canonical decimal/exponent float literals now lex, parse, infer, and lower as `Float32`/`Float64`; fixed `printf` adapter coverage pins C's required `Float32`-to-`Float64` promotion while explicit `Float64` arguments remain LLVM `double`.
- 2026-06-11: fixed `printf` adapter coverage now pins explicit trailing `Pointer<Byte>`, `Int64`, and `UInt64` parameters as LLVM `ptr`, signed `i64`, and unsigned `i64` operands without promotion; only narrow integer arguments use C default promotions.
- 2026-06-11: lowering now uses explicit external-symbol adapter metadata to map fixed Orison `printf` declarations onto LLVM's variadic C ABI form; the adapter validates the fixed `Pointer<Byte>` prefix and applies C integer promotions only to statically declared trailing arguments, with no variadic or spread syntax added.
- 2026-06-11: explicit C `library "name"` clauses now propagate through the shared pipeline into `--build` and `run` as deduplicated direct linker arguments; host-linker coverage resolves and executes `cos` from `libm`, and the checked-in FFI example includes the tour's math-library declarations.
- 2026-06-11: C FFI declarations remain finite and fixed-arity at the Orison surface; semantic analysis now diagnoses call arity mismatches, LLVM golden coverage pins a two-parameter `strcmp` call, and `examples/ffi_fixed_parameters.or` compiles, links, and exits successfully without variadic or spread syntax.
- 2026-06-11: the C FFI hello-world example now lowers and runs; C imports without library clauses emit LLVM declarations, string literals passed to foreign `Pointer<Byte>` parameters become immutable null-terminated globals, host objects use PIC relocation, and the string-to-pointer conversion remains unavailable to ordinary function calls.
- 2026-06-11: `orisonc run <file>` now compiles, links, and executes through the shared pipeline while propagating the program exit status and cleaning temporary artifacts; eleven frontend-validated `examples/tour_*.or` files now cover the implemented tour surface, including a C `printf` hello-world source whose backend requirements are explicitly tracked.
- 2026-06-11: shared source-loading, parse, semantic, verified-IR, and object stages now live in `orison_pipeline`; all compiler CLI modes reuse it, and `examples/minimal.or` provides a checked-in end-to-end build/link/run demo.
- 2026-06-11: `orisonc --build <file> -o <executable>` now compiles through native object emission and links a runnable host executable through the dedicated `orison_link` library and a CMake-discovered Clang/C driver.
- 2026-06-11: `orisonc --emit-object <file> -o <output>` now lowers verified IR through a host LLVM `TargetMachine`, applies the host triple and data layout, and writes a native object file after successful code generation.
- 2026-06-11: lowering now links LLVM in-process, parses every generated textual module, and runs LLVM module verification before publishing IR; malformed generated output becomes a lowering diagnostic and is never emitted by `orisonc --emit-llvm`.
- 2026-06-11: `orisonc --emit-llvm <file>` now runs source loading, parsing, semantic analysis, and LLVM IR emission through the compiler driver, writing successful textual IR to stdout and path-aware stage diagnostics to stderr.
- 2026-06-10: final scalar value-pattern `switch` statements now emit LLVM `switch` terminators, isolated case blocks, and merge `phi` values; integer/boolean patterns, case-local bindings, explicit defaults, exhaustive no-default boolean switches, and recursively nested final branch containers are supported.
- 2026-06-10: final branch blocks now lower recursively when their last statement is another value-producing `if ... else`; nested arms inherit outer branch bindings, restore sibling scopes, and feed their inner merge value into the outer `phi`.
- 2026-06-10: final `if ... else` lowering now supports multi-statement arms with leading immutable bindings; branch scopes restore outer bindings between arms while function-wide SSA name counters uniquify repeated local names.
- 2026-06-10: lowering now emits final value-producing `if ... else` statements with branch labels and an LLVM `phi`, covering implicit expression arms, explicit value-return arms, and ternaries nested inside an arm.
- 2026-06-10: lowering now emits integer and boolean ternary expressions as conditional branches with then/else labels and an LLVM `phi` result; current-block tracking preserves correct predecessor labels for nested ternaries.
- 2026-06-10: lowering now emits boolean literals and word-based boolean operators: `true`/`false` become `i1 1`/`i1 0`, `not` emits `xor`, and `and`/`or` emit LLVM `i1` operations with nested comparison operands.
- 2026-06-05: lowering now preserves fixed-width integer signedness in lowered value metadata, so signed `Int*` division emits LLVM `sdiv` and signed comparisons emit `slt`/`sle`/`sgt`/`sge` while unsigned paths keep `udiv` and unsigned predicates.
- 2026-06-05: lowering now emits fixed-width integer comparisons returning `Bool`/`i1` through LLVM `icmp`, including `eq`, `ne`, and unsigned ordering predicates for the current `UInt32` path.
- 2026-06-05: lowering now maps fixed-width integer `-`, `*`, and `/` through the existing recursive SSA path, emitting LLVM `sub`, `mul`, and unsigned `udiv` alongside the existing `add` coverage.
- 2026-06-05: lowering now has golden coverage for multi-parameter fixed-width integer functions and calls, including signatures such as `define i32 @add(i32 %left, i32 %right)` and calls such as `call i32 @add(i32 40, i32 2)`.
- 2026-06-05: lowering now supports single fixed-width integer parameters in same-module functions and calls, binding incoming parameters as local SSA values and emitting typed call operands such as `call i32 @increment(i32 41)`.
- 2026-06-05: lowering now supports zero-argument same-module function calls through a precomputed signature map, emitting call temporaries such as `%tmp0 = call i32 @one()` and allowing call results to feed the existing `+` lowering path.
- 2026-06-05: lowering now emits simple fixed-width integer `+` expressions as SSA temporaries, reusing the immutable binding value map for operands such as `%tmp0 = add i32 %left, %right` before the final return.
- 2026-06-05: lowering now supports a leading immutable `let` initialized from the existing constant integer/cast slice and a final name return, emitting a simple SSA local such as `%value = add i32 0, 1` before `ret i32 %value`.
- 2026-06-05: first LLVM IR lowering scaffold added as `orison_lowering`; it consumes parsed modules plus successful semantic results and emits golden-tested text IR for a constant-returning `UInt32` function while diagnosticing unsupported function and expression shapes.
- 2026-06-05: aggregate-context closure pass now treats expected-context propagation as broad enough to stop expanding by default; `docs/lowering-prep.md` records the first LLVM IR emission target and the minimal AST plus semantic facts needed before lowering work starts.
- 2026-06-05: holder final `if ... else` aggregate smoke coverage now pins `Holder(Items([[Box(...)]]))` and `Holder(Items([[Slot(...)]]))` arms, confirming return context flows through branch containers, record fields, choice constructors, and nested array payloads.
- 2026-06-05: aggregate-context matrix review confirmed the remaining useful frontend gap is final-container propagation; final `if ... else` smoke coverage now pins `Items([[Box(...)]])` and `Items([[Slot(...)]])` arms, confirming return context flows through branch containers into choice-payload nested arrays.
- 2026-06-05: holder choice-payload nested-array return and final-expression smoke coverage now pins `return Holder(Items([[Box(...)]]))`, final `Holder(Items([[Box(...)]]))`, and matching `Slot` pointer variants, confirming return context flows through record fields, choice constructors, and nested array payloads into generic record-constructor ternary fields.
- 2026-06-05: choice-payload nested-array return and final-expression smoke coverage now pins `return Items([[Box(...)]])`, final `Items([[Box(...)]])`, and matching `Slot` pointer variants, confirming function return context flows through choice constructors into nested array payloads and generic record-constructor ternary fields.
- 2026-06-05: holder choice-payload nested-array assignment smoke coverage now pins `holder = Holder(Items([[Box(...)]]))` and `holder = Holder(Items([[Slot(...)]]))`, confirming assignment target context flows through record fields, choice constructors, and nested array payloads into generic record-constructor ternary fields.
- 2026-06-05: choice-payload nested-array assignment smoke coverage now pins `item = Items([[Box(...)]])` and `item = Items([[Slot(...)]])`, confirming assignment target context flows through choice constructors into nested array payloads and onward to generic record-constructor ternary fields.
- 2026-06-05: nested-array pointer assignment smoke coverage now pins `slots = [[Slot(flag ? raw_offset(...) : raw_offset(...))]]`, confirming assignment target context flows into nested array literals and onward to generic `Pointer<T>` record-constructor ternary fields.
- 2026-06-05: nested-array assignment smoke coverage now pins `values = [[Box(...)]]` record-constructor fields and `values = [[flag ? Some(...) : Empty]]` choice elements, confirming assignment target context flows into nested array literals and onward to generic choice-constructor ternary arms.
- 2026-06-05: nested-array function and method call argument smoke coverage now shares semantic and CLI source builders plus assertion helpers, preserving the explicit `consume(...)` and `consumer.consume(...)` matrix while reducing duplicate fixture declarations.
- 2026-06-05: nested-array method-call argument smoke coverage now pins `consumer.consume([[Box(...)]])` and `consumer.consume([[flag ? Some(...) : Empty]])`, confirming receiver method parameter context flows into nested array literals and onward to record-constructor fields plus generic choice-constructor ternary arms.
- 2026-06-05: nested-array function-call argument smoke coverage now pins `consume([[Box(...)]])` and `consume([[flag ? Some(...) : Empty]])`, confirming expected parameter context flows into nested array literals and onward to record-constructor fields plus generic choice-constructor ternary arms.
- 2026-06-05: direct record-field nested-array smoke coverage now shares semantic and CLI assertion helpers across `Shelf`, `Rack`, and `ChoiceShelf` shapes, reducing duplicate temp-path and diagnostic wiring while keeping each aggregate source shape explicit.
- 2026-06-05: direct record-field nested-array choice-element smoke coverage now pins `ChoiceShelf([[flag ? Some(...) : Empty]])`, confirming expected context flows from record fields into nested array literals and onward to generic choice-constructor ternary arms without record or choice-payload wrappers.
- 2026-06-05: direct record-field nested-array smoke coverage now pins `Shelf([[Box(...)]])` and `Rack([[Slot(...)]])` shapes, confirming expected context flows from record fields into nested array literals and onward to generic `Maybe<T>` and `Pointer<T>` record-constructor ternaries without a choice payload wrapper.
- 2026-06-05: choice-payload aggregate ternary smoke coverage now shares semantic and CLI assertion helpers for `Items(...)` and `Holder(Items(...))` shapes, preserving the explicit direct/nested matrix while reducing duplicated path, fixture, and diagnostic wiring.
- 2026-06-05: inverse choice payload nested-array smoke coverage now pins record fields containing `Array<Array<Box<T>, 1>, 1>` and `Array<Array<Slot<T>, 1>, 1>` choice payloads, confirming expected context reaches nested record-field ternaries through `Holder(Items([[Box(...)]]))` and `Holder(Items([[Slot(...)]]))` shapes.
- 2026-06-05: choice payload nested-array smoke coverage now pins record constructors inside `Array<Array<Box<T>, 1>, 1>` and `Array<Array<Slot<T>, 1>, 1>` payloads, confirming expected context reaches `Maybe<T>` and `Pointer<T>` record-field ternaries through `Items([[Box(...)]])` and `Items([[Slot(...)]])` shapes.
- 2026-06-05: nested array literal smoke coverage now pins record constructors inside `Array<Array<Box<UInt32>, 1>, 1>` and `Array<Array<Slot<UInt32>, 1>, 1>`, confirming expected context reaches `Maybe<T>` and `Pointer<T>` record-field ternaries through `[[Box(...)]]` and `[[Slot(...)]]` shapes.
- 2026-06-05: direct and nested record-constructor ternary smoke fixtures now share local source builders for `Box`/`Maybe`, `Slot`/`Pointer`, `Outer`, and `Wrapper` declaration shapes across semantic and CLI coverage.
- 2026-06-05: aggregate-context smoke fixtures now share local source builders for the recurring `Box`/`Maybe`, `Slot`/`Pointer`, and `Wrap`/`Holder` shapes, reducing duplicated declarations across semantic and CLI coverage.
- 2026-06-05: inverse deeper aggregate smoke coverage now pins record fields containing choice payload arrays of record constructors, confirming expected context reaches `Maybe<T>` and `Pointer<T>` ternaries through `Holder(Items([Box(...)]))` and `Holder(Items([Slot(...)]))` shapes.
- 2026-06-05: deeper aggregate smoke coverage now pins choice payload arrays containing record constructors, confirming expected context reaches `Maybe<T>` and `Pointer<T>` record-field ternaries through `Items([Box(...)])` and `Items([Slot(...)])` shapes.
- 2026-06-05: matching record-constructor expected-context validation is now centralized behind a shared semantic helper, keeping typed expressions, choice payloads, nested record fields, and array elements aligned before adding more aggregate coverage.
- 2026-06-04: choice payload and array literal expected contexts now validate matching record constructor payloads/elements before unresolved generic aggregate fallback, preserving `Maybe<T>` and `Pointer<T>` record-field ternary diagnostics through `Item(Box(...))`, `[Box(...)]`, `Item(Slot(...))`, and `[Slot(...)]` shapes.
- 2026-06-04: nested generic record constructor fields now validate matching inner constructors against the substituted outer field type before generic binding conflict fallback, so `Outer(Box(flag ? Some(...) : Empty))` and `Wrapper(Slot(flag ? raw_offset(...) : ...))` preserve expected context into the inner ternary arms.
- 2026-06-04: record constructor field validation now pushes declared field context into ternary initializer arms before inferred initializer fallback, while unresolved generic record constructor expressions defer context-free diagnostics to matching typed record contexts; semantic and CLI smoke coverage pins generic `Maybe<T>` payload diagnostics and generic `Pointer<T>` raw-offset pointee diagnostics without regressing concrete `Pair<T>` argument mismatch diagnostics.
- 2026-06-04: low-level final-container `raw_read`/`volatile_read` smoke fixtures now share final `if ... else`/`switch` source builders across expression, explicit-return, and nested-`unsafe` mismatch shapes.
- 2026-06-04: ordinary and choice final-container smoke fixtures now share source builders across expression and explicit-return cases, keeping semantic and CLI final `if ... else`/`switch` shapes aligned.
- 2026-06-04: final `if ... else` and `switch` containers now have explicit `return` parity coverage across ordinary typed values, generic choice constructors, and low-level `raw_read`/`volatile_read` result checks.
- 2026-06-04: final-value boundary coverage now pins empty `return` as invalid for non-`Unit` functions while allowing empty `return` and non-value-producing final statements in `Unit` functions.
- 2026-06-03: trailing `if ... else` and `switch` blocks now participate in implicit final-expression return validation, with semantic and CLI coverage for value-shaped `raw_read`/`volatile_read` arms.
- 2026-06-03: trailing `if ... else` and `switch` final-expression containers now also have semantic and CLI coverage for ordinary typed expression mismatches and generic choice-constructor payload validation, including successful `Maybe<UInt32>` constructor arms.
- 2026-06-03: nested final-expression containers now have semantic and CLI coverage for low-level reads composed across `unsafe` with final `if ... else` and `switch` in both directions.
- 2026-06-03: non-`Unit` functions now diagnose final statements that are not value-producing expression statements, value returns, or total final-expression containers, with coverage for final `if` without `else`, final `unsafe` without a value, and switch arms ending in non-value statements.
- 2026-06-03: trailing `unsafe` blocks now participate in implicit final-expression return validation, with semantic and CLI coverage for direct and rebound `raw_read`/`volatile_read` result types inside unsafe blocks.
- 2026-06-03: semantic and CLI smoke coverage for implicit final-expression `raw_read`/`volatile_read` shapes now share low-level read source builders across direct, rebound, branch, switch, guard, while, repeat, and for fixtures.
- 2026-06-03: implicit final-expression returns now have `guard ... else` failure-path `raw_read` and `volatile_read` result-type regression coverage, including compatible continuing-path success and final `Byte` versus `UInt32` mismatch diagnostics.
- 2026-06-03: implicit final-expression returns now have `for` loop-shaped `raw_read` and `volatile_read` result-type regression coverage for zero-iteration preservation.
- 2026-06-03: implicit final-expression returns now have loop-shaped `raw_read` and `volatile_read` result-type regression coverage for `while` zero-iteration preservation and `repeat` body-result preservation.
- 2026-06-03: implicit final-expression returns now have switch-merged `raw_read` and `volatile_read` result-type regression coverage.
- 2026-06-03: implicit final-expression returns now have branch-merged `raw_read` and `volatile_read` result-type regression coverage.
- 2026-06-03: implicit final-expression returns now have rebound-local `raw_read` and `volatile_read` result-type regression coverage.
- 2026-06-03: implicit final-expression returns now have explicit `raw_read` and `volatile_read` result-type regression coverage.
- 2026-06-03: implicit final-expression returns now reuse explicit return-position low-level checks for pointer/address return types.
- 2026-06-03: implicit final-expression returns now validate against declared function return types, including choice constructor payload checks and zero-payload expected choice contexts.
- 2026-06-02: unannotated choice constructor bindings now also diagnose ambiguous same-name constructor expressions that match multiple choice types by payload shape.
- 2026-06-02: unannotated choice constructor bindings now diagnose constructor expressions that require an expected choice type, including generic zero-payload constructors such as `let value = Empty`.
- 2026-06-02: zero-payload choice constructors now have ordinary typed-context coverage for expected generic choice types, including annotated bindings, returns, assignments, and direct call arguments.
- 2026-06-02: unique choice constructor expressions now infer concrete choice types when payloads resolve generic parameters, so unannotated bindings like `let value = Some(1 as UInt32)` can flow into later typed contexts.
- 2026-06-02: ordinary typed contexts now validate choice constructor expressions outside constants, so annotated bindings, returns, assignments, and call arguments reuse constructor arity and payload diagnostics.
- 2026-06-02: repeated generic binding conflict detection is now centralized across function/method calls, record constructors, and choice constructors so future generic checks can reuse one compatibility policy.
- 2026-06-02: generic choice constructor validation now records repeated payload generic binding conflicts and diagnoses the payload that introduced an incompatible nominal binding, while preserving same-width fixed integer payload compatibility.
- 2026-06-02: generic record constructor validation now records repeated field generic binding conflicts and diagnoses the field that introduced an incompatible nominal binding, while preserving same-width fixed integer field compatibility.
- 2026-06-02: generic call argument binding now records repeated generic binding conflicts and diagnoses the argument that introduced an incompatible nominal binding, while still accepting same-width fixed integer bindings.
- 2026-06-02: ordinary typed-expression compatibility now compares parsed generic type structure, allowing same-width fixed integer compatibility in nested generic arguments while preserving nominal generic container names.
- 2026-06-02: generic function and receiver-method argument checks now bind available generic parameters from earlier arguments or receiver context before validating dependent argument positions, with generic record constructor calls preserving inferred argument types.
- 2026-06-02: declared function and method calls now diagnose ordinary argument type mismatches, including nominal record constructor arguments.
- 2026-06-02: assignment statements now diagnose ordinary target/value type mismatches, including nominal record rebinding and field assignment coverage.
- 2026-06-02: annotated binding and return expressions now diagnose ordinary type mismatches, including nominal record constructor mismatches.
- 2026-06-02: record constructor arity and field value diagnostics now run for ordinary expressions, including let-binding and return-expression smoke coverage.
- 2026-06-02: record constructor calls now validate constant initializer arity and field value types, enabling field-shaped constant initializer smoke coverage.
- 2026-06-02: constant initializer smoke coverage now pins indexed fixed-array constant reads for success and element-type mismatch diagnostics.
- 2026-06-01: constant choice-constructor smoke fixtures now share Maybe-with-extra-declarations builders across semantic and CLI coverage.
- 2026-06-01: non-runtime constant array smoke fixtures now share scalar and nested array declaration builders across semantic and CLI coverage.
- 2026-06-01: constant array runtime-rejection smoke fixtures now share scalar-array and choice-array-payload builders across semantic and CLI coverage.
- 2026-06-01: constant initializer smoke coverage now pins `await`, `task`, and `thread` rejection inside array literal elements and choice-constructor array payloads.
- 2026-06-01: constant initializer smoke coverage now pins unsafe intrinsic rejection inside array literal elements and choice-constructor array payloads.
- 2026-06-01: constant initializer smoke coverage now pins ordinary function and method call rejection inside array literal elements and choice-constructor array payloads.
- 2026-06-01: constant choice-constructor validation now delegates array-typed payloads through constant array literal checks, with semantic and CLI smoke coverage for nested array payload diagnostics.
- 2026-06-01: constant array literal validation now delegates choice-typed elements through the constant choice-constructor checker, with semantic and CLI smoke coverage for nested constructor payload diagnostics.
- 2026-06-01: constant array literal smoke coverage now includes `Address` element success and low-level element diagnostics, including rejected `Pointer(...)` construction inside array initializers.
- 2026-06-01: constant array literal smoke coverage now pins direct and indirect initializer-cycle diagnostics through array elements.
- 2026-06-01: constant array literal smoke coverage now includes forward constant element references and unknown element-name diagnostics.
- 2026-06-01: semantic and CLI smoke coverage for constant array literals now reuses local scalar and nested array fixture helpers.
- 2026-06-01: nested constant array literals now recursively validate inner fixed-array lengths and element types in semantic and CLI smoke coverage.
- 2026-06-01: constant array literal diagnostics now distinguish declared length mismatches from element type mismatches in semantic and CLI smoke coverage.
- 2026-06-01: fixed-size `Array<T, N>` type syntax now parses numeric generic arguments, and constant array literals validate declared element compatibility plus length in semantic and CLI smoke coverage.
- 2026-06-01: CLI smoke coverage for constant choice constructors now reuses local source builders for repeated Status, Maybe, Boxed Maybe, and Result failure fixtures.
- 2026-06-01: semantic smoke coverage for constant choice constructors now reuses local fixture writers for repeated Status, Maybe, Boxed Maybe, and Result source shapes.
- 2026-05-31: semantic and CLI smoke coverage now pin recursive unknown-constructor diagnostics inside nested generic constant choice constructors.
- 2026-05-31: semantic and CLI smoke coverage now pin recursive wrong-choice diagnostics inside nested generic constant choice constructors.
- 2026-05-31: semantic and CLI smoke coverage now pin recursive zero-payload arity diagnostics inside nested generic constant choice constructors.
- 2026-05-31: semantic and CLI smoke coverage now pin zero-payload constant choice constructors that are called with unexpected payload values.
- 2026-05-31: CLI smoke coverage now spans wrong-type, arity, and payload mismatch diagnostics for constant choice constructors.
- 2026-05-31: CLI smoke coverage now checks the unknown choice-constructor diagnostic for choice-typed constant initializers.
- 2026-05-31: choice-typed constant initializers now diagnose unknown constructor calls with constant-type context.
- 2026-05-31: constant choice-constructor initializers now diagnose constructors that belong to a different declared choice type.
- 2026-05-27: nested generic choice constructor constants now recursively validate substituted payload constructors.
- 2026-05-27: generic choice constructor constants now have coverage for substituted payload success and mismatch diagnostics.
- 2026-05-27: constant initializers now support declared choice constructors and validate constructor arity and payload types.
- 2026-05-27: constant initializers now reject declared ordinary method calls with a constant-specific diagnostic.
- 2026-05-27: constant initializers now reject declared ordinary function calls with a constant-specific diagnostic.
- 2026-05-27: constant initializer semantic checks now share one expression traversal helper.
- 2026-05-27: constant initializers now reject runtime-only task, await, unsafe-call, intrinsic, and Pointer construction expressions.
- 2026-05-27: direct and indirect constant initializer cycles now produce semantic diagnostics before lowering.
- 2026-05-27: duplicate top-level constant names now produce a semantic diagnostic and keep references deterministic.
- 2026-05-27: constant initializers now cover forward constant references and diagnose unresolved constant names.
- 2026-05-27: pointer- and address-typed constants now validate initializer operand structure with constant-specific diagnostics.
- 2026-05-27: constant declarations now validate initializer type compatibility at the declaration site.
- 2026-05-26: top-level constants now participate in semantic expression type inference, including address operands and raw-write value checks.
- 2026-05-26: single-capture smoke helpers now share fixture analysis and capture-field assertion setup.
- 2026-05-26: await/join guidance wrappers now use named guidance and value-kind builders.
- 2026-05-26: async-placement and await-value diagnostics now use named message and requirement builders.
- 2026-05-26: current-requirement operand diagnostics now reuse named address-like and structural-expression requirement builders.
- 2026-05-26: unsafe intrinsic, unsafe call, and pointer construction boundary diagnostics now share unsafe-boundary message builders.
- 2026-05-26: receiver and `This` context diagnostics now use named subject and message builders.
- 2026-05-26: switch default and redundant-coverage diagnostics now share named message and coverage-subject builders.
- 2026-05-26: switch constructor duplicate-binding and arity diagnostics now use named message builders.
- 2026-05-26: mutable-local and receiver capture diagnostics now share named cannot-capture subject builders.
- 2026-05-26: task/thread value-boundary diagnostics now share message construction and focused assertion wrappers.
- 2026-05-26: thread/task future-marker result diagnostics and success checks now share generic result helpers.
- 2026-05-26: marker capture success smoke fixtures now share a single-capture success assertion helper.
- 2026-05-26: await/join guidance diagnostics now share current-requirement and cannot-action message construction.
- 2026-05-26: pointer/raw/volatile mismatch diagnostics now share pointer-element, value-element, and result-type message construction.
- 2026-05-26: pointer and address structural diagnostics now reuse current-requirement message construction.
- 2026-05-26: unsafe operand and index diagnostics now share current-requirement message construction.
- 2026-05-26: loop-control and receiver context diagnostics now share placement message helpers.
- 2026-05-26: switch missing-coverage and redundant-default diagnostics now share message construction helpers.
- 2026-05-26: switch value-pattern diagnostics now share value-pattern message construction.
- 2026-05-26: switch-constructor diagnostics now share constructor-pattern message construction.
- 2026-05-26: mutable-local and receiver capture diagnostics now share a cannot-capture assertion helper.
- 2026-05-26: task/thread value-return success helpers now share a concurrency-expression success helper.
- 2026-05-26: Transferable/Shareable result and thread-capture diagnostics now share future-marker assertion helpers.
- 2026-05-25: concurrency capture smoke assertions now share capture-field checking.
- 2026-05-25: await/join/return concurrency misuse diagnostics now share use-await/use-join assertion helpers.
- 2026-05-25: task and await placement diagnostics now share a concurrency-expression assertion helper.
- 2026-05-25: pointer field binding success coverage now uses shared fixture generation and success helpers.
- 2026-05-25: raw_offset source and raw_read binding mismatch diagnostics now use focused assertion helpers.
- 2026-05-25: Pointer construction source mismatch and pointer binding initializer diagnostics now reuse focused assertion helpers.
- 2026-05-25: Pointer construction arity and address-source diagnostics now use focused assertion helpers.
- 2026-05-25: index-access and unsafe-function call diagnostics now use focused assertion helpers.
- 2026-05-25: unsafe intrinsic and address-like operand diagnostics now use focused assertion helpers.
- 2026-05-25: receiver placement and receiver-parameter diagnostics now use focused assertion helpers.
- 2026-05-25: loop-control placement diagnostics now use focused assertion helpers.
- 2026-05-25: final switch missing zero-payload choice and nonfinal default diagnostics now use focused assertion helpers.
- 2026-05-25: switch multi-payload missing choice and duplicate constructor diagnostics now reuse focused assertion helpers.
- 2026-05-25: switch choice exhaustiveness and redundant default diagnostics now share focused assertion helpers.
- 2026-05-25: switch boolean default and missing value-pattern diagnostics now share focused assertion helpers.
- 2026-05-25: switch value-pattern mix, type mismatch, and duplicate diagnostics now share focused assertion helpers.
- 2026-05-25: switch constructor payload-shape, duplicate-binding, and arity diagnostics now share focused assertion helpers.
- 2026-05-25: switch low-level payload mismatch and wrong-choice variant semantics smoke fixtures now reuse focused diagnostic helpers.
- 2026-05-25: nested switch duplicate Wrap-pattern semantics smoke fixtures now share a path-based duplicate diagnostic helper.
- 2026-05-25: switch unknown-constructor semantics smoke fixtures now share a focused choice-variant diagnostic helper.
- 2026-05-25: ternary, branch, loop, and guard async/thread origin diagnostics now reuse focused await/return helpers.
- 2026-05-25: early await and async/thread return forwarding semantics smoke fixtures now share focused diagnostic helpers.
- 2026-05-25: task/thread value-return success semantics smoke fixtures now use focused assertion helpers alongside the shared value-boundary diagnostic helper.
- 2026-05-25: thread/task result safety success semantics smoke fixtures now use focused Transferable/Shareable assertion helpers.
- 2026-05-25: thread capture Transferable failure semantics smoke fixtures now share a focused diagnostic helper.
- 2026-05-25: task placement, invalid join receiver, and thread-return forwarding semantics smoke fixtures now share focused diagnostic helpers.
- 2026-05-25: address binding and address return semantics smoke fixtures now share focused structural address diagnostic helpers.
- 2026-05-25: pointer-constructor and raw_offset helper volatile_write mismatch semantics smoke fixtures now reuse the shared value/pointee diagnostic helper.
- 2026-05-25: nested, cast, and recovered volatile_write mismatch semantics smoke fixtures now reuse the shared value/pointee diagnostic helper.
- 2026-05-25: computed and indexed volatile_write mismatch semantics smoke fixtures now reuse the shared value/pointee diagnostic helper.
- 2026-05-25: volatile_read result and direct volatile_write value mismatch semantics smoke fixtures now share focused diagnostic helpers.
- 2026-05-25: pointer-constructor and raw_offset helper raw_write mismatch semantics smoke fixtures now reuse the shared value/pointee diagnostic helper.
- 2026-05-25: integer-cast and recovered raw_read raw_write mismatch semantics smoke fixtures now reuse the shared value/pointee diagnostic helper.
- 2026-05-25: indexed and nested-field raw_write mismatch semantics smoke fixtures now reuse the shared value/pointee diagnostic helper.
- 2026-05-25: computed raw_write pointer-sized mismatch semantics smoke fixtures now reuse the shared value/pointee diagnostic helper.
- 2026-05-25: raw_read return and raw_write value semantics smoke fixtures now share focused mismatch diagnostic helpers.
- 2026-05-25: address-return and address_of pointer-construction semantics smoke fixtures now share focused diagnostic helpers.
- 2026-05-24: generic raw_write pointer semantics smoke fixtures now share focused value/pointee diagnostic helpers.
- 2026-05-24: pointer-return and raw_offset pointer mismatch semantics smoke fixtures now share focused diagnostic helpers.
- 2026-05-24: pointer construction and pointer-typed binding semantics smoke fixtures now share focused diagnostic helpers.
- 2026-05-24: receiver `This` type semantics smoke fixtures now share focused context diagnostic assertion helpers.
- 2026-05-24: switch default mutation semantics smoke fixtures now share focused default diagnostic assertion helpers.
- 2026-05-24: payload choice switch exhaustiveness success semantics smoke fixtures now reuse the shared semantic success helper.
- 2026-05-24: nested switch-pattern success semantics smoke fixtures now reuse the shared semantic success helper.
- 2026-05-23: switch unknown-constructor/name-pattern semantics smoke fixtures now reuse shared fixture writers plus semantic diagnostic helpers.
- 2026-05-23: guard failure-path async-origin semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-23: while/repeat/for async/thread origin semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-23: if/switch branch async/thread origin semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-23: assignment and ternary async/thread origin semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-23: task-inside-async semantics smoke fixture now reuses the shared source writer plus semantic success helper.
- 2026-05-23: receiver-capture concurrency semantics smoke fixture now uses the focused receiver capture diagnostic helper.
- 2026-05-23: task/thread value-boundary and mutable-capture semantics smoke fixtures now share focused diagnostic helpers.
- 2026-05-23: thread/task result marker semantics smoke fixtures now share a thread-result Transferable diagnostic helper.
- 2026-05-23: thread/task capture marker semantics smoke fixtures now share a richer capture metadata assertion helper.
- 2026-05-23: concurrency capture classification semantics smoke fixture now reuses the shared source writer plus semantic analysis helper while preserving capture metadata assertions.
- 2026-05-23: task/thread consume-site semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-23: address-returning function semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-23: address-typed binding semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-23: non-integer cast and pointer-constructor volatile_write semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic helpers.
- 2026-05-22: recovered volatile_read value/cast volatile_write semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-22: integer literal and integer-cast volatile_write value semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-22: nested scalar-field and member-container volatile_write value semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-22: array and container-indexed volatile_write value semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-22: computed volatile_write value semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-22: direct volatile_write value semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-22: volatile_read return and typed-binding semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-22: record and indexed field raw_write pointer semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-22: raw_offset helper raw_write pointer-type semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-22: non-integer cast and helper pointer-constructor raw_write semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-22: recovered raw_read value/cast raw_write semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-21: integer literal and direct integer-cast raw_write value semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-21: method-returned container and member-container mismatch raw_write value semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-21: nested scalar-field raw_write value semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-21: helper-returned and member-container indexed raw_write value semantics smoke fixtures now reuse the shared source writer plus semantic success helpers.
- 2026-05-21: array-indexed raw_write value semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-21: switch-merged raw_write computed-value semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-21: rebound and branch-merged raw_write computed-value semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers.
- 2026-05-20: computed raw_write expression semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers for integer-sum, bitwise, and ternary pointer-sized value coverage.
- 2026-05-20: direct raw_write value-type semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers for exact mismatch, exact match, same-width integer, and pointer-sized mismatch coverage.
- 2026-05-20: raw_read return-type semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers for mismatch, exact match, same-width integer, and pointer-sized mismatch coverage.
- 2026-05-20: raw_read typed-binding semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers for mismatch, exact match, same-width integer, and pointer-sized mismatch coverage.
- 2026-05-20: pointer typed-binding and pointer-return semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers for address_of, nonpointer initializer, and raw_offset source coverage.
- 2026-05-20: pointer-construction semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers for unsafe-boundary, arity, source-shape, and address_of success coverage.
- 2026-05-20: unsafe-call boundary semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers for outside-unsafe rejection and unsafe-block success coverage.
- 2026-05-20: index-access semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers for non-integer and integer index coverage.
- 2026-05-20: raw/address operand-shape semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers for address_of, raw_read, raw_offset, volatile_read, and nested raw_offset coverage.
- 2026-05-20: unsafe-intrinsic semantics smoke fixtures now reuse the shared source writer plus semantic diagnostic/success helpers instead of manual source parsing and analyzer plumbing.
- 2026-05-20: await-success semantics smoke fixtures now reuse the shared concurrency fixture writer and semantic success helper instead of manual source parsing and analyzer plumbing.
- 2026-05-20: switch duplicate/default no-cascade CLI smoke assertions now avoid remaining single-use parse-result locals while preserving primary-versus-secondary diagnostic checks.
- 2026-05-20: no-cascade switch constructor-pattern CLI smoke fixtures now avoid redundant parse-result locals when asserting primary diagnostics without secondary missing-switch diagnostics.
- 2026-05-20: switch name-pattern and unknown-constructor CLI smoke fixtures now reuse the shared source writer plus parse failure helpers for unresolved constructor-pattern diagnostics.
- 2026-05-20: switch/repeat/for thread-origin and guard async-missing-origin CLI smoke fixtures now reuse the shared source writer plus parse failure helpers for await provenance diagnostics.
- 2026-05-20: subject-specific and nested-payload wrong-choice switch CLI smoke fixtures now use shared parse failure helpers for constructor/type mismatch diagnostics instead of manual argv assertions.
- 2026-05-20: nested constructor-pattern switch CLI smoke fixtures now avoid redundant parse-result locals, using direct parse helper assertions for duplicate-overlap and disjoint-success coverage.
- 2026-05-20: async/task provenance CLI smoke fixtures now reuse the shared source writer plus parse helpers for non-async task rejection, assignment/ternary/if/loop-preserved async-call provenance, ternary thread-await rejection, and guard failure-path isolation coverage.
- 2026-05-20: recovered `volatile_read` and helper-returned pointer `volatile_write` failure CLI smoke fixtures now reuse the shared source writer plus parse helpers for direct/member read recovery and direct/member/raw-offset helper pointer mismatch diagnostics.
- 2026-05-20: integer literal and integer-cast `volatile_write` CLI smoke fixtures now reuse the shared source writer plus parse helpers for literal, exact-cast, same-width-cast, wider-cast mismatch, and pointer-sized-cast mismatch coverage.
- 2026-05-20: array-indexed, member-container, nested-scalar-field, and helper-returned-container `volatile_write` CLI smoke fixtures now reuse the shared source writer plus parse helpers for shallow value recovery and pointer-sized mismatch coverage.
- 2026-05-20: direct and computed `volatile_write` CLI smoke fixtures now reuse the shared source writer plus parse helpers for exact mismatch, same-width success, pointer-sized mismatch, rebound, branch-merged, and switch-merged value-type coverage.
- 2026-05-20: `volatile_read` return and typed-binding CLI smoke fixtures now reuse the shared source writer plus parse helpers for exact, same-width, and mismatch result-type coverage.
- 2026-05-20: record pointer-field and member-field address pointer-constructor CLI smoke fixtures now reuse the shared source writer plus parse helpers for direct, indexed, rebound, and return-forwarded pointer/address recovery coverage.
- 2026-05-20: recovered raw-read and helper-returned pointer raw-write failure CLI smoke fixtures now reuse the shared source writer plus parse helpers for direct/member raw-read recovery and direct/member helper pointer mismatch diagnostics.
- 2026-05-20: integer literal and integer-cast raw-write CLI smoke fixtures now reuse the shared source writer plus parse helpers for literal, exact-cast, same-width-cast, wider-cast mismatch, and pointer-sized-cast mismatch coverage.
- 2026-05-20: array-indexed, member-container, nested-scalar-field, and helper-returned-container raw-write CLI smoke fixtures now reuse the shared source writer plus parse helpers for shallow value recovery and pointer-sized mismatch coverage.
- 2026-05-19: computed raw-write CLI smoke fixtures now reuse the shared source writer plus parse helpers for composed, rebound, branch-merged, and switch-merged value-type coverage.
- 2026-04-29: preserved explicit pointee types for `Pointer(...)` in annotated binding and pointer-return contexts, carried those declared return types plus `raw_offset(...)`-preserved pointer types through both top-level helper calls and receiver-aware method calls, recover explicit `Address`/`Pointer<T>` field types from simple member access on known record values, peel one pointee layer through straightforward indexed access on known pointer-typed values, and now also recover shallow element types from uniform array literals plus indexed `Array<T, N>`, `View<T>`, and `DynamicArray<T>` values so array-backed integer staging expressions can participate in the same low-level checks, with that same element recovery now covered through member-backed container fields, helper-returned container values, and nested scalar record-field access like `device.registers.status` too, while locking those shallow low-level types through simple local rebinding plus return forwarding and enforcing typed low-level operand/result rules by requiring inferable integer types for `raw_offset(...)` offsets and pointer-style index expressions, requiring `raw_read`/`volatile_read` results to match explicit expected binding or function-return types when those are known, requiring both `Pointer(address_of(...))` and `raw_offset(...)` in explicit `Pointer<T>` contexts to match shallowly known source storage/pointee types against `T` when those are recoverable from the expression, now using the same same-width fixed-size integer compatibility there as the read/write path already used so cases like `Int32` storage feeding `Pointer<UInt32>` no longer fail spuriously while pointer-sized and alias-style integer mismatches still do, extending that explicit pointee compatibility check to ordinary inferred pointer expressions too so typed pointer bindings/returns built from names, record fields, indexes, and helper-returned pointer values can no longer silently erase pointee mismatches, and now also specializing both generic callable/generic receiver-method returns and generic record field recovery from inferred argument, receiver, and record-instance types so helpers like `id_ptr<T>(Pointer<T>) -> Pointer<T>`, `id<T>(T) -> T`, `device.ptr(base)` on `Device<Int32>`, and direct member access like `box.value` on `Box<Int32>` preserve shallow low-level `Pointer<T>`, scalar, and `Address` information across call sites and field access instead of collapsing to unresolved generic names, with the same receiver-aware matching also feeding generic async-method awaitability and generic unsafe-method boundary checks, while the parallel `Address` path is explicitly locked in through field-, index-, and helper-returned success coverage rather than only bare `address_of(...)` examples, recovering explicit pointee information through nested `Pointer(address_of(...))` plus `raw_offset(...)` chains so downstream `raw_read`/`volatile_read` and write-site checks can fire on direct read-transform-write expressions, locking that same nested MMIO/read-transform-write behavior through helper-returned and receiver-method pointer chains rather than only top-level local rebinding, classifying built-in integer types enough to allow same-width fixed-size reinterpret-style compatibility across read expectations, direct write values, and integer-cast writes like `Int32` into `UInt32` while still requiring exact matches for pointer-sized integers and alias-style types such as `IntSize`, `UIntSize`, `Byte`, and `Char`, preserving that same shallow integer classification through small computed expressions like integer-preserving unary/binary forms, compatible integer ternaries, and computed nested field expressions, and explicitly covering local rebinding plus both `if`- and `switch`-branch merge paths so those computed integer types remain available to downstream `raw_write`/`volatile_write` checks after simple statement-level shaping.
- 2026-04-30: generic `choice` constructor-pattern payload names now specialize from the switched value type during semantic binding, so cases like `Some(value)` over `Maybe<Int32>` preserve a concrete payload type for downstream checks instead of binding `value` as untyped, and this is now covered through raw low-level write success/failure regressions that prove the same-width integer compatibility and pointee mismatch diagnostics fire correctly from switch-bound payload names.
- 2026-04-30: top-level switch constructor-pattern head and arity validation is now also subject-type-aware, so a `switch` over `Result<Int64>` rejects `Some(value)` even if `Some` exists on some other declared `choice`, and same-name variants across different `choice` types no longer collide through the old global arity map when validating patterns like `Some` versus `Some(value)`.
- 2026-04-30: nested call-shaped constructor subpatterns now inherit payload `choice` types during semantic validation too, so forms like `Wrap(Some(value))` are checked against the concrete payload type instead of only validating payload shape, and same-name nested constructors no longer collide with unrelated top-level `choice` variants when their payload arities differ; wrapped nested payload-name bindings through shapes like `Node(head, Node(next, tail))` are also now explicitly covered by low-level write regressions so the `Box<...>` path keeps carrying concrete payload types into downstream checks.
- 2026-04-30: ordinary non-constructor switch value patterns now also produce a first shallow type-consistency diagnostic against the switched expression, reusing the existing integer compatibility policy so `1 as Int32` can still match `UInt32` while obvious mismatches like `Text` against `Bool` are rejected explicitly.
- 2026-04-30: switch value-pattern semantics now also reject exact repeated literal arms for booleans, integers, and strings, which gives the first overlap-style diagnostic on ordinary value switches without claiming broader exhaustiveness or symbolic equivalence yet.
- 2026-05-07: switch value-pattern duplicate detection now recognizes small integer constant-equivalence cases, including integer literals repeated through same-width cast forms like `1` and `1 as Int32`, while still avoiding broader constant evaluation.
- 2026-05-07: boolean value switches now reject redundant `default` arms when both `true` and `false` value patterns are present, while the no-default exhaustive form remains valid.
- 2026-05-07: enum-like `choice` switches now reject redundant `default` arms when every declared zero-payload variant is covered by a bare constructor pattern, while the same exhaustive constructor set without `default` remains valid; payload-bearing choices are intentionally outside this first rule.
- 2026-05-07: enum-like `choice` switches now also reject duplicate bare constructor arms for valid zero-payload variants, matching the existing duplicate-value-pattern behavior without extending the rule to payload-bearing constructor patterns yet.
- 2026-05-07: enum-like `choice` switches without `default` now report the first missing zero-payload variant when otherwise-valid bare constructor arms do not cover every declared variant; this remains intentionally narrower than full payload-pattern exhaustiveness.
- 2026-05-07: boolean switches without `default` now report the missing `true` or `false` value arm when exactly one boolean literal arm is present, reusing the same narrow no-cascade policy as enum-like choice exhaustiveness.
- 2026-05-07: switch exhaustiveness diagnostics now have explicit no-cascade regression coverage for duplicate boolean arms without `default`, so overlap errors remain primary and do not also emit missing-arm diagnostics.
- 2026-05-07: enum-like `choice` switch exhaustiveness now has the same explicit no-cascade regression coverage for duplicate bare constructor arms without `default`, keeping the duplicate-constructor diagnostic primary over missing-variant reporting.
- 2026-05-07: payload-bearing `choice` switch overlap now has a first narrow rule: duplicate top-level constructor arms with valid name-only payload patterns such as `Some(value)` and `Some(other)` are rejected without attempting broader payload-pattern exhaustiveness.
- 2026-05-07: payload-bearing constructor overlap now has explicit no-cascade regression coverage, so a duplicate constructor arm like `Both(value, value)` reports the constructor overlap rather than also reporting duplicate payload binding names.
- 2026-05-08: payload-bearing `choice` switch overlap now also rejects exact duplicate all-literal payload constructor arms such as `Int(1)` followed by `Int(1)`, while mixed name/literal and nested payload overlap remain out of scope.
- 2026-05-08: literal payload constructor overlap now has explicit no-cascade CLI coverage too, ensuring nested duplicate literal payloads remain constructor-overlap diagnostics rather than leaking top-level value-pattern duplicate wording.
- 2026-05-08: payload literal constructor overlap now reuses the same small integer constant-equivalence rule as top-level value patterns, so `Int(1)` followed by `Int(1 as Int64)` is rejected without introducing a general constant evaluator.
- 2026-05-08: simple payload constructor overlap now treats name-binding payloads as wildcards against literal payloads, so `Int(value)` followed by `Int(1)` is rejected while nested payload-pattern overlap remains deferred.
- 2026-05-08: wildcard/literal payload overlap now has explicit CLI no-cascade coverage, keeping mixed simple-payload overlap diagnostics separate from top-level value-pattern duplicate wording.
- 2026-05-08: multi-payload simple constructor overlap is now covered explicitly for partial wildcard/literal matches such as `Both(left, 1)` followed by `Both(other, 1)`, still without attempting nested pattern reasoning.
- 2026-05-08: multi-payload simple constructor overlap now also has disjoint-literal regression coverage, so `Both(left, 1)` followed by `Both(other, 2)` remains valid when the literal-constrained positions do not overlap.
- 2026-05-08: wildcard/literal payload overlap now has order-reversed regression coverage too, so `Int(1)` followed by `Int(value)` is rejected symmetrically with `Int(value)` followed by `Int(1)`.
- 2026-05-08: mixed simple payload non-overlap now has leading-literal regression coverage too, so `Both(1, left)` followed by `Both(2, right)` remains valid when the first constrained payload differs.
- 2026-05-08: nested payload constructor overlap now has a first narrow implementation for identical nested simple constructor shapes, so `Wrap(Some(value))` followed by `Wrap(Some(other))` is rejected without attempting broader nested pattern algebra.
- 2026-05-08: nested payload constructor overlap now also has literal boundary coverage, so `Wrap(Some(1))` followed by `Wrap(Some(1))` is rejected while `Wrap(Some(1))` followed by `Wrap(Some(2))` remains valid.
- 2026-05-08: nested payload constructor overlap now recurses through rendered simple constructor keys for wildcard/literal checks too, so both `Wrap(Some(value))` followed by `Wrap(Some(1))` and the reverse order are rejected.
- 2026-05-08: nested multi-payload constructor overlap now has boundary coverage too, so `Wrap(PairSome(left, 1))` followed by `Wrap(PairSome(other, 1))` is rejected while `Wrap(PairSome(left, 1))` followed by `Wrap(PairSome(other, 2))` remains valid.
- 2026-05-08: nested zero-payload constructor names are now subject-aware instead of wildcard bindings, so `Wrap(Some(value))` and `Wrap(Empty)` remain distinct while duplicate `Wrap(Empty)` arms are rejected.
- 2026-05-08: duplicate nested zero-payload constructor overlap now has no-default no-cascade coverage, keeping duplicate `Wrap(Empty)` as the only diagnostic when future exhaustiveness checks grow around payload-bearing choices.
- 2026-05-08: nested switch-pattern smoke fixtures now share small local helpers for common `Boxed<Maybe<T>>` and `Boxed<PairMaybe<T>>` source generation, reducing repeated fixture boilerplate while preserving the same parity cases.
- 2026-05-08: nested switch-pattern duplicate diagnostic assertions now use focused local helpers in the semantics and CLI smoke suites, keeping the repeated `Wrap(...)` overlap expectation in one place per suite.
- 2026-05-08: nested switch-pattern CLI success assertions now use a local parse-success helper too, keeping the repeated parsed-output contract centralized for nearby positive smoke cases.
- 2026-05-08: deeper nested constructor overlap now has semantics and CLI coverage, so `Wrap(Hold(Some(value)))` followed by `Wrap(Hold(Some(other)))` is rejected through recursive payload-key comparison beyond one nested constructor level.
- 2026-05-08: deeper nested constructor non-overlap now has complementary coverage too, so `Wrap(Hold(Some(1)))` followed by `Wrap(Hold(Some(2)))` remains valid when the innermost literal payloads differ.
- 2026-05-08: deeper nested wildcard/literal constructor overlap now has bidirectional coverage, so `Wrap(Hold(Some(value)))` and `Wrap(Hold(Some(1)))` collide in either order through the recursive payload-key path.
- 2026-05-08: deeper nested zero-payload constructor distinction now has coverage too, so `Wrap(Hold(Some(value)))` and `Wrap(Hold(Empty))` remain distinct while duplicate `Wrap(Hold(Empty))` arms are rejected.
- 2026-05-08: payload-bearing `choice` switch exhaustiveness now has a narrow full-variant coverage rule: constructor arms with only binding-name payloads, such as `Some(value)`, cover that variant for redundant-default detection, so a `Maybe<T>` switch covering `Some(value)` plus `Empty` rejects a trailing `default` while the same arm set without `default` remains valid; literal-constrained and nested constructor arms are not treated as exhaustive.
- 2026-05-09: payload-bearing `choice` switches without `default` now report the first missing variant when the same narrow full-variant coverage model can prove one is uncovered, while duplicate payload-constructor arms keep their overlap diagnostic primary and suppress the missing-variant follow-up.
- 2026-05-09: literal-constrained payload constructor arms now have explicit exhaustiveness boundary coverage: `Some(1)` plus `Empty` still accepts a trailing `default`, while the no-default form reports `Some` as missing when the literal arm does not cover the whole payload-bearing variant.
- 2026-05-09: nested payload constructor arms now have matching exhaustiveness boundary coverage: `Wrap(Some(value))` plus `Blank` still accepts a trailing `default`, while the no-default form reports `Wrap` as missing when the nested pattern does not cover the whole outer payload-bearing variant.
- 2026-05-09: partial multi-payload constructor arms now have the same exhaustiveness boundary coverage: `Both(left, 1)` plus `Empty` still accepts a trailing `default`, while the no-default form reports `Both` as missing when one payload position is literal-constrained.
- 2026-05-09: payload-bearing choice exhaustiveness smoke fixtures now share local fixture writers across semantic and CLI coverage, keeping the full-cover, literal-boundary, nested-boundary, multi-payload-boundary, and no-cascade cases aligned without repeating source text setup.
- 2026-05-09: payload-bearing choice exhaustiveness now has order-reversed smoke coverage too, so `Empty` before `Some(value)` remains exhaustive while `Empty` before literal-constrained `Some(1)` still reports `Some` as missing.
- 2026-05-09: payload-bearing choice exhaustiveness semantic smoke assertions now share a local single-diagnostic helper, keeping the repeated line/message checks consistent as new boundary cases are added.
- 2026-05-09: payload-bearing choice exhaustiveness now has multi-payload-variant missing-order coverage, so switches over choices with `First(value)`, `Second(value)`, and `Empty` report the first declared uncovered payload-bearing variant deterministically.
- 2026-05-09: multi-payload-variant choice exhaustiveness now also has positive coverage, so full-cover arms for `First(value)`, `Second(value)`, and `Empty` are accepted without a `default`.
- 2026-05-09: multi-payload-variant choice exhaustiveness now rejects redundant trailing defaults too, so full-cover arms for `First(value)`, `Second(value)`, and `Empty` followed by `default` report the same all-choice-variants-covered diagnostic.
- 2026-05-09: multi-payload-variant choice exhaustiveness now has no-cascade duplicate coverage, so duplicate `First(...)` arms report the constructor-overlap diagnostic without also emitting missing-variant follow-up errors.
- 2026-05-09: switch choice-coverage bookkeeping in the semantic analyzer now lives behind a small helper structure, centralizing remaining-variant tracking, full-coverage checks, and declaration-order first-missing queries without changing diagnostics.
- 2026-05-09: mixed value/constructor switch patterns now have no-default no-cascade coverage, so the pattern-kind mixing diagnostic stays primary and suppresses missing-variant follow-up errors.
- 2026-05-09: invalid constructor-pattern arity now has no-default no-cascade coverage too, so missing or extra payload diagnostics remain primary and suppress choice-exhaustiveness follow-up errors.
- 2026-05-09: invalid constructor-pattern heads now have no-default no-cascade coverage, so unknown variants and variants from the wrong switched choice type suppress choice-exhaustiveness follow-up diagnostics.
- 2026-05-09: invalid constructor payload shapes now have no-default no-cascade coverage, so unsupported payload-expression diagnostics remain primary and suppress choice-exhaustiveness follow-up diagnostics.
- 2026-05-09: duplicate constructor payload bindings now have direct and nested no-default no-cascade coverage, so duplicate-binding diagnostics remain primary and suppress choice-exhaustiveness follow-up diagnostics.
- 2026-05-09: redundant-default diagnostics are now gated on prior valid switch patterns, so earlier duplicate value-pattern errors suppress redundant-default follow-up diagnostics.
- 2026-05-09: redundant-default no-cascade coverage now also spans zero-payload and payload-bearing choice switches, keeping duplicate constructor diagnostics primary when an otherwise-exhaustive choice switch has a trailing default.
- 2026-05-09: default structural diagnostics now have branch-analysis no-cascade coverage, so non-final and duplicate semantic defaults suppress unrelated diagnostics from their branch bodies.
- 2026-05-09: CLI switch no-cascade assertions now share a parse-failure helper that checks both required primary diagnostics and forbidden cascade diagnostics.
- 2026-05-09: semantic switch fixture assertions now share a fixture-level single-diagnostic helper, reducing repeated analyze-then-assert boilerplate across no-cascade and exhaustiveness coverage.
- 2026-05-09: `List<T>` constructor-pattern smoke fixtures now share local source writers across semantic and CLI tests, keeping invalid payload shape, duplicate binding, and arity diagnostics aligned.
- 2026-05-09: wrong-choice constructor smoke fixtures now share local `Maybe<T>`/`Result<T>` source writers across semantic and CLI tests, keeping top-level and nested wrong-choice diagnostics aligned.
- 2026-05-09: subject-specific constructor arity smoke fixtures now share local same-name `Some` source writers across semantic and CLI tests, keeping top-level zero-payload and nested multi-payload success coverage aligned.
- 2026-05-09: generic constructor payload raw-write smoke fixtures now share local `Maybe<T>` source writers across semantic and CLI tests, keeping payload type-binding success and pointer-element mismatch diagnostics aligned.
- 2026-05-09: nested list constructor raw-write smoke fixtures now share local `List<T>` source writers across semantic and CLI tests, keeping wrapped payload type-binding success and mismatch diagnostics aligned.
- 2026-05-09: nested list async-capture smoke fixtures now share local `List<T>` source writers across semantic and CLI tests, keeping `Node(head, Node(next, tail))` binding and `next` task-capture coverage aligned.
- 2026-05-09: top-level list async-capture smoke fixtures now share local `List<T>` source writers across semantic and CLI tests, keeping `Node(head, tail)` binding and immutable outer-local capture coverage aligned.
- 2026-05-09: unknown constructor no-cascade smoke fixtures now share local `Maybe<T>` source writers across semantic and CLI tests, keeping the primary `Missing(...)` diagnostic aligned.
- 2026-05-09: invalid constructor payload-shape smoke assertions now share the existing focused semantic and CLI failure helpers, keeping the `Node(head + 1, tail)` diagnostic checks aligned with the shared `List<T>` fixture writer.
- 2026-05-09: duplicate constructor payload-binding smoke assertions now share the existing focused semantic and CLI failure helpers, keeping direct and nested `head` rebinding diagnostics aligned with the shared `List<T>` fixture writer.
- 2026-05-09: constructor arity smoke assertions now share the existing focused semantic and CLI failure helpers, keeping missing-payload `Node(head)` and extra-payload `Empty(value)` diagnostics aligned with the shared `List<T>` fixture writer.
- 2026-05-09: constructor/value pattern-mixing smoke fixtures now share local source writers and focused failure helpers across semantic and CLI tests, keeping both ordering diagnostics and the no-default no-cascade check aligned.
- 2026-05-17: mismatched value-pattern type smoke fixtures now share local `Bool` switch source writers and focused failure helpers across semantic and CLI tests, keeping the `Text` arm diagnostic aligned.
- 2026-05-17: same-width integer value-pattern smoke fixtures now share local `UInt32` switch source writers and focused success helpers across semantic and CLI tests, keeping the `1 as Int32` acceptance case aligned.
- 2026-05-17: duplicate boolean value-pattern smoke fixtures now share local `Bool` switch source writers and focused failure helpers across semantic and CLI tests, keeping the direct duplicate and no-default no-cascade diagnostics aligned.
- 2026-05-17: duplicate string value-pattern smoke fixtures now share local `Text` switch source writers and focused failure helpers across semantic and CLI tests, keeping the `"ready"` duplicate diagnostic aligned.
- 2026-05-17: duplicate integer-cast value-pattern smoke fixtures now share local `UInt32` switch source writers and focused failure helpers across semantic and CLI tests, keeping the `1` versus `1 as Int32` duplicate diagnostic aligned.
- 2026-05-17: redundant boolean default smoke fixtures now share local arm-list `Bool` switch source writers and focused helpers across semantic and CLI tests, keeping the redundant-default, duplicate-suppression, and exhaustive-without-default cases aligned.
- 2026-05-17: missing boolean value-pattern smoke fixtures now share the arm-list `Bool` switch source writer and focused failure helpers across semantic and CLI tests, keeping the one-arm missing-`false` diagnostic aligned.
- 2026-05-17: zero-payload choice redundant-default smoke fixtures now share local arm-list `IOError` switch source writers and focused helpers across semantic and CLI tests, keeping the redundant-default, duplicate-suppression, and exhaustive-without-default cases aligned.
- 2026-05-17: missing zero-payload choice variant smoke fixtures now share the arm-list `IOError` switch source writer and focused failure helpers across semantic and CLI tests, keeping the missing-`PermissionDenied` diagnostic aligned.
- 2026-05-17: duplicate zero-payload choice constructor smoke fixtures now share the arm-list `IOError` switch source writer and focused failure helpers across semantic and CLI tests, keeping the duplicate-`Closed` and no-missing-variant diagnostics aligned.
- 2026-05-17: duplicate payload choice constructor smoke fixtures now reuse the shared `Maybe<T>` and `PairChoice` switch source writers plus focused helpers across semantic and CLI tests, keeping the duplicate-`Some(...)`, duplicate-`Both(...)`, and no-binding-cascade diagnostics aligned.
- 2026-05-17: literal payload constructor overlap smoke fixtures now share a local arm-list `Number` switch source writer and focused helpers across semantic and CLI tests, keeping exact literal, equivalent integer-cast, and wildcard/literal ordering diagnostics aligned.
- 2026-05-17: multi-payload constructor overlap smoke fixtures now reuse the shared `PairChoice` switch source writer and focused helpers across semantic and CLI tests, keeping partial-overlap failure and disjoint-literal success diagnostics aligned.
- 2026-05-17: structural default semantic smoke fixtures now reuse the arm-list `Bool` switch source writer and a shared mutated-switch analyzer helper, keeping multiple-default and nonfinal-default AST-invariant diagnostics aligned without repeated parser/analyzer setup.
- 2026-05-17: structural default CLI no-cascade coverage now reuses the arm-list `Bool` switch source writer too, keeping the nonfinal-default parse failure fixture aligned with the semantic smoke fixture shape.
- 2026-05-18: loop-control smoke fixtures now share local source writers and existing semantic/CLI assertion helpers, keeping `break`/`continue` inside/outside loop coverage aligned without repeated parser or compiler-app setup.
- 2026-05-18: receiver and `This` diagnostic smoke fixtures now share local source writers plus existing semantic/CLI assertion helpers, keeping ordinary-function, local-annotation, and receiver-parameter coverage aligned with less parser/compiler-app boilerplate.
- 2026-05-18: structural concurrency smoke fixtures now share local package-level source writers plus existing semantic/CLI assertion helpers for `task`/`thread` body-boundary, mutable-capture, and receiver-capture diagnostics.
- 2026-05-18: typed thread-capture marker smoke fixtures now reuse the shared concurrency source writer and existing semantic/CLI assertion helpers across owned, generic, `Transferable`, and `Shareable` coverage.
- 2026-05-18: task-shareable and thread/task result marker smoke fixtures now reuse the shared concurrency source writer and existing semantic/CLI assertion helpers, keeping marker result coverage aligned without repeated parser/compiler-app setup.
- 2026-05-18: async join/thread-value CLI smoke fixtures now reuse the shared concurrency source writer and parse-failure helper, keeping task-join, async-call-join, and bare-thread return diagnostics aligned without direct compiler-app setup.
- 2026-05-18: early async/provenance semantic smoke fixtures now reuse the shared concurrency source writer and single-diagnostic helper for await misuse and task/thread return-forwarding diagnostics.
- 2026-05-18: early async/provenance CLI smoke fixtures now reuse the shared concurrency source writer plus parse-failure helper for await misuse and task/thread return-forwarding diagnostics, matching the semantic fixture cleanup.
- 2026-05-19: first unsafe/MMIO CLI smoke fixture cluster now reuses the shared source writer plus parse success/failure helpers for unsafe intrinsic boundaries, operand-shape checks, index checks, and unsafe-call boundary coverage.
- 2026-05-19: pointer-construction CLI smoke fixtures now reuse the shared source writer plus parse success/failure helpers for unsafe-boundary, typed address-of, arity, source-shape, and direct address-of success coverage.
- 2026-05-19: pointer-typed binding and pointer-return CLI smoke fixtures now reuse the shared source writer plus parse success/failure helpers for structural pointer checks and shallow pointee compatibility coverage.
- 2026-05-19: generic helper-returned and receiver-method pointer CLI smoke fixtures now reuse the shared source writer plus parse helpers for raw-write same-width success and pointee mismatch diagnostics.
- 2026-05-19: pointer raw-offset and address binding/return CLI smoke fixtures now reuse the shared source writer plus parse helpers for typed pointer offsets, address-shape diagnostics, and field/index/helper address success coverage.
- 2026-05-19: generic record pointer/scalar field CLI smoke fixtures now reuse the shared source writer plus parse helpers for raw-write pointee checks and address-return field recovery coverage.
- 2026-05-19: raw-read typed binding and return CLI smoke fixtures now reuse the shared source writer plus parse helpers for exact, same-width, and mismatch result-type coverage.
- 2026-05-19: direct raw-write value-type CLI smoke fixtures now reuse the shared source writer plus parse helpers for exact mismatch, same-width integer success, and pointer-sized integer failure coverage.
- 2026-06-04: final and return-position ternary expressions now propagate declared expected types into each arm before relying on whole-ternary inference, so ordinary mismatches, generic choice-constructor payload mismatches, and `raw_read`/`volatile_read` result mismatches are diagnosed in both semantic and CLI smoke coverage.
- 2026-06-04: nested final-container ternary smoke coverage now pins the same expected-type propagation through trailing `unsafe`, final `if ... else`, and final `switch` containers for both `raw_read` and `volatile_read` success and mismatch paths.
- 2026-06-04: generic choice-constructor ternary smoke coverage now spans trailing `unsafe`, final `if ... else`, and final `switch` containers, keeping `Maybe<UInt32>` expected context available to `Some(...)` and `Empty` arms in semantic and CLI paths.
- 2026-06-04: pointer/address-producing ternary smoke coverage now pushes expected return context into `raw_offset(...)`, `Pointer(address_of(...))`, and `address_of(...)` arms across direct return/final expressions and nested final containers.
- 2026-06-04: typed binding and assignment ternary smoke coverage now preserves expected context for `Maybe<UInt32>` constructor arms and `Pointer<T>` raw-offset arms, including assignment-time pointer/address validation.
- 2026-06-04: function and method call argument ternary smoke coverage now preserves expected context for `Maybe<UInt32>` constructor arms and `Pointer<T>` raw-offset arms, including pointer-typed method arguments.
- 2026-06-11: final LLVM `if`/`switch` lowering now records structured first-failure categories for malformed shapes, conditions/subjects, arms/cases, patterns, and merge mismatches; nested expression failure details remain visible in final control-flow diagnostics, with direct malformed-`if` and end-to-end `if`/`switch` regression coverage.
- 2026-06-11: function-local LLVM lowering state now lives in a dedicated neutral `function_lowering_state.hpp`; expression, control-flow, and function emitters share `FunctionLoweringState` for bindings, SSA/CFG counters, and distinct structured failures without assigning ownership to the expression emitter.
- 2026-06-12: LLVM lowering failure text now lives in a dedicated `lowering_diagnostics` component; exhaustive direct smoke coverage pins every expression/control-flow failure category and detail composition while emitter integration diagnostics remain unchanged.
- 2026-06-12: LLVM lowering failure enums and records now live in `lowering_failures.hpp`, and `LoweringFailures` is passed separately from `FunctionLoweringState`; mutable bindings/SSA/CFG state no longer owns diagnostic lifecycle data.
- 2026-06-12: expression and control-flow lowering now pass a non-owning `FunctionLoweringSession` through public and recursive emitter APIs; it bundles references to separately owned state and failures, reducing parameter growth without merging ownership.
- 2026-06-12: immutable module lowering data and string constants now live behind neutral `LoweringEmissionContext`; expression, control-flow, and function emission no longer depend on an expression-emitter-owned context type.
- 2026-06-12: lowered scalar expression and inferred-type records now live in neutral `lowered_value.hpp`; function state, expression emission, and control-flow emission consume the shared model directly, and the control-flow public API no longer depends on the expression-emitter header.
- 2026-06-12: value-bearing statement extraction and immutable `let` lowering now live in a dedicated `statement_emitter` component; function prefixes and control-flow arm/case prefixes share it, with direct success, statement-shape, SSA-binding, and initializer-diagnostic smoke coverage.
- 2026-06-12: value-producing statement-block traversal now lives in `statement_emitter`; ordinary branch vectors and pointer-owned switch-case vectors normalize into one prefix/final-value policy, while nested `if`/`switch` CFG lowering remains an explicit callback owned by control-flow emission.
- 2026-06-12: final `if`/`switch` lowering now isolates visible immutable bindings through `ImmutableBindingScope`; sibling paths reset to one snapshot and all early failure/success exits restore it automatically, while deterministic local-name, temporary, block, and current-block state deliberately remains function-global.
- 2026-06-12: LLVM CFG text formatting now lives in the stateless `llvm_cfg` component; ternary, final `if`, and final `switch` lowering share golden-covered label, branch, switch-table, unreachable, and phi syntax while retaining semantic and predecessor-state ownership.
- 2026-06-12: final scalar switch case/default validation, literal/cast pattern lowering, and deterministic case/default/merge/fallback block naming now live in `switch_plan`; direct coverage pins explicit/no-default plans plus duplicate-default and unsupported-pattern failures before CFG text emission.
- 2026-06-12: ternary, final `if`, and final `switch` result compatibility and non-owning phi-input assembly now live in `merge_plan`; direct coverage pins common type/signedness propagation, ordered predecessors, empty/null rejection, and type/signedness mismatch details.
- 2026-06-12: ternary and final `if` deterministic then/else/merge block naming now lives in `conditional_plan`; direct coverage pins both naming families while emitters retain block-index allocation, branch lowering, predecessor tracking, and merge emission.
- 2026-06-12: ternary and final `if` branch-label execution, predecessor capture, merge planning, phi emission, and current-block transitions now live in `conditional_emitter`; non-owning callback coverage pins success, nested exits, between-arm policy, arm failures, and merge mismatch metadata while callers retain lowering and diagnostics.
- 2026-06-12: final switch dispatch, case-label execution, predecessor capture, no-default fallback, merge planning, phi emission, and current-block transitions now live in `switch_emitter`; direct callback coverage pins explicit/no-default success, nested exits, per-case policy, empty/case failures, and mismatch metadata.
- 2026-06-12: successful conditional and switch merge finalization now lives in `merge_emitter`; direct coverage pins merge labels, current-block transitions, deterministic temporary allocation, phi text, signedness propagation, and the returned lowered value.
- 2026-06-12: straight-line scalar `var` declarations, mutable-local assignments, and mutable reads now lower through explicit LLVM `alloca`, `store`, and `load` instructions; direct statement and function-emitter coverage pins typed storage, deterministic names, reassignment, and returned values.
- 2026-06-12: final value-producing `if` and `switch` arms now accept leading scalar `var` declarations and name-target assignments; branch scope snapshots both immutable and mutable visibility while stores to inherited outer slots remain runtime-visible across the selected path.
- 2026-06-12: initial LLVM `while` lowering now emits deterministic condition/body/exit blocks, reevaluates boolean conditions against current mutable scalar storage, and supports assignment-only loop bodies before continuing into the function's final value.
- 2026-06-12: LLVM `while` bodies now also lower direct call expression statements with supported scalar results, preserving deterministic SSA numbering while intentionally discarding the result; `Unit` and member-call statements remain deferred.
- 2026-06-12: direct terminal `break` and `continue` now lower inside LLVM `while` bodies through a nearest-loop target stack; statements after a loop-control terminator remain rejected until nested conditional statement lowering can model multiple body exits.
- 2026-06-12: statement-level `if` now lowers recursively inside LLVM `while` bodies, tracking fallthrough versus terminated branches so conditional `break`/`continue` emit only valid live merge edges; fully terminating `if ... else` blocks omit unreachable merge blocks.
- 2026-06-15: LLVM `while` bodies now support scoped loop-local `let` and scalar `var` declarations; binding visibility is restored after the loop and between nested `if` arms while runtime stores to outer mutable slots remain visible.
- 2026-06-15: direct `Unit` call statements now lower in LLVM `while` bodies as `call void` without inventing an unused SSA result, while scalar-result call statements continue to use the existing discarded-value path.
- 2026-06-15: LLVM call argument lowering and call-instruction formatting now live in a shared `call_emitter` component, so value-producing calls and direct `Unit` statement calls use one signature/operand/C ABI adapter emission policy.
- 2026-06-15: direct `Unit` call statement diagnostics now distinguish arity mismatches from argument-lowering failures, preserving targeted unknown-name/type details instead of falling back to a generic unsupported-call message.
- 2026-06-15: member-call statement lowering now fails with an explicit unsupported-member-call diagnostic for both `receiver.method()` and `receiver?.method()` call shapes, instead of falling through to generic result-type inference failure.
- 2026-06-15: `LoweringContext` now collects receiver-qualified method signatures from `implements` and `extend` blocks into a dedicated method model, preserving receiver type names and lowered parameter/return metadata without enabling member-call emission yet.
- 2026-06-15: lowered method lookup now resolves `(receiver type, method name)` pairs with explicit `found`, `not_found`, and `ambiguous` outcomes, avoiding source-order selection when duplicate method signatures are present.
- 2026-06-15: function lowering state now keeps source-level type-name bindings for parameters and annotated locals, and a query-only member-call receiver helper infers direct-name receiver type plus method name for `receiver.method()` and `receiver?.method()` without enabling member-call emission.
- 2026-06-15: member-call statement diagnostics now compose receiver inference with lowered method lookup, distinguishing unsupported receiver shapes, unknown receiver types, unknown methods, ambiguous methods, and non-lowerable targets.
- 2026-06-15: direct scalar member-call statements now lower through explicit receiver arguments and the shared call emitter; null-safe member-call statements remain diagnostic-only.
- 2026-06-15: ordinary function bodies now dispatch non-terminal call statements through the same call-statement helper as while bodies, so direct and member call statements can appear before the final return expression.
- 2026-06-15: `Unit`-returning function bodies now lower supported leading statements and explicit naked returns through a dedicated void path that emits `ret void` instead of short-circuiting the whole body.
- 2026-06-15: lowered method signatures now get deterministic internal symbol names such as `method.Device.read` and `method.Box_UInt32_.reset`, giving future receiver-aware emission a stable LLVM target while member-call emission remains disabled.
- 2026-06-15: scalar-subset method definitions now emit after top-level functions using stable lowered method symbols, and direct member-call expressions on scalar receivers now call those methods through explicit receiver arguments while member-call statements and null-safe member calls remain diagnostic-only.
- 2026-06-15: receiver-self method parameters now lower through the concrete receiver type for supported scalar receivers, so `extend UInt32` methods with `this: shared This` emit an `i32 %this` parameter while aggregate receiver layout remains unsupported.
- 2026-06-15: `Unit`-returning function bodies now recurse through supported statement blocks instead of short-circuiting, covering statement-level `if`/`switch`, `repeat`, provisional array-literal `for`, `unsafe`, `defer`, direct call/member-call statements, and naked returns before emitting `ret void`; unsafe-function declarations and raw MMIO lowering remain future work.
- 2026-06-15: scoped `defer` lowering now records cleanup blocks per lexical scope and replays them on fallthrough, explicit `return`, and loop-control exits in the existing function-body and loop-body lowering paths; cleanup blocks can now schedule additional defers that are replayed recursively in LIFO order before scope exit, while cleanup blocks themselves still must fall through.
- 2026-06-15: `Address` now maps to LLVM `i64` in lowering, and `Pointer(...)` now lowers through `inttoptr` from an `i64` source so the new unsafe-block smoke path can compile without implementing raw memory intrinsics yet.
- 2026-06-15: `guard ... else` now lowers as an explicit early-exit branch in both void and non-void function bodies; failure blocks can emit direct `return` statements, and non-void statement-level `if` bodies can now lower early-return branches before a later final expression or final control-flow statement.
- 2026-06-15: non-final `switch` statements in non-`Unit` function bodies now lower through the same early-exit path as `guard` and `if`, so individual cases can return early while other cases fall through to later statements after the switch.
- 2026-06-15: order-sensitive regressions now pin multiple nested defers within the same cleanup block.
- 2026-06-15: order-sensitive regressions now also pin recursive defer replay on loop-control exits.
- 2026-06-15: order-sensitive regressions now also pin recursive defer replay on `for` continue exits and `repeat` break exits.
- 2026-06-15: order-sensitive regressions now also pin recursive defer replay through nested `unsafe` blocks that contain loop-control exits.
- 2026-06-15: LLVM `while`, `repeat`, and `for` bodies now also accept nested `unsafe` blocks, reusing the existing cleanup replay path so `defer` blocks inside `unsafe` continue to run before `break` and `continue`.
- 2026-07-19: `CompilePipelineOptions` now exposes `source_drop_lowering_enabled` as the production-facing,
  disabled-by-default source Drop lowering gate. The previous `test_only_enable_source_drop_lowering` option remains an
  internal compatibility alias, while dynamic-array cleanup audit/report paths now use the production-facing gate.
- 2026-07-19: dynamic-array cleanup audit/report paths now use production-facing descriptor cleanup planning and cleanup
  emission gates, so reports can show missing element cleanup proof instead of stopping at signature rejection.
- 2026-07-19: dynamic-array cleanup audit/report paths now run metadata-only emission and mark parameter-origin
  descriptor cleanup plans as `audit`, removing the need to lower parameter descriptor signatures just to inspect
  cleanup capability.
- 2026-07-19: dynamic-array cleanup audit/report commands now use a dedicated pipeline metadata collection path rather
  than a normal LLVM emission option flag, keeping report collection separate from full IR generation.
- 2026-07-24: dynamic-array `for` lowering now consults an internal descriptor-ownership plan that distinguishes named
  bound descriptor owners, named bindings without descriptor storage, and computed owned iterables. Computed owned
  `DynamicArray<T>` iteration remains rejected until a single cleanup owner can be proven.
- 2026-07-24: the dynamic-array iterable descriptor plan now reports cleanup-owner proof independently from descriptor
  readability. Lowered local and bound parameter descriptors are proven owners; predicted semantic origins and
  audit-only descriptors remain metadata-only blockers for computed owned iteration.
- 2026-07-24: computed owned `DynamicArray<T>` `for` rejection diagnostics now include the descriptor-ownership plan
  report, including the proven-single-owner requirement and cleanup-owner proof status.
- 2026-07-24: computed owned `DynamicArray<T>` ternary iterable planning now models branch ownership transfer without
  enabling lowering. Differing branch owners remain blocked; same-owner ternaries can be classified as proven or
  unproven based on cleanup-owner proof metadata.
- 2026-07-25: computed owned `DynamicArray<T>` `for` rejection diagnostics now include the computed ownership-transfer
  report, distinguishing ternary branch owner mismatches from missing cleanup-owner proof while leaving lowering
  disabled.
- 2026-07-25: same-owner computed owned `DynamicArray<T>` ternary iterables are now pinned as a separate rejection
  path: `flag ? items : items` reports an accepted ownership join but remains blocked by missing cleanup-owner proof.
- 2026-07-25: local same-owner computed owned `DynamicArray<T>` ternary iterables now pin the positive metadata-only
  proof path: a locally constructed descriptor reports ownership join ok and cleanup owner proven, while computed
  owned `for` lowering remains disabled.
- 2026-07-25: computed owned `DynamicArray<T>` cleanup-call insertion now has a final test-only seam. The lowered IR
  receives `__orison_dynamic_array_deallocate` only when computed lowering, cleanup-call authorization, and explicit
  insertion are enabled together; default and authorization-only paths remain audit-only.
- 2026-07-27: the test-only computed cleanup-call insertion seam now feeds the existing dynamic-array runtime-request
  and prelude path. Inserted computed cleanup calls receive the ordinary deallocation declaration and are checked
  through LLVM object emission.
- 2026-07-27: test-only computed cleanup insertion now clears the owner descriptor after deallocation, so the normal
  function-exit cleanup observes an empty descriptor. A linked pipeline smoke now runs a non-empty same-owner computed
  `DynamicArray<UInt32>` loop and exits with the iterated value.
- 2026-07-27: inserted computed cleanup now surfaces a consumed-descriptor audit report, proving that the inserted
  deallocation call is followed by owner descriptor finalization before normal function-exit cleanup runs.
- 2026-07-27: consumed computed cleanup descriptor proof now also has a lowering-model report that records owner,
  descriptor storage, and cleanup-resumption operation before the IR-derived inserted-call/finalization verifier runs.
- 2026-07-27: dynamic-array descriptor finalization now uses a named lowering helper, keeping the emitted
  zeroinitializer descriptor clear unchanged while removing the computed-loop lowerer's inline finalization string.
- 2026-07-27: consumed descriptor finalization now has a generic lowering plan for owner, descriptor storage, cleanup
  operation, and readiness flags. Computed DynamicArray cleanup metadata now carries that plan directly.
- 2026-07-27: computed DynamicArray cleanup insertion now emits the descriptor finalization clear through that generic
  plan's readiness gate, aligning model proof and IR emission without changing the generated clear instruction.
- 2026-07-27: the generic consumed descriptor finalization plan is now exposed through pipeline and CLI audit reports
  before the DynamicArray-specific consumed-cleanup wrapper report.
- 2026-07-27: cleanup insertion smoke coverage now uses the generic consumed descriptor finalization report as the
  primary proof, with DynamicArray-specific consumed-cleanup reports retained as compatibility context.
- 2026-07-27: the DynamicArray consumed-cleanup model wrapper now references the generic finalization proof instead of
  duplicating the generic owner-consumed/finalization readiness flags.
- 2026-07-27: named local `DynamicArray<T>` cleanup emission now uses the generic consumed descriptor finalization
  plan and clears the owner descriptor after deallocation, pinning that finalization ordering in lowering smoke.
- 2026-07-27: bound `DynamicArray<T>` parameter cleanup now also clears the callee-local descriptor spill through the
  generic finalization plan after descriptor deallocation; smoke coverage pins scalar and authorized owned-element
  parameter cleanup paths.
- 2026-07-27: `--dynamic-array-cleanup-audit` now merges consumed descriptor finalization plans from a successful
  full-emission pass, so local and bound cleanup finalization proof reaches the CLI audit surface.
- 2026-07-27: report-mode dynamic-array cleanup planning now classifies source-confirmed local
  `DynamicArray<T> = DynamicArray()` descriptors as local storage, removing the false storage-missing blocker from
  CLI cleanup audit output.
- 2026-07-27: successful `--dynamic-array-cleanup-audit` full-emission probes now replace metadata cleanup
  obligation/sequence/gate/capability sections with emitted cleanup reports, aligning local cleanup operation names
  with consumed descriptor finalization lines.
- 2026-07-27: successful cleanup audit emitted cleanup sections now include function symbol context, so repeated
  function-local cleanup symbols such as `__orison_dynamic_array_cleanup.0` are distinguishable in multi-function CLI
  output without changing the emitted IR naming model.
- 2026-07-27: dynamic-array cleanup emission capability reports now list the cleanup operations summarized by the
  capability proof, keeping aggregate capability lines auditable when a function owns multiple descriptor cleanups.
- 2026-07-27: dynamic-array cleanup emission capability reports now also list the descriptor owners summarized by the
  proof, pairing the aggregate capability result with the owners whose cleanup operations it authorizes or blocks.
- 2026-07-27: dynamic-array cleanup emission capability reports now include compact owner/operation pairs, so audit
  consumers do not need to correlate separate owner and operation lists by position.
- 2026-07-27: dynamic-array cleanup emission capability reports now include owned-element drop pairs when element
  cleanup is required, identifying the cleanup owner, element capture, and authorized drop ABI symbol.
- 2026-07-27: CLI cleanup-audit smoke coverage now pins owned-element drop-pair reporting for the authorized
  `DynamicArray<Payload>` fixture, proving the report reaches `--dynamic-array-cleanup-audit`.
- 2026-07-27: CLI cleanup-audit smoke coverage now also pins the blocked owned-element path: missing cleanup proof
  reports `[element cleanup missing]` and does not emit `element-drop-pairs`.
- 2026-07-27: blocked dynamic-array cleanup capability reports now include `missing-element-drop-pairs`, identifying
  the cleanup owner, element capture, and drop ABI symbol that still needs semantic/source drop proof.
- 2026-07-27: dynamic-array cleanup production-readiness reports now propagate `missing-element-drop-pairs` from the
  cleanup capability report, so readiness blockers identify the exact owned-element cleanup proof still missing.
- 2026-07-27: dynamic-array cleanup production-readiness planning now consumes structured missing element-drop pairs
  from the pipeline result instead of parsing formatted cleanup capability report text.
- 2026-07-27: dynamic-array cleanup production-readiness planning now consumes structured sequence-verification and
  cleanup-capability booleans from the pipeline result instead of scanning formatted report strings.
- 2026-07-27: computed dynamic-array inserted cleanup handoffs are now analyzed once into structured verified pairs
  before transition, state-verification, cleanup-call gate, plan, render, insertion, and consumed-descriptor reports
  are formatted.
- 2026-07-27: executable computed dynamic-array `for` lowering now records structured cleanup-call operand metadata
  for the planned cleanup resumption, and pipeline cleanup-call reports prefer that metadata over IR instruction
  scraping when proving data pointer, element size, and capacity operands.
- 2026-07-27: compile-pipeline smoke coverage now suppresses structured computed cleanup-call operand metadata through
  an internal test seam and proves cleanup-call plan/render/insertion-gate reports still degrade through the IR-derived
  fallback path.
- 2026-07-27: structured computed cleanup-call metadata now records whether the deallocation call and descriptor
  finalization were emitted, so inserted cleanup-call and consumed-descriptor reports prefer structured proof before
  falling back to IR text matching.
- 2026-07-27: executable computed cleanup handoffs are now retained as structured metadata, so inserted cleanup
  transition/state verification and downstream cleanup-call reports prefer recorded handoff operations before falling
  back to inserted IR comments.
- 2026-07-27: computed cleanup-call report formatting now shares one analyzed cleanup-call operand set per verified
  inserted cleanup pair, with structured-vs-IR-fallback provenance counts pinned in pipeline smoke coverage.
- 2026-07-27: inserted cleanup-call and consumed-descriptor reports now expose structured-vs-IR-fallback proof counts,
  and pipeline smoke coverage pins both the normal metadata proof path and the deliberate suppressed-metadata fallback.
- 2026-07-27: inserted cleanup handoff verification now exposes structured-vs-IR-comment provenance counts, with an
  explicit test-only handoff-metadata suppression seam covering the fallback path.
- 2026-07-27: computed cleanup report population now consumes a typed internal cleanup-proof model that bundles
  inserted handoff verification with verified cleanup-call operands before formatting audit reports.
- 2026-08-01: pipeline results now expose DynamicArray construction-plan state as typed lowering records, so smoke
  coverage renders exact construction-plan audit text from state instead of reading a pipeline report vector.
- 2026-08-01: pipeline results now expose DynamicArray runtime-request state as typed runtime operation records, so
  smoke coverage renders exact runtime request audit text from state instead of reading a pipeline report vector.
- 2026-08-01: pipeline results now expose DynamicArray allocation-call emission state with rendered snippet counts and
  snippets, so smoke coverage no longer reads allocation-call IR from a direct pipeline vector.
- 2026-08-01: pipeline results now expose planned drop declarations as typed state, and driver planned/emitted drop
  reports render from that state instead of reading pre-rendered pipeline vectors.
- 2026-08-01: pipeline results now expose planned drop actions as typed state, and driver planned-drop action reports
  render from that state instead of reading a pre-rendered pipeline vector.
- 2026-08-01: pipeline results now expose drop cleanup authorization as typed state, and driver cleanup authorization
  reports render from that state instead of reading a pre-rendered pipeline vector.
- 2026-07-27: the computed cleanup-proof model is now a reusable private pipeline component instead of anonymous
  report-formatting state, so later lowering pipeline stages can consume the same typed proof bundle.
- 2026-08-12: generic `DynamicArray<Box<T>>` owned-element scalar projection now has checked-in CLI coverage.
  `first_value<T>(values: DynamicArray<Box<T>>) -> T` specializes to `first_value__UInt32`, lowers
  `values[0].value` through the owned-element projection path, and cleans up `Box<UInt32>` elements through the
  canonical `__orison_drop.Box_UInt32_` symbol.
- 2026-08-12: the matching missing-Drop boundary is pinned for generic `DynamicArray<Box<T>>` projection. Appending
  `Box<UInt32>` without concrete source Drop proof fails with the owned-element authorized-drop diagnostic before any
  unchecked cleanup path can lower.
- 2026-08-12: nested generic owned-element scalar projection now has checked-in CLI coverage.
  `first_inner_value<T>(values: DynamicArray<Outer<T>>) -> T` specializes to `first_inner_value__UInt32`, lowers
  `values[0].inner.value`, and emits concrete `%record.Outer_UInt32_` fields using `%record.Box_UInt32_` rather than
  an open generic record layout.
- 2026-08-12: the matching nested missing-Drop boundary is pinned for `DynamicArray<Outer<T>>`. Appending
  `Outer<UInt32>` without concrete source Drop proof fails with the owned-element authorized-drop diagnostic before
  parameter cleanup or nested projection lowering can proceed unchecked.
- 2026-08-12: nested generic fixed-array projection now has checked-in CLI coverage.
  `second_inner_item<T>(values: DynamicArray<Outer<T>>) -> T` lowers `values[0].inner.items[1]` through concrete
  generic record layouts and fixed-array indexing, then cleans up `Outer<UInt32>` elements with source Drop proof.
- 2026-08-12: the matching nested fixed-array missing-Drop boundary is pinned. Appending `Outer<UInt32>` without
  concrete source Drop proof fails before `values[0].inner.items[1]` can lower through an unchecked cleanup path.
- 2026-08-12: nested generic fixed-array projection now also covers direct call-result arguments.
  `second_inner_item(make_values())` specializes `DynamicArray<Outer<T>>` from the helper's concrete
  `DynamicArray<Outer<UInt32>>` return descriptor and preserves the same fixed-array projection plus Drop proof path.
- 2026-08-12: the direct call-result nested fixed-array missing-Drop boundary is pinned. A helper returning
  `DynamicArray<Outer<UInt32>>` without concrete source Drop proof fails during owned-element append before the
  returned descriptor can feed `second_inner_item(make_values())`.
- 2026-08-12: nested generic fixed-array projection now covers inferred locals initialized from call results.
  `let values = make_values(); second_inner_item(values)` records the helper return descriptor's concrete source type
  before specializing `DynamicArray<Outer<T>>` and lowering the fixed-array projection.
- 2026-08-12: the inferred-local call-result missing-Drop boundary is pinned. `let values = make_values()` cannot feed
  `second_inner_item(values)` when the helper appends `Outer<UInt32>` without concrete source Drop proof.
- 2026-08-12: nested generic fixed-array projection now covers same-source-type ternary helper results.
  `second_inner_item(true ? make_left() : make_right())` specializes from matching
  `DynamicArray<Outer<UInt32>>` return descriptors and lowers the fixed-array projection with source Drop proof.
- 2026-08-12: the mismatched ternary helper-result boundary is pinned. `DynamicArray<Outer<UInt32>>` versus
  `DynamicArray<Outer<UInt64>>` arms fail source-type matching before `second_inner_item<T>` specialization.
- 2026-08-12: same-source-type ternary helper results now also work through inferred locals. `let values =
  flag ? make_left() : make_right(); second_inner_item(values)` preserves the concrete descriptor source type for
  nested fixed-array projection specialization.
- 2026-08-12: the inferred-local mismatched ternary helper-result boundary is pinned. `DynamicArray<Outer<UInt32>>`
  versus `DynamicArray<Outer<UInt64>>` arms now report a local initializer source-type mismatch before projection use.
- 2026-08-12: README gap analysis now marks the nested generic fixed-array projection source-type matrix as covered.
  Remaining DynamicArray work should move back to computed-index and partial-ownership cleanup gaps.
- 2026-08-12: DynamicArray runtime-index constructor-move coverage now pins the gated move path, sibling read
  preservation, and same computed-index reuse rejection for `items[index]` without enabling ordinary compilation.
- 2026-08-12: Runtime-index cleanup function integration now retargets DynamicArray constructor moves to the
  post-move block, so emitted cleanup runs after the moved value is loaded and stored. Driver smoke coverage pins
  emitted IR order plus object/link/run for the DynamicArray cleanup fixture.
- 2026-08-13: Runtime-index member cleanup now reports a verified function-rewrite candidate for rendered member
  cleanup CFG slices. The candidate remains report-only, with production module mutation still blocked.
- 2026-08-13: Runtime-index member cleanup now derives a report-only function rewrite edit-script plan from verified
  member cleanup candidates, covering branch replacement, CFG append, and PHI predecessor retarget readiness.
- 2026-08-13: Runtime-index member cleanup now validates the report-only function rewrite edit-script plan and reports
  finite blockers before any production module mutation path is considered.
- 2026-08-13: Runtime-index member cleanup module-mutation gates now explicitly require edit-script validation
  readiness, while still reporting production mutation as disabled.
- 2026-08-13: Runtime-index member cleanup validation diagnostics now distinguish structural edit-script blockers from
  structurally validated plans that remain production-disabled.
- 2026-08-13: Runtime-index member cleanup now derives a report-only staged-apply plan from edit-script validation,
  separating planned branch replacement, CFG append, and PHI retarget from disabled IR mutation.
- 2026-08-13: Runtime-index member cleanup module-mutation gates now require staged-apply readiness explicitly,
  keeping staged planning separate from disabled IR mutation.
- 2026-08-13: Runtime-index member cleanup staged-apply blockers now emit report-only diagnostics, separating
  validation-blocked staged planning from ready staged plans held at the disabled production mutation gate.
- 2026-08-13: Runtime-index member cleanup module-mutation blockers now emit report-only diagnostics for missing CFG
  slices, edit-script validation, staged apply readiness, disabled mutation, and disabled production cleanup.
- 2026-08-13: Runtime-index member cleanup now emits a final report-only promotion checklist summarizing rewrite
  candidate, edit script, validation, staged apply, module mutation, and production readiness status.
- 2026-08-13: Runtime-index member cleanup now emits a disabled report-only promotion seam that selects the real IR
  mutation path only after structural checklist readiness, while production IR mutation remains blocked.
- 2026-08-13: Runtime-index member cleanup promotion seams now feed a report-only mutation operation plan with explicit
  branch replacement, CFG append, and PHI retarget operation records that remain unapplied.
- 2026-08-13: Runtime-index member cleanup mutation operation plans now have report-only validation for operation
  count, order, required fields, readiness, and unapplied status.
- 2026-08-13: Runtime-index member cleanup mutation validation now feeds report-only conflict detection for unique
  branch anchor, closing anchor, and PHI predecessor matches before any apply step is allowed.
- 2026-08-13: Runtime-index member cleanup conflict detection now feeds a report-only apply-authorization gate that
  remains blocked while production IR mutation is disabled.
- 2026-08-13: Runtime-index member cleanup apply authorization now feeds a report-only ordered apply preview for the
  future branch replacement, CFG append, and PHI retarget actions without mutating IR.
- 2026-08-13: Runtime-index member cleanup apply previews now feed report-only post-apply verification targets for
  branch target, CFG append, and PHI predecessor checks.
- 2026-08-13: Runtime-index member cleanup mutation post-apply verification now feeds a final report-only promotion
  summary across operation planning, validation, conflict detection, apply authorization, apply preview, and post-apply
  verification.
- 2026-08-13: Runtime-index member cleanup mutation promotion summaries now feed a final report-only production
  readiness gate that separates prerequisite readiness from disabled IR mutation and disabled production gates.
- 2026-08-13: Runtime-index member cleanup mutation production-readiness gates now emit stable per-blocker diagnostic
  lines for prerequisite, authorization, post-apply verification, disabled IR mutation, and disabled production gates.
- 2026-08-13: Runtime-index member cleanup mutation production-readiness diagnostics now end with a compact
  report-only verdict line summarizing readiness, guarded rewrite status, blocker count, and diagnostic count.
- 2026-08-13: Runtime-index member cleanup mutation readiness verdicts now feed a report-only guarded rewrite
  authorization record that remains blocked until readiness and guarded rewrite prerequisites are met.
- 2026-08-13: Runtime-index member cleanup mutation guarded rewrite authorization now emits stable per-blocker
  diagnostics for blocked readiness verdicts and blocked guarded rewrite authorization.
- 2026-08-13: Runtime-index member cleanup mutation guarded rewrite authorization now feeds a report-only rewrite
  execution plan that keeps actual IR mutation disabled until rewrite authorization is ready.
- 2026-08-13: Runtime-index member cleanup mutation rewrite execution plans now emit stable per-blocker diagnostics
  for blocked rewrite authorization and unauthenticated rewrite execution.
- 2026-08-13: Runtime-index member cleanup mutation rewrite execution diagnostics now end with a compact report-only
  verdict summarizing execution readiness, blocker count, diagnostic count, and disabled production execution.
- 2026-08-13: Runtime-index member cleanup mutation rewrite execution verdicts now feed a final report-only promotion
  status line that aggregates authorization, execution-plan, execution-verdict, and production-disabled readiness.
- 2026-08-13: Runtime-index member cleanup mutation rewrite authorization and execution planning now have explicit
  internal opt-in gates that can reach promotion-ready status while default audit paths and production mutation remain
  disabled.
- 2026-08-13: Runtime-index member cleanup rewrite execution requests now thread from a test-only pipeline option into
  lowering audit state. Reports expose `rewrite-requested` and `execution-requested` while blocked prerequisites still
  prevent authorization, execution, and IR mutation.
- 2026-08-13: Pipeline smoke coverage now pins the source-backed computed DynamicArray member-transfer audit path for
  `items[index + zero].item`, including member Drop metadata readiness, production-readiness blockers, mutation
  operation validation readiness, and guarded rewrite authorization remaining blocked by default.
- 2026-08-13: Runtime-index member cleanup mutation apply authorization now accepts an internal test-only IR mutation
  request. The request is observable in audit output, while the production gate remains disabled and apply
  authorization stays blocked.
- 2026-08-13: Runtime-index member cleanup mutation apply authorization now also accepts an internal production-gate
  request. With both internal request bits set, authorization can report ready while `apply-authorized` remains false
  and no mutation actions are applied.
- 2026-08-14: Runtime-index member cleanup mutation apply authorization now has a separate internal apply request.
  When validation, conflict detection, IR mutation, production gate, and apply request all align, the audit reports
  applied actions, ready post-apply verification, and production-ready mutation status.
- 2026-08-14: Runtime-index member cleanup rewrite execution now reaches gated function-IR mutation. The pipeline
  records verifier-backed mutation state, appends the member cleanup CFG, and falls back to the function final return
  anchor for fixtures that do not yet contain an abstract cleanup branch.
- 2026-08-14: Runtime-index member cleanup rewrite plans now carry the synthetic member cleanup target through to the
  pipeline mutation helper. The fully gated emitted CFG routes through the sibling-cleanup block and records the target
  symbol, while real Drop/deallocation call lowering remains the next backend step.
- 2026-08-14: Runtime-index member cleanup rewrite mutation now emits a verifier-clean synthetic cleanup helper
  declaration and call. The call uses the selected runtime-indexed element address; helper body expansion into concrete
  sibling-member Drop/deallocation calls remains the next backend step.
- 2026-08-14: Runtime-index member cleanup helper generation now emits a verifier-clean helper body for the current
  no-sibling `Box.except.item` fixture instead of leaving a declaration-only helper. A sibling-owned-field fixture is
  still needed to drive concrete Drop/deallocation expansion.
- 2026-08-15: Runtime-index member cleanup promotion now has a typed internal gate between the promotion checklist and
  mutation seam. The gate records checklist readiness, explicit test-only IR mutation and production-gate requests,
  derived enablement, and remaining blockers before apply authorization consumes those same derived fields.
- 2026-08-15: Runtime-index member cleanup typed promotion gates now flow through function emission, LLVM emission,
  pipeline results, and the driver production-readiness headline. The headline reports `member-gate-records` and
  evaluates promotion readiness from those gate records plus the existing downstream typed readiness records.
- 2026-08-15: The former executable member-cleanup seam emitted the same typed promotion gate report used by readiness
  reporting after successful host execution. That compact assertion now lives in direct pipeline smoke coverage.
- 2026-08-16: Runtime-index member cleanup helper Drop-binding refresh now uses a single LLVM-local refresh-key helper
  aligned with the shared owner/index/element/moved/member-path key fields when propagating typed readiness into
  mutation production, guarded rewrite authorization, execution, and promotion records. This removes repeated local
  comparison copies without changing the guarded rewrite audit surface.
- 2026-08-16: Pipeline smoke coverage now includes a source-backed `DynamicArray<Box>` fixture with two computed
  member transfers in one function. The fully requested internal member-cleanup path asserts both owner/index keys
  refresh independently to ready/enabled across mutation readiness, guarded rewrite authorization, execution, and
  promotion records.
- 2026-08-16: The same two-owner member-cleanup fixture now asserts generated LLVM IR for both owner-specific cleanup
  CFGs. Coverage pins independent cleanup entry/drop/deallocate blocks, helper calls, element Drop calls, descriptor
  finalization, and a single emitted member-cleanup helper definition.
- 2026-08-16: The two-owner source-backed member-cleanup fixture now object-emits, host-links, and runs through the
  fully requested internal gated path. This extends the multiple owner/index cleanup proof from typed readiness and IR
  shape to native executable behavior.
- 2026-08-16: The two-owner source-backed member-cleanup fixture now keeps typed promotion-gate and execution-summary
  coverage in direct pipeline smoke assertions, with production behavior covered through ordinary driver paths.
- 2026-08-16: Driver CLI smoke coverage now also pins the same two-owner member-cleanup fixture on the ordinary
  `--emit-llvm` path, confirming the default compiler path preserves the guarded member-transfer boundary.
- 2026-08-17: Pipeline smoke coverage now compares fixed-array and source-backed `DynamicArray<T>` runtime-index
  cleanup emission plans at the typed metadata layer. The plans share index, element source type, element LLVM type,
  Drop callee, and operation sequence, while keeping static array length, element size, and descriptor-owner metadata
  storage-specific.
- 2026-08-17: A same-layout fixed-array fixture now mirrors the source-backed `DynamicArray<Inner>` runtime-index
  constructor move fixture. Pipeline smoke coverage uses the pair to assert element-size metadata parity while still
  keeping static length and descriptor-owner readiness storage-specific.
- 2026-08-17: Driver-facing constructor-move production-readiness now emits typed cleanup-plan metadata lines. CLI
  smoke coverage asserts the same-layout fixed-array and source-backed `DynamicArray<Inner>` fixtures both report
  `element-size 4` while preserving storage-specific owner LLVM type, static length, and descriptor-owner readiness.
- 2026-08-17: Runtime-index constructor-move cleanup-plan metadata formatting now lives in the pipeline layer.
  Pipeline smoke coverage pins the reusable formatter directly, and the driver consumes the same report lines for
  production-readiness output.
- 2026-08-17: Runtime-index cleanup emission plans now have a typed pipeline parity summary. The summary reports
  shared-field equality for index, element type, element size, Drop callee, and operation sequence while also recording
  expected storage-specific differences for owner LLVM type, static length, and descriptor-owner readiness.
- 2026-08-17: Runtime-index cleanup emission plans now also expose a typed IR-shape parity summary. Pipeline smoke
  coverage compares same-layout fixed-array and source-backed `DynamicArray<T>` cleanup slices for common loop/drop
  shape while preserving descriptor-versus-inline storage differences.
- 2026-08-17: Runtime-index constructor-move production-readiness reporting now includes typed cleanup IR-shape lines.
  Driver smoke coverage pins source-backed `DynamicArray<T>` descriptor cleanup shape and fixed-array inline cleanup
  shape through the CLI.
- 2026-08-17: Runtime-index cleanup module-IR production readiness now includes an `ir-shape` gate. Production
  readiness requires each emitted cleanup plan with rendered IR to have a complete common loop/drop shape and either
  descriptor-backed or inline-storage cleanup shape.
- 2026-08-17: Runtime-index cleanup `ir-shape` blocking now has builder-path coverage. Pipeline smoke synthesizes
  ready upstream insertion/candidate/mutation states with a malformed rendered cleanup slice and verifies the real
  production-readiness helper reports only the `ir-shape` blocker.
- 2026-08-18: Runtime-index cleanup `ir-shape` readiness now has positive builder-path coverage. Pipeline smoke
  synthesizes ready upstream insertion/candidate/mutation states with a well-formed fixed-array cleanup slice and
  verifies the real production-readiness helper reports production ready with zero blockers.
- 2026-08-18: Runtime-index cleanup `ir-shape` readiness now has descriptor-backed positive builder-path coverage.
  Pipeline smoke synthesizes a well-formed `DynamicArray<T>` descriptor load/data GEP/deallocate cleanup slice and
  verifies the real production-readiness helper reports production ready with zero blockers.
- 2026-08-18: Runtime-index cleanup production-readiness smoke coverage now shares one helper for ready upstream
  insertion, candidate, mutation, and function-integration states, keeping `ir-shape` fixtures focused on malformed,
  inline-storage, and descriptor-backed rendered cleanup slices.
- 2026-08-18: Runtime-index cleanup `ir-shape` positive smoke coverage now uses focused inline-storage and
  descriptor-backed fixture builders, so each storage strategy has one local rendered-slice source for helper-boundary
  production-readiness assertions.
- 2026-08-18: Runtime-index cleanup `ir-shape` negative smoke coverage now includes a descriptor-backed
  `DynamicArray<T>` slice missing only the deallocate tail, proving the production-readiness helper rejects incomplete
  descriptor cleanup tails while otherwise-ready upstream states remain ready.
- 2026-08-18: Runtime-index cleanup `ir-shape` negative smoke coverage now includes an inline-storage slice missing
  only the post-Drop zero-store, proving the production-readiness helper rejects incomplete inline cleanup tails while
  otherwise-ready upstream states remain ready.
- 2026-08-18: Runtime-index cleanup `ir-shape` negative smoke assertions now share one helper that verifies upstream
  readiness remains true while the production-readiness helper reports a single `ir-shape` blocker.
- 2026-08-18: Runtime-index member-cleanup promotion now treats the shared module-IR `ir-shape` gate as an explicit
  prerequisite. Synthetic pipeline smoke coverage verifies keyed member promotion stays blocked when cleanup IR shape
  is blocked even if keyed member production, mutation, and rewrite records are otherwise ready.
- 2026-08-18: Runtime-index member-cleanup promotion blockers now include the first blocked cleanup IR-shape detail,
  including owner, common-loop/drop readiness, storage-shape readiness, and descriptor/inline tail presence.
- 2026-08-18: Runtime-index constructor-move production-readiness CLI output now includes the typed
  `member-module-ir-shape` status and appends the first blocked shape detail when available. Driver smoke coverage pins
  the real fixture headline for ready shape paths.
- 2026-08-18: A test-only constructor-move CLI seam now removes the descriptor deallocation tail after real
  source-backed `DynamicArray<T>` runtime-index cleanup lowering, letting driver smoke coverage pin the blocked
  `member-module-ir-shape` detail on a real fixture without changing production lowering.
- 2026-08-18: Runtime-index cleanup IR-shape fault coverage now lives in pipeline smoke through typed
  `CompilePipelineOptions` instead of test-only driver commands. The driver no longer exposes the four blocked-shape
  fault commands.
- 2026-08-18: Runtime-index cleanup module-IR production-readiness success and splice-conflict coverage now lives in
  pipeline smoke and the ordinary `--runtime-indexed-cleanup-emit-llvm` diagnostic path. The driver no longer exposes
  the readiness-only `--test-only-runtime-indexed-cleanup-production-readiness` command.
- 2026-08-18: Computed DynamicArray cleanup-call report coverage now uses the public computed cleanup report commands
  plus pipeline formatter/state smoke coverage. The driver no longer exposes the six duplicate test-only computed
  cleanup report aliases.
- 2026-08-18: Aggregate projection access-plan coverage now lives in pipeline typed-state smoke plus formatter smoke.
  The driver no longer exposes the test-only aggregate projection access-plan report command.
- 2026-08-18: Ordinary driver defaults now enable runtime-index member-cleanup rewrite execution after the typed
  promotion chain reports ready. Source-backed `DynamicArray<T>` computed-index member-transfer fixtures now compile,
  link, and run on the default path.
- 2026-08-18: Runtime-index member-cleanup module rewrite now selects the owner-specific
  `%<owner>.dynamic_array_element_path*.element.addr` temporary before deriving the moved-index operand. Pipeline smoke
  coverage pins left/right owner operands in the two-owner fixture to prevent cross-owner cleanup comparisons.
- 2026-08-18: Runtime-index `DynamicArray<T>` computed-expression member-transfer fixture names now match their
  promoted default behavior. The former `*_rejected.or` member-cleanup fixtures were renamed without changing source
  syntax.
- 2026-08-18: Runtime-index member-cleanup helper synthesis now records sibling fields even when their direct
  source-backed `Drop` definition is missing. Production-gated `emit_llvm` now rejects that path with a helper Drop
  binding diagnostic instead of silently emitting incomplete cleanup IR.
- 2026-08-18: Two-owner nested source-backed `DynamicArray<Wrap>` member transfers now compile, link, and run while
  proving each owner has ready `Wrap.box.item` helper bindings with four direct sibling `Drop` targets.
- 2026-08-18: README now records the current `DynamicArray<T>` lowering gap: local source-backed construction,
  append/indexing, owned cleanup, runtime-index whole-element cleanup, and checked member cleanup are executable, while
  owned parameter/return ABI, broader semantic enforcement, dynamic C binding IR generation, and runtime/library
  integration remain open.
- 2026-08-18: Semantic DynamicArray descriptor origins now classify the owner boundary as `origin local` or
  `origin parameter`. Smoke coverage pins both local source-backed descriptors and bound owned-parameter descriptors so
  later ABI/lifetime lowering can consume a typed boundary instead of inferring it from names.
- 2026-08-18: Semantic DynamicArray descriptor origins now also classify direct Orison function-call result bindings as
  `origin returned`. This gives the upcoming owned parameter/return ABI plan a typed returned-descriptor boundary while
  keeping constructors, intrinsics, and foreign calls out of that class.
- 2026-08-18: DynamicArray descriptor lifetime planning now consumes semantic origins and cleanup plans into one typed
  pipeline state. The public `--dynamic-array-descriptor-lifetime-plan` report shows local, parameter, and returned
  cleanup responsibility before lowering consumes that state directly.
- 2026-08-18: Bound owned-parameter cleanup lowering now consumes a typed `DynamicArrayBoundParameterLifetimePlan`
  helper that combines source type, descriptor storage, cleanup responsibility, and Drop-proof availability before
  descriptor cleanup emission. Returned-descriptor lifetime consumption remains the next ABI seam.
- 2026-08-18: Returned `DynamicArray<T>` descriptor cleanup transfer now consumes a typed
  `DynamicArrayReturnedDescriptorLifetimePlan` helper before erasing callee-local descriptor cleanup. This records the
  caller-owned returned cleanup handoff in lowering instead of matching raw cleanup-plan fields inline.
- 2026-08-19: Pipeline descriptor lifetime reports and lowering parameter/return cleanup decisions now share the
  semantic-origin-backed lowering lifetime helper. Bound-parameter cleanup now requires a parameter origin, and
  returned cleanup transfer now requires a returned origin before descriptor cleanup ownership changes.
- 2026-08-19: Lowering smoke coverage now pins the negative descriptor-origin gate for owned `DynamicArray<T>`
  parameter cleanup: missing and mismatched semantic origins cannot enable cleanup through name-only inference. Type
  lowering smoke also pins returned-transfer helper rejection for mismatched returned origins.
- 2026-08-19: Specialized generic function lowering now seeds parameter source types from concrete signature metadata,
  keeping source-backed owned `DynamicArray<T>` generic fixtures on the ordinary `--emit-llvm` path while descriptor
  origins and Drop authorization remain explicit gates.
- 2026-08-19: DynamicArray descriptor-origin matching now accepts concrete specializations of nested generic element
  patterns such as `DynamicArray<Box<T>>`, while still rejecting owner or origin-kind mismatches.
- 2026-08-19: DynamicArray descriptor lifetime reporting now surfaces origin blockers explicitly, including missing
  cleanup plans and cleanup plans without matching semantic descriptor origins.
- 2026-08-25: DynamicArray computed-cleanup planning now recognizes internal stored choice-payload descriptor owners
  such as `packet.Primary.values` at the source-type query seam. Source-level direct choice-payload projection remains
  rejected by semantic analysis, so this does not add language syntax.
- 2026-08-25: Approved `switch` payload bindings now have end-to-end computed `DynamicArray<T>` cleanup coverage.
  The checked `Primary(values)` fixture emits element drops, descriptor deallocation, and descriptor finalization for
  the bound `values` owner, with matching missing-`Drop` rejection.
- 2026-08-26: Final non-void `switch` cases now lower computed `DynamicArray<T>` loops over approved
  `Primary(values)` payload bindings. Prefix `for` lowering is available inside final case bodies, cleanup block
  selection uses the actual planned cleanup tail after finalized descriptors are skipped, and missing `Drop`
  diagnostics no longer gain a generic final-control-flow failure.
- 2026-08-26: Final-switch payload-binding computed cleanup now preserves consumed-owner state after the computed
  loop scope exits. Reusing the cleaned `values` payload binding later in the same final case is rejected with
  `use after move: values`, preventing stale descriptor reuse after element drops, deallocation, and zero-finalization.
- 2026-08-26: Returned aggregate-field computed cleanup reuse is pinned for direct and nested owners. Reusing
  `returned.values` or `returned.inner.values` after same-owner computed cleanup now rejects with the corresponding
  `use after move` diagnostic.
- 2026-08-26: Final `switch` case bodies now have regression coverage for composing returned aggregate-field computed
  cleanup with sibling branch-local `DynamicArray<T>` cleanup. The checked fixture cleans `returned.values` from the
  computed loop, then cleans the same-case `scratch` owner before the switch merge and executable return.
- 2026-08-26: Final-switch branch-local ownership reuse is now pinned for the same returned-field composition shape.
  Reusing `scratch` through a second owned-parameter call in the final expression now fails with `use after move:
  scratch`.
- 2026-08-26: The final-switch branch-local cleanup composition now covers nested returned aggregate-field owners.
  `returned.inner.values` emits computed cleanup before the same-case `scratch` cleanup, then links and runs.
- 2026-08-26: Nested final-switch branch-local reuse is now pinned for the returned-field composition shape. Reusing
  same-case `scratch` after the `returned.inner.values` computed loop now fails with `use after move: scratch`.
- 2026-08-26: Final `if` arms now have positive coverage for composing returned aggregate-field computed cleanup with
  branch-local `DynamicArray<T>` cleanup. The checked fixture emits `returned.values` cleanup before same-arm `scratch`
  cleanup and links/runs.
- 2026-08-26: Final-if branch-local reuse is now pinned for the returned-field composition shape. Reusing same-arm
  `scratch` after the `returned.values` computed loop now fails with `use after move: scratch`.
- 2026-08-26: Final-if branch-local cleanup composition now covers nested returned aggregate-field owners.
  `returned.inner.values` emits computed cleanup before same-arm `scratch` cleanup, then links and runs.
- 2026-08-26: Nested final-if branch-local reuse is now pinned for the returned-field composition shape. Reusing
  same-arm `scratch` after the `returned.inner.values` computed loop now fails with `use after move: scratch`.
- 2026-08-26: Final-if nested returned-field cleanup now covers same-type aggregate helper forwarding.
  `forward_outer(make_outer_box()).inner.values` is cleaned through the caller-owned `returned.inner.values` path,
  while the helper parameter cleanup remains suppressed.
- 2026-08-26: Forwarded final-if nested returned-field cleanup now has paired owner-reuse coverage. Reusing
  `returned.inner.values` after the computed loop fails with `use after move: returned.inner.values`.
- 2026-08-26: Final-switch nested returned-field cleanup now covers same-type aggregate helper forwarding.
  `forward_outer(make_outer_box()).inner.values` is cleaned through the caller-owned `returned.inner.values` path,
  while same-case `scratch` cleanup still runs before the switch merge.
- 2026-08-26: Forwarded final-switch nested returned-field cleanup now has paired owner-reuse coverage. Reusing
  `returned.inner.values` after the computed loop fails with `use after move: returned.inner.values`.
- 2026-08-26: Branch-returned aggregate values now cover same-type helper forwarding before nested returned-field
  computed cleanup. `choose_outer` joins `forward_outer(...)` results and the caller cleans `returned.inner.values`.
- 2026-08-26: Branch-forwarded nested returned-field cleanup now has paired owner-reuse coverage. Reusing
  `returned.inner.values` after the computed loop fails with `use after move: returned.inner.values`.
- 2026-08-26: Branch-returned direct aggregate-field cleanup now covers `PayloadBox` joins feeding
  `returned.values` computed cleanup, with paired reuse rejection after the computed loop.
- 2026-08-26: Branch-forwarded direct aggregate-field cleanup now covers helper-forwarded `PayloadBox` joins feeding
  `returned.values` computed cleanup, with paired reuse rejection after the computed loop.
- 2026-08-26: Mixed direct/helper-forwarded branch joins now cover returned direct aggregate-field cleanup. One branch
  returns `PayloadBox` directly, one branch forwards it through `forward_box`, and post-cleanup reuse is rejected.
- 2026-08-26: Mixed direct/helper-forwarded branch joins now cover nested returned aggregate-field cleanup. One branch
  returns `OuterBox` directly, one branch forwards it through `forward_outer`, and post-cleanup reuse is rejected.
- 2026-08-26: Mixed direct/helper-forwarded branch joins now feed final-if returned-field cleanup composition. The
  checked path cleans `returned.inner.values`, then branch-local `scratch`, with paired `scratch` reuse rejection.
- 2026-08-26: Mixed direct/helper-forwarded branch joins now feed final-switch returned-field cleanup composition. The
  checked case cleans `returned.inner.values`, then case-local `scratch`, with paired `scratch` reuse rejection.
- 2026-08-27: Mixed direct/helper-forwarded branch joins now feed final-if and final-switch direct returned-field
  cleanup composition. The checked `PayloadBox` paths clean `returned.values`, then local `scratch`, with paired
  `scratch` reuse rejection.
- 2026-08-27: Switch-returned aggregate fields now feed returned-field computed cleanup. The checked `PayloadBox`
  switch join cleans `returned.values` and rejects post-cleanup reuse.
- 2026-08-27: Switch-returned nested aggregate fields now feed returned-field computed cleanup. The checked `OuterBox`
  switch join cleans `returned.inner.values` and rejects post-cleanup reuse.
- 2026-08-27: Switch-returned nested aggregate fields now feed final-if and final-switch cleanup composition. The
  checked paths clean `returned.inner.values`, then local `scratch`, with paired `scratch` reuse rejection.
- 2026-08-27: Switch-returned direct aggregate fields now feed final-if and final-switch cleanup composition. The
  checked `PayloadBox` paths clean `returned.values`, then local `scratch`, with paired `scratch` reuse rejection.
- 2026-08-27: Switch-returned direct aggregate fields now cover helper-forwarded switch cases. The checked
  `PayloadBox` switch join calls `forward_box`, cleans caller-owned `returned.values`, suppresses stale `box.values`
  cleanup, and rejects post-cleanup `returned.values` reuse.
- 2026-08-27: Switch-returned nested aggregate fields now cover helper-forwarded switch cases. The checked
  `OuterBox` switch join calls `forward_outer`, cleans caller-owned `returned.inner.values`, suppresses stale
  `box.inner.values` cleanup, and rejects post-cleanup `returned.inner.values` reuse.
- 2026-08-27: Switch-forwarded direct aggregate fields now feed final-if and final-switch cleanup composition. The
  checked `PayloadBox` paths call `forward_box`, clean `returned.values`, then local `scratch`, suppress stale
  `box.values` cleanup, and reject `scratch` reuse.
- 2026-08-27: Switch-forwarded nested aggregate fields now feed final-if and final-switch cleanup composition. The
  checked `OuterBox` paths call `forward_outer`, clean `returned.inner.values`, then local `scratch`, suppress stale
  `box.inner.values` cleanup, and reject `scratch` reuse.
- 2026-08-27: Mixed direct/helper-forwarded switch cases now feed final-if and final-switch direct returned-field
  cleanup composition. The checked `PayloadBox` paths join direct and `forward_box` cases, clean `returned.values`,
  then local `scratch`, suppress stale `box.values` cleanup, and reject `scratch` reuse.
- 2026-08-27: Mixed direct/helper-forwarded switch cases now feed final-if and final-switch nested returned-field
  cleanup composition. The checked `OuterBox` paths join direct and `forward_outer` cases, clean
  `returned.inner.values`, then local `scratch`, suppress stale `box.inner.values` cleanup, and reject `scratch` reuse.
- 2026-08-27: `docs/implementation-gap-analysis.md` now records a brief implementation snapshot. The next preferred
  implementation step is typed internal semantic representation work before adding more DynamicArray fixtures.
- 2026-08-27: Semantic analysis now publishes a checked module summary with function signatures, method owners, record
  fields, choice variants, and foreign declaration markers. This is internal C++ representation only and does not change
  Orison syntax.
- 2026-08-27: The semantic module summary now includes visited expression facts with inferred type names, callable
  target kinds, target names, receiver type names, and foreign markers where resolution is available.
- 2026-08-27: The semantic module summary now includes declared ownership facts and drop obligations, giving lowering a
  checked source for owner names, source types, cleanup need, and planned Drop ABI symbols.
- 2026-08-27: The semantic module summary now includes checked aggregate paths for named member/index projections,
  including root owner, root type, result type, path segments, null-safe status, and computed-index status.
- 2026-08-27: Semantic drop authorization and resolution reports now consume `semantic_module.drop_obligations`,
  keeping the compatibility planned-drop vector out of that reporting path.
- 2026-08-27: `SemanticModuleSummary` now records DynamicArray descriptor facts with descriptor owner, descriptor
  source type, element source type, origin kind, and source line. Descriptor cleanup planning consumes those facts.
- 2026-08-27: DynamicArray lifetime planning, lowering cleanup matching, pipeline readiness reports, and CLI
  descriptor-origin reports now consume semantic-summary descriptor facts through a compatibility projection.
- 2026-08-27: Direct lowering fixtures now construct semantic-summary DynamicArray descriptor facts directly, replacing
  direct fixture writes to the compatibility descriptor-origin vector.
- 2026-08-27: `SemanticAnalysisResult` no longer exposes the mirrored DynamicArray descriptor-origin vector; descriptor
  reports are projected from `semantic_module.dynamic_array_descriptors`.
- 2026-08-27: Semantic DynamicArray descriptor report helpers now use descriptor-summary terminology and report directly
  from `semantic_module.dynamic_array_descriptors`; lowering retains only a narrow cleanup-origin projection bridge.
- 2026-08-28: Semantic planned-drop reports now render `semantic_module.drop_obligations` directly, and semantic drop
  resolution/diagnostic paths share the public semantic drop-obligation projection helper.
- 2026-08-28: `SemanticAnalysisResult` no longer exposes the compatibility planned-drop vector; semantic drop
  obligation summary facts are the result-level source for semantic drop reports.
- 2026-08-28: Lowering descriptor match gates now read `semantic_module.dynamic_array_descriptors` directly for
  owner/type/kind checks instead of projecting descriptor-origin records for those existence tests.
- 2026-08-28: DynamicArray cleanup collection, lifetime planning, and pipeline readiness now consume descriptor
  summaries directly; the semantic descriptor projection helper has been removed.
- 2026-08-28: Runtime-level DynamicArray descriptor lifetime helpers no longer expose descriptor-origin overloads; tests
  now exercise descriptor-summary overloads.
- 2026-08-28: Internal DynamicArray descriptor lifetime/readiness state now uses descriptor-summary binding
  terminology. Pinned report text remains unchanged for compatibility.
- 2026-08-28: Runtime-index member-cleanup production default gates now have a shared pipeline option builder, with
  driver defaults delegated to that typed pipeline helper.
- 2026-08-28: Direct no-option pipeline LLVM/object emission now uses the shared production option builder, aligning
  library and CLI emission defaults for promoted runtime-index cleanup gates.
- 2026-08-28: Shared production pipeline defaults now enable DynamicArray construction/index/append/cleanup and
  computed `for` gates. Source Drop lowering remains separately controlled.
- 2026-08-28: Source Drop default promotion audit found cleanup-shape drift in final aggregate cleanup fixtures.
  Source Drop lowering remains opt-in until aggregate Drop call expectations and cleanup proof boundaries are migrated
  deliberately.
- 2026-08-28: A Source Drop production-default trial also exposed a runtime double-free in
  `dynamic_array_owned_constructor_fixed_array_record_field_move_run.or` when aggregate Drop cleanup replaced inline
  field cleanup. Promotion now requires a proof fix for moved-field finalization plus aggregate Drop delegation before
  source Drop can join shared production defaults.
- 2026-08-28: Constructor-owned aggregate arguments now release moved cleanup ownership through the shared moved-cleanup
  expression helper. The fixed-array record-field move fixture links and runs with production defaults plus explicit
  source Drop opt-in.
- 2026-08-28: Returned fixed-array aggregate cleanup now has production-default run coverage with explicit source Drop
  opt-in. The checked `make_outer` path returns `Outer(items)` after moving the local fixed array into the returned
  record.
- 2026-08-28: Nested returned aggregate cleanup now has production-default run coverage with explicit source Drop
  opt-in. The checked `make_outer` path returns `Outer(inner)` after moving the local nested record into the returned
  record.
- 2026-08-28: Source Drop production-default trial exposed a double free in
  `dynamic_array_owned_constructor_member_path_move_run.or` when `Outer(holder.items)` aliases moved DynamicArray
  descriptors that are later dropped through both `Holder` and `Outer`; source Drop remains opt-in while moved
  member-path constructor transfer is fixed.
- 2026-08-28: Moved member-path constructor transfer now disarms moved DynamicArray cleanup descendants through the
  shared moved cleanup release helper. Source Drop opt-in coverage now links and runs
  `dynamic_array_owned_constructor_member_path_move_run.or` for `Outer(holder.items)`.
- 2026-08-28: Source Drop lowering now joins shared production defaults. Default pipeline and CLI coverage now include
  generated source Drop functions for audited DynamicArray aggregate cleanup paths after moved member-path constructor
  transfer disarms moved source descriptors.
- 2026-08-29: Runtime-index constructor move shape-fault coverage now derives from shared production pipeline defaults
  and only overrides audit collection plus targeted fault injection. This keeps source Drop, runtime-index constructor
  move, and DynamicArray production gates under the same default option path.
- 2026-08-29: Runtime-index cleanup audit driver options and fully-enabled constructor move smoke calls now derive from
  shared production pipeline defaults, adding only audit/module-rewrite overrides where the test needs them.
- 2026-08-29: Runtime-index staged member-cleanup gate tests now use named helpers for audit-only, IR-mutation, and
  production-gate request states while deriving their base behavior from shared production defaults.
- 2026-08-29: Multi-candidate runtime-index cleanup fixtures now use the shared production-default audit/module-rewrite
  helper for separate-function, overlapping same-function, and non-overlapping same-function coverage.
- 2026-08-29: Single-candidate runtime-index module-mutation and module-rewrite checks now use named option helpers,
  including the adjacent DynamicArray computed-index rejection fixture.
- 2026-08-29: Runtime-index emission, insertion, mutation, and Drop-surface staged checks now use named option helpers
  that preserve the old gate boundaries while removing repeated option literals.
- 2026-08-29: Runtime-index source-drop audit-only and rewrite-execution-only staged checks now use named option helpers
  that keep the gate shape explicit without repeating raw option literals.
- 2026-08-29: The remaining runtime-index option-literal audit found no further helper cleanup that improves
  staged-gate clarity. The new smoke guard pins the source-drop audit-only and rewrite-execution-only helper states.
- 2026-08-29: Runtime-index same-function splice-conflict diagnostics now carry trimmed source-line snippets for both
  conflicting candidates through typed pipeline state, CLI audit output, and blocked emit-LLVM readiness diagnostics.
- 2026-08-29: Runtime-index module-IR production-readiness blocker reports now carry trimmed primary source-line text
  alongside source-line numbers. Pipeline and driver smoke coverage pin the real-source blocker output.
- 2026-08-29: Runtime-index member-cleanup mutation-stage reports now carry source-line metadata from the originating
  computed-index constructor move through operation planning, validation, conflict checks, apply authorization,
  post-apply verification, readiness verdicts, and guarded rewrite execution reports.
- 2026-08-29: Runtime-index member-cleanup mutation-stage audit and readiness report paths now enrich those source-line
  records with trimmed source-text snippets in the pipeline layer, keeping source buffers out of lowering.
- 2026-08-29: Runtime-index member-cleanup production-readiness output now promotes ready mutation/rewrite member
  cleanup into the top-level cleanup proof and production fields, and hides superseded old production blocker lines for
  promoted keyed records plus superseded whole-element cleanup detail lines.
- 2026-08-29: Runtime-index member-cleanup production coverage now includes a source-backed `DynamicArray<Box>`
  transfer whose computed index comes from a final `if` helper. Ordinary `run`, `--emit-llvm`, object/link/run,
  `--emit-object`, and `--build` paths all cover the branch-derived index.
- 2026-08-29: Runtime-index member-cleanup production coverage now also includes a source-backed `DynamicArray<Box>`
  transfer whose computed index comes from a final `switch` helper, pinned across the same ordinary user-facing paths.
- 2026-08-29: Runtime-index member-cleanup production coverage now includes an approved choice payload binding over a
  source-backed `DynamicArray<Box>` payload, pinned across ordinary `run`, `--emit-llvm`, object/link/run,
  `--emit-object`, and `--build`.
- 2026-09-12: Runtime-index choice-payload computed member cleanup-run fixtures now use full production smoke coverage
  instead of duplicate emit-only assertions, covering `run`, LLVM object emission/link/run, object emission, and
  `--build` execution.
- 2026-09-12: DynamicArray receiver missing-Drop fixtures that already execute successfully now use full production
  smoke coverage instead of emit-only checks across `run`, LLVM object emission/link/run, `--emit-object`, and
  `--build`.
- 2026-09-12: Runnable generic DynamicArray missing-Drop projection fixtures now use full production smoke coverage
  instead of emit-only checks. The remaining owned-parameter missing-Drop fixture stays emit-only since its source-level
  `main()` exits nonzero.
- 2026-09-12: The remaining generic owned-parameter missing-Drop boundary now has a named smoke helper that verifies
  specialized LLVM emission, owned-element cleanup/deallocation IR, and the expected source-level runtime exit status.
- 2026-09-12: The generic driver smoke no longer keeps a broad emit-only success helper. Remaining compile-only
  boundaries use named helpers that state their expected runtime behavior.
- 2026-08-29: The approved choice-payload runtime-index member-cleanup shape now has negative smoke coverage for
  post-transfer payload reuse and missing owned-element Drop authorization.
- 2026-08-29: Scoped local DynamicArray cleanup now suppresses runtime-index cleanup owners before switch/branch-arm
  cleanup emission. The approved choice-payload member-cleanup fixture now pins a single `items.member_cleanup` path
  with no duplicate `items.dynamic_array_cleanup` loop.
- 2026-08-30: Runtime-index member cleanup now covers a nested choice-payload aggregate owner path
  `holder.items[index + zero].box.item`. Member-owned DynamicArray reads preserve the projected descriptor pointer,
  stored choice-payload cleanup suppresses the matching promoted runtime-index owner, and ordinary `run`,
  `--emit-llvm`, object/link/run, `--emit-object`, and `--build` paths cover the fixture.
- 2026-08-30: The nested choice-payload aggregate-owner runtime-index member-cleanup shape now has negative smoke
  coverage for post-transfer member reuse and missing owned-element Drop authorization.
- 2026-08-30: Final switch/if ownership reuse failures now surface the direct `use after move` diagnostic instead of
  wrapping the message in final-control-flow lowering context. The diagnostic still preserves the precise owner/index
  path for runtime-index member cleanup.
- 2026-08-30: DynamicArray owned-element push Drop-authorization diagnostics now include the source owner and element
  type, so runtime-index cleanup fixtures can distinguish `items`/`holder.items` setup paths and `Box`/`Wrap`
  obligations from the CLI error text.
- 2026-08-30: Runtime-index member-cleanup production blocker diagnostics now include source-line metadata when the
  originating constructor move is known, aligning cleanup-proof blocker output with later mutation-stage diagnostics.
- 2026-08-30: Runtime-index member-cleanup production blocker diagnostics now include trimmed source text when
  source-line metadata is available, matching the mutation-stage diagnostic correlation path.
- 2026-08-30: Runtime-index member-cleanup promotion blocker diagnostics now carry source-line metadata from the gate
  or matched readiness record and include trimmed source text when the source buffer is available.
- 2026-08-30: Runtime-index member-cleanup promotion checklist and promotion seam reports now carry source-line
  metadata and trimmed source text when the originating constructor move is known.
- 2026-08-30: Runtime-index member-cleanup typed promotion gate reports now carry source-line metadata and trimmed
  source text when the originating constructor move is known.
- 2026-08-30: Runtime-index member-cleanup execution summary reports now carry source-line metadata and trimmed source
  text when the originating constructor move is known.
- 2026-08-30: Runtime-index member-cleanup helper binding and primary production-readiness reports now carry source-line
  metadata and trimmed source text when the originating constructor move is known.
- 2026-08-30: Runtime-index member-cleanup function-rewrite candidate, edit-script, staged-apply, and module-mutation
  reports now carry source-line metadata and trimmed source text when the originating constructor move is known.
- 2026-08-30: Runtime-index member-cleanup plan, proof, sketch, target, emission gate, insertion, composition, and
  CFG-slice reports now carry source-line metadata and trimmed source text when the originating constructor move is
  known.
- 2026-08-30: Runtime-index member-cleanup source-correlation audit closed the remaining raw audit enrichment mismatch:
  promotion blocker lines now receive trimmed source text in the lowering-emission report path as well as the readiness
  report path.
- 2026-08-30: Three-case owned-result `DynamicArray<Payload>` switch, nested-switch, and mixed switch/if cleanup
  fixtures now have generic CLI production coverage across ordinary `run`, `--emit-llvm`, object/link/run,
  `--emit-object`, and `--build`.
- 2026-08-30: Owned-result `DynamicArray<Payload>` ternary helper-call, named helper-call, named chained helper-call,
  and branch-consumer scratch cleanup fixtures now have generic CLI production coverage across ordinary `run`,
  `--emit-llvm`, object/link/run, `--emit-object`, and `--build`.
- 2026-08-30: Owned-result branch-consumer direct, chained, alias, nested-alias, asymmetric-alias, helper-alias,
  local-chain, three-local-helper, distinct-local-name, and mixed-direct cleanup fixtures now have the same generic CLI
  production coverage matrix.
- 2026-08-30: Returned aggregate-field stored choice-payload forwarding, branch-forwarding, nested-field,
  distinct nested-field, and multi-hop returned forwarding `DynamicArray` fixtures now have generic CLI production
  coverage across ordinary `run`, `--emit-llvm`, object/link/run, `--emit-object`, and `--build`.
- 2026-08-30: Owned-result branch-consumer nested-ternary, asymmetric-wrapper, mixed-wrapper, nested-wrapper-argument,
  and wrapper-result final-consumer cleanup fixtures now have the same generic CLI production coverage matrix.
- 2026-08-30: Owned-result branch-consumer nested helper-argument and asymmetric nested helper-argument cleanup
  fixtures now have the same generic CLI production coverage matrix.
- 2026-08-30: A generic CLI coverage-gap audit found remaining positive `DynamicArray` cleanup fixtures outside the
  production CLI matrix. Direct returned, alias-chain, helper-call, choice-payload, aggregate-field, nested-field, and
  branch-returned computed cleanup fixtures now have generic CLI production coverage.
- 2026-08-30: Branch-forwarded, branch-mixed-forwarded, and switch-forwarded returned aggregate-field and nested
  aggregate-field owned-computed cleanup fixtures now have generic CLI production coverage.
- 2026-08-30: Branch-mixed-forwarded, switch-forwarded, and switch-mixed-forwarded returned aggregate-field and nested
  aggregate-field final-if/final-switch cleanup fixtures now have generic CLI production coverage.
- 2026-08-30: Straight helper-forwarded returned nested aggregate-field final-if/final-switch cleanup fixtures now have
  generic CLI production coverage.
- 2026-08-30: Choice-payload switch/final-switch binding owned-computed cleanup fixtures now have generic CLI
  production coverage.
- 2026-08-30: Local final-if/final-switch `DynamicArray` cleanup fixtures, including consumed-owner variants, now have
  generic CLI production coverage.
- 2026-08-30: Owned-parameter branch/switch `DynamicArray` cleanup fixtures now have generic CLI production coverage.
- 2026-08-30: Owned-result direct, returned-local, and nested final-if/final-switch `DynamicArray` cleanup fixtures now
  have generic CLI production coverage.
- 2026-08-30: Owned-result direct nested-if/switch and mixed if-switch/switch-if branch cleanup fixtures now have
  generic CLI production coverage.
- 2026-08-30: Owned-result multi-nested-switch, if-two-switches, and switch-two-ifs cleanup fixtures now have generic
  CLI production coverage.
- 2026-08-30: Returned aggregate-field and nested aggregate-field final-if/final-switch cleanup fixtures now have
  generic CLI production coverage.
- 2026-08-30: Switch-returned base, aggregate-field, and nested aggregate-field computed/final-control cleanup fixtures
  now have generic CLI production coverage.
- 2026-08-30: Remaining owned-result helper cleanup fixtures now have generic CLI production coverage. The positive
  `dynamic_array*cleanup_run.or` fixture audit now reports no remaining generic CLI production gaps.
- 2026-08-30: Generic CLI `DynamicArray` cleanup production coverage is split into targeted CTest modes for
  owned-result, returned, control-flow, and forwarded cleanup groups while preserving the direct all-mode smoke path.
- 2026-08-30: Generic CLI timing showed `core` and forwarded cleanup as the longest split modes. Forwarded cleanup is
  further split into returned-final, forwarded-computed, forwarded-final, and wrapper-final-consumer CTest modes.
- 2026-08-30: Generic CLI runtime-indexed constructor/member cleanup coverage is isolated into its own CTest mode so
  `core` no longer carries that lowering-heavy fixture family.
- 2026-09-09: Positive runtime-indexed member-transfer fixtures no longer declare `interface Drop` or
  `implements Drop`. Pipeline and driver smoke coverage verifies compiler-derived member cleanup bindings for direct,
  sibling, paired, final-control, and choice-payload transfers.
- 2026-09-09: Positive direct owned DynamicArray receiver fixtures no longer declare `interface Drop` or
  `implements Drop`. Generic CLI smoke coverage verifies compiler-derived cleanup for direct, forwarded, ternary,
  append, replace, and count receiver calls.
- 2026-09-09: Positive aggregate DynamicArray receiver fixtures no longer declare `interface Drop` or
  `implements Drop`. Generic CLI smoke coverage verifies compiler-derived cleanup for returned, static-indexed, nested
  static-indexed, sibling-field, and runtime-indexed aggregate receiver chains.
- 2026-09-09: Positive choice-payload and generic DynamicArray fixtures no longer declare `interface Drop` or
  `implements Drop`. Examples, generic CLI, canonical pipeline, and cleanup-audit smoke coverage verify
  compiler-derived cleanup for choice payloads, generic owned parameters, owned element projections, nested fixed-array
  projections, the complete contract, and the cleanup audit fixture.
- 2026-09-09: The remaining non-rejected cleanup-stub fixtures no longer declare `interface Drop` or
  `implements Drop`. Generic mismatch diagnostics and runtime-index cleanup candidate/composition fixtures now use
  compiler-derived cleanup while preserving their smoke-test contracts.
- 2026-09-09: Out-of-bounds runtime-trap fixtures no longer declare `interface Drop` or `implements Drop`. Generic CLI
  smoke coverage verifies compiler-derived cleanup preserves dynamic-index guard and trap behavior for runtime-indexed
  constructor moves and DynamicArray receiver chains.
- 2026-09-09: Choice-constructor member-path reuse rejection fixtures no longer declare `interface Drop` or
  `implements Drop`. Generic CLI smoke coverage verifies compiler-derived cleanup preserves direct post-move reuse
  diagnostics for single-payload, multi-payload, multi-variant, indexed, computed-index, and nested member paths.
- 2026-09-09: DynamicArray record-constructor member-path reuse rejection fixtures no longer declare `interface Drop`
  or `implements Drop`. Generic CLI smoke coverage verifies compiler-derived cleanup preserves direct post-move reuse
  diagnostics for direct, indexed, and nested constructor member paths.
- 2026-09-09: Runtime-indexed record and choice constructor computed-index reuse rejection fixtures no longer declare
  `interface Drop` or `implements Drop`. Generic CLI smoke coverage verifies compiler-derived cleanup preserves the
  direct `use after move: holder.items[index]` diagnostic across emit-LLVM and production paths.
- 2026-09-09: Runtime-indexed DynamicArray constructor computed-index reuse rejection fixtures no longer declare
  `interface Drop` or `implements Drop`. Generic CLI smoke coverage verifies compiler-derived cleanup preserves direct
  post-move reuse diagnostics for direct, sibling-preserving, computed-expression, and nested sibling paths.
- 2026-09-09: Forwarded-parameter DynamicArray owned-computed rejection fixtures no longer declare `interface Drop` or
  `implements Drop`. Array CLI smoke coverage verifies compiler-derived cleanup preserves owner-mismatch, cycle,
  depth-limit, alias-extra-statement, and alias-reassignment diagnostics across direct and final-control helper paths.
- 2026-09-09: Forwarded choice-payload DynamicArray owned-computed rejection fixtures no longer declare
  `interface Drop` or `implements Drop`. Array CLI smoke coverage verifies compiler-derived cleanup preserves
  switch-binding reuse, final-control owner-mismatch, branch-local alias, and alias-reassignment diagnostics.
- 2026-09-09: Forwarded returned aggregate-field DynamicArray rejection fixtures no longer declare `interface Drop` or
  `implements Drop`. Array CLI and pipeline smoke coverage verify compiler-derived cleanup preserves returned-field
  post-move reuse, final-control branch-local reuse, helper owner-mismatch, and unsupported-shape diagnostics.
- 2026-09-09: Static-indexed aggregate DynamicArray rejection fixtures no longer declare `interface Drop` or
  `implements Drop`. Array CLI smoke coverage verifies compiler-derived cleanup preserves owner-mismatch,
  dynamic-index, and unsupported-helper-shape diagnostics.
- 2026-09-09: Owned-parameter DynamicArray rejection fixtures no longer declare `interface Drop` or `implements Drop`.
  Array CLI and pipeline smoke coverage verify compiler-derived cleanup preserves second-use, receiver-after-move,
  forwarding, branch, and switch cleanup diagnostics.
- 2026-09-10: Owned-result ternary DynamicArray rejection fixtures no longer declare `interface Drop` or
  `implements Drop`. Array CLI and pipeline smoke coverage verify compiler-derived cleanup preserves selected-result
  reuse, branch-consumer alias, helper, scratch, and nested-wrapper diagnostics.
- 2026-09-10: Returned aggregate-field DynamicArray rejection fixtures no longer declare `interface Drop` or
  `implements Drop`. Array CLI and pipeline smoke coverage verify compiler-derived cleanup preserves direct,
  branch-returned, switch-returned, nested, final-if, and final-switch reuse diagnostics.
- 2026-09-10: Receiver/member-chain DynamicArray rejection fixtures no longer declare `interface Drop` or
  `implements Drop`. Generic CLI smoke coverage verifies compiler-derived cleanup preserves named-element,
  computed-index, nested-field, choice-payload, multi-payload, multi-variant, append-statement, and count reuse
  diagnostics.
- 2026-09-10: DynamicArray read/projection/push rejection fixtures no longer declare `interface Drop` or
  `implements Drop`. Generic CLI, array CLI, and pipeline smoke coverage verify compiler-derived cleanup preserves
  owned-read, owned-projection, push-after-transfer, and indexed-assignment RHS reuse diagnostics.
- 2026-09-10: Residual owned-result and choice-payload DynamicArray rejection fixtures no longer declare
  `interface Drop` or `implements Drop`. Array CLI, generic CLI, and pipeline smoke coverage verify compiler-derived
  cleanup preserves branch/switch owner-mismatch, returned choice-payload reuse, final switch-binding reuse,
  helper-return reuse, and multi-switch consumed-scratch reuse diagnostics.
- 2026-09-11: Forwarded-parameter DynamicArray computed cleanup now accepts direct and final-control local alias
  handoffs with intervening harmless local bindings. Array CLI smoke coverage verifies `run`, `--emit-llvm`,
  `--emit-object`, and `--build` success while owner-read and alias-reassignment fixtures remain rejected.
- 2026-09-11: Forwarded-parameter DynamicArray alias handoff coverage now includes multiple harmless local bindings
  across direct, final-if, and final-switch helper shapes. The proof scanner checks ternary alternate arms before
  accepting a harmless local.
- 2026-09-11: Forwarded-parameter DynamicArray alias handoff rejection coverage now includes direct, final-if, and
  final-switch helpers where a scalar local reads the transferred owner through a ternary alternate arm. Source-query
  coverage keeps those helper shapes out of accepted alias handoffs, while Array CLI smoke coverage verifies
  use-after-move rejection across `run`, `--emit-llvm`, `--emit-object`, and `--build`.
- 2026-09-11: Forwarded-parameter DynamicArray alias handoff rejection coverage now also includes binary, cast, and
  unary scalar locals that read the transferred owner after alias binding. Direct, final-if, and final-switch source
  fixtures verify use-after-move rejection across `run`, `--emit-llvm`, `--emit-object`, and `--build`.
- 2026-09-11: Forwarded-parameter DynamicArray computed cleanup now includes production coverage for final `switch`
  with nested final `if` forwarding the same owner. This mirrors the existing final `if` plus nested final `switch`
  fixture and verifies `run`, `--emit-llvm`, `--emit-object`, and `--build`.
- 2026-09-11: Runtime-indexed member-cleanup rewrite enablement now uses a single internal lowering-options helper.
  Smoke coverage pins incomplete gate combinations as disabled and the complete gate as enabled, reducing accidental
  half-configured cleanup rewrites while preserving current syntax and production behavior.
- 2026-09-11: The obsolete `--test-only-runtime-indexed-constructor-move-run` driver command has been removed.
  Runtime-indexed constructor-move success and reuse-rejection coverage remains on ordinary production driver paths.
- 2026-09-11: The obsolete `--test-only-runtime-indexed-member-cleanup-run` driver command has been removed.
  Typed promotion-gate and execution-summary coverage now lives in direct pipeline smoke assertions, while production
  behavior remains covered by ordinary driver paths.
- 2026-09-11: Generic driver smoke coverage now names the computed DynamicArray owner-mismatch production-failure
  helper directly. The covered fixtures still verify rejection across `run`, `--emit-llvm`, `--emit-object`, and
  `--build`.
- 2026-09-11: Runtime-indexed DynamicArray member/sibling reuse-rejection production coverage now uses a named helper.
  The fixtures continue to verify use-after-move diagnostics across `run`, `--emit-llvm`, `--emit-object`, and
  `--build`, while rejecting stale unsupported-return fallback diagnostics.
- 2026-09-12: Receiver method-chain DynamicArray reuse-rejection production coverage now uses a named helper. The
  fixtures continue to verify receiver/member-chain use-after-move diagnostics across `run`, `--emit-llvm`,
  `--emit-object`, and `--build`.
- 2026-09-12: Runtime-indexed fixed record/choice constructor reuse-rejection production coverage now uses a named
  helper. The fixtures continue to verify indexed member use-after-move diagnostics across `run`, `--emit-llvm`,
  `--emit-object`, and `--build`.
- 2026-09-12: Receiver method-chain DynamicArray reuse-rejection emit-LLVM coverage now uses a named helper. The
  fixtures continue to verify receiver/member-chain use-after-move diagnostics while rejecting stale fallback
  diagnostics.
- 2026-09-12: Runtime-indexed DynamicArray member/sibling reuse-rejection emit-LLVM coverage now uses a named helper.
  The fixtures continue to verify indexed member use-after-move diagnostics while rejecting stale fallback diagnostics.
- 2026-09-12: Runtime-indexed fixed record/choice constructor reuse-rejection emit-LLVM coverage now uses a named
  helper. The broader emit-failure helper is now only an internal delegate for named smoke boundaries.
- 2026-09-12: The shared emit-LLVM diagnostic helper now uses delegate-oriented wording. Named smoke helpers remain
  responsible for fixture-family intent.
- 2026-09-12: The shared production-path diagnostic helper now uses delegate-oriented wording. Named smoke helpers
  remain responsible for fixture-family intent across `run`, `--emit-llvm`, `--emit-object`, and `--build`.
- 2026-09-12: Computed DynamicArray `for` production readiness now has a combined driver audit line covering the
  production gate, sequence metadata, inserted cleanup transition, state verification, owner matching, and cleanup
  emission authorization predicates.
- 2026-09-12: CLI cleanup-audit smoke coverage now verifies the combined computed DynamicArray `for`
  production-readiness line for the local same-owner computed iterable fixture.
- 2026-09-12: CLI cleanup-audit smoke coverage now also verifies the blocked combined computed DynamicArray `for`
  production-readiness line for the rejected computed iterable fixture.
- 2026-09-12: Computed DynamicArray owner-mismatch diagnostics now state the expected single cleanup-owner condition
  before listing branch owners, with source-query, lowering, and CLI smoke coverage updated.
- 2026-09-12: Computed DynamicArray cleanup-owner-unproven summaries now include per-branch cleanup-owner proof
  statuses, with source-query smoke coverage pinning predicted semantic descriptor origins.
- 2026-09-12: Computed DynamicArray owner-mismatch CLI coverage now verifies the descriptor-owner requirement,
  short owner-mismatch summary, production emission gate, and absence of cleanup-owner-unproven wording across `run`,
  `--emit-llvm`, `--emit-object`, and `--build`.
- 2026-09-12: Computed DynamicArray cleanup-owner-unproven coverage now reaches the production lowering boundary
  through an internal proof-suppression fixture, keeping the defensive diagnostic pinned without treating it as a
  production-source gap.
- 2026-09-12: Computed DynamicArray same-owner pipeline coverage now verifies real source semantic summaries remain
  proven even when parameter lowering is disabled. The cleanup-owner-unproven diagnostic remains reachable through
  internal proof-suppression seams, not ordinary production source.
- 2026-09-12: Scalar `DynamicArray<T>` parameter `push` now lowers on the production descriptor path. Array CLI smoke
  coverage verifies descriptor grow/write-back IR and executable behavior for `DynamicArray<UInt32>` parameters.
- 2026-09-12: Scalar `DynamicArray<T>` parameter indexed assignment now lowers on the production descriptor path.
  Array CLI smoke coverage verifies bounds-checking IR, scalar element store, cleanup, and executable behavior for
  `DynamicArray<UInt32>` parameters.
- 2026-09-12: Owned-element `DynamicArray<T>` parameter indexed assignment now has production CLI coverage. The
  checked-in fixture verifies old-element cleanup, replacement store ordering, final parameter cleanup, and executable
  behavior for `DynamicArray<Payload>` parameters without source-visible cleanup syntax.
- 2026-09-12: Owned-element `DynamicArray<T>` parameter indexed assignment inside an `if` branch now has production
  CLI coverage. The fixture verifies replacement cleanup/store ordering inside the branch and final parameter cleanup
  after the branch merge.
- 2026-09-12: Owned-element `DynamicArray<T>` parameter indexed assignment inside a `switch` case now has production
  CLI coverage. The fixture verifies replacement cleanup/store ordering inside the selected case and final parameter
  cleanup after the switch merge.
- 2026-09-12: Owned-element `DynamicArray<T>` parameter indexed assignment inside a finite `while` loop now has
  production CLI coverage. The fixture verifies replacement cleanup/store ordering inside the loop and final parameter
  cleanup after loop exit.
- 2026-09-12: Owned-element `DynamicArray<T>` parameter indexed assignment inside a finite `repeat` loop now has
  production CLI coverage. The fixture verifies replacement cleanup/store ordering inside the repeat body and final
  parameter cleanup after repeat exit.
- 2026-09-12: Owned `DynamicArray<T>` parameter moves inside finite loop bodies now preserve ownership-transfer state
  after loop exit. Production CLI coverage rejects a post-loop `items.length()` read after `items` is moved into a
  helper call inside a finite `while` or `repeat` loop body.
- 2026-09-13: Owned-element `DynamicArray<T>` parameter indexed assignment before terminal loop-control transfers now
  has production CLI coverage. The fixtures verify replacement cleanup/store ordering before `break` and `continue`,
  and reject post-loop reads after moving an owned parameter before either loop-control transfer.
- 2026-09-13: Owned-element `DynamicArray<T>` parameter indexed assignment before terminal `repeat` loop-control
  transfers now has production CLI coverage. The fixtures verify replacement cleanup/store ordering before `break`
  and `continue`, and reject post-repeat reads after moving an owned parameter before either transfer.
- 2026-09-13: Nested loop-control coverage now verifies owned-element `DynamicArray<T>` parameter replacement and
  move safety across inner loop exits. Fixtures cover inner `while` `break`, inner `repeat` `continue`, and stale
  post-outer-loop reads after moving the owned parameter inside the inner loop body.
- 2026-09-13: Nested loop-control coverage now also covers inner `while` `continue` and inner `repeat` `break` for
  owned-element `DynamicArray<T>` parameter replacement and stale post-outer-loop reads after inner moves.
- 2026-09-13: Aggregate-path owned-element `DynamicArray<T>` replacement now emits old-element cleanup before storing
  a replacement through a record field path. Production CLI coverage also rejects repeated moves of the same aggregate
  field projection.
- 2026-09-13: Nested aggregate-path owned-element `DynamicArray<T>` replacement now has production CLI coverage for
  `holder.inner.items[index] = value` cleanup/store ordering and repeated nested field move rejection.
- 2026-09-13: Static-indexed aggregate-path owned-element `DynamicArray<T>` replacement now has production CLI
  coverage for `holder.items[0].values[index] = value` cleanup/store ordering and repeated static-indexed field move
  rejection.
- 2026-09-13: Runtime-indexed fixed-array aggregate-path owned-element `DynamicArray<T>` replacement now has production
  CLI coverage for `holder.items[index].values[item] = value` cleanup/store ordering, fixed-array bounds guarding, and
  repeated runtime-indexed field move rejection.
- 2026-09-13: Nested runtime-indexed fixed-array aggregate-path owned-element `DynamicArray<T>` replacement now has
  production CLI coverage for `holder.groups[group_index].items[item_index].values[item] = value` cleanup/store
  ordering, repeated bounds guarding, and repeated nested runtime-indexed field move rejection.
- 2026-09-13: Nested runtime-indexed fixed-array aggregate-path out-of-bounds coverage now verifies emitted guard
  ordering and runtime trap behavior for `holder.groups[group_index].items[item_index].values[item] = value`.
- 2026-09-13: Nested runtime-indexed fixed-array aggregate-path item-index out-of-bounds coverage now verifies the
  second fixed-array guard traps before DynamicArray element access.
- 2026-09-13: Nested runtime-indexed aggregate-path DynamicArray index out-of-bounds coverage now verifies both
  fixed-array guards pass before the DynamicArray element guard traps.
- 2026-09-13: Nested runtime-indexed aggregate-path DynamicArray index success coverage now verifies fixed-array
  guards, DynamicArray guard, old-element cleanup, replacement store, object emission, build, and run behavior.
- 2026-09-13: Nested runtime-indexed aggregate-path DynamicArray reuse-rejection coverage now rejects dynamic-index
  element replacement after the same runtime-indexed descriptor projection has been moved.
- 2026-10-17: Reusable distinct-root runtime-index proofs now require integer-producing expressions. Source-query
  smoke coverage accepts matching integer arithmetic and rejects matching Boolean names and comparisons before
  selected-owner lowering.
- 2026-10-17: Reusable distinct-root runtime-index proofs now accept pure integer ternaries. Production CLI coverage
  verifies both root and index outcomes, shared index values across candidate roots, LLVM emission, object emission,
  executable linking, and runtime behavior.
- 2026-10-17: Reusable distinct-root runtime-index proofs now preserve integer width and signedness. Source-query
  coverage accepts contextual integer literals and rejects mixed-width arithmetic, mixed-signedness ternary arms, and
  mixed-width comparison conditions before selected-owner lowering.
- 2026-10-17: Reusable distinct-root runtime-index proofs now accept integer fields on named record-member paths.
  Source-query coverage includes nested paths and rejects Boolean, mixed-width, call-rooted, and indexed-rooted
  projections. Production CLI coverage verifies one nested field load per reachable selection branch, shared use
  across both aggregate roots, LLVM emission, object emission, executable linking, and runtime behavior.
- 2026-10-17: Reusable distinct-root runtime-index casts now use the typed operand proof. Coverage accepts a nested
  `UInt32` member widened to `UInt64`, rejects Boolean names and fields cast to integers, and verifies one `zext` per
  reachable selection branch through LLVM emission, object emission, executable linking, and runtime behavior.
- 2026-10-17: Reusable distinct-root runtime indexes now accept integer fields reached through compile-time
  fixed-array paths. Source-query coverage accepts direct and nested static paths and rejects dynamic path indexes and
  non-integer leaves. Production coverage verifies one `groups[0]` projection and one widened scalar load per reachable
  selection branch across LLVM emission, object emission, executable linking, and runtime behavior.
- 2026-10-17: Reusable distinct-root runtime indexes now accept compile-time fixed-array integer elements as direct
  leaves. Source-query coverage accepts top-level and nested arrays and rejects dynamic indexes and Boolean elements.
  Production coverage composes `groups[0].selected` with `indices[0]` and verifies one projection of each per reachable
  selection branch across LLVM emission, object emission, executable linking, and runtime behavior.
- 2026-10-18: Reusable distinct-root runtime indexes now accept integer leaves reached through runtime-indexed named
  paths. Source-query coverage accepts direct array elements and indexed record fields while rejecting call and
  Boolean path indexes. Production coverage composes `groups[0].selected` with `indices[slot]` and verifies one inner
  bounds guard and scalar projection per reachable branch across LLVM emission, object emission, linking, and runtime.
- 2026-10-18: Nested runtime-indexed integer source paths now have source-query and production coverage. The production
  fixture composes `groups[0].selected`, `indices[slot]`, and `matrix[row][column]`; LLVM checks pin one ordered row and
  column guard plus one nested scalar projection per reachable branch, followed by object emission, linking, and run.
- 2026-10-18: Runtime-indexed record-member source paths now have source-query and production coverage. The production
  fixture composes `groups[group_slot].selected`, `indices[slot]`, and `matrix[row][column]`; LLVM checks pin each group
  bounds guard before its branch-local member projection across object emission, executable linking, and runtime.
- 2026-10-18: Runtime-indexed integer source paths now have representative deepest-path bounds-failure coverage for
  both ternary outcomes. Invalid `matrix[row][column]` projections trap before the outer bucket-owner guard, while LLVM
  emission, object emission, and executable construction succeed for both selected branches.
- 2026-10-18: Dependent runtime-indexed integer source paths now have production verification. For
  `matrix[indices[slot] as UInt64][column]`, each selected branch emits the slot guard and scalar load before the cast,
  derived row guard and projection, and column guard and projection; every stage is evaluated once before the outer
  owner index.
- 2026-10-18: Dependent runtime-indexed integer source paths now have derived-row bounds-failure coverage for both
  ternary outcomes. An invalid `indices[slot]` value traps at the matrix row guard after the slot load and cast, before
  column evaluation or outer owner projection; object emission and executable construction remain valid.
- 2026-10-18: Dependent runtime-indexed integer source paths now have source-slot bounds-failure coverage for both
  ternary outcomes. An invalid `slot` traps before the `indices` element projection, load, cast, derived row, column,
  or outer owner paths, completing slot, row, and column failure coverage for the dependent source chain.
- 2026-10-18: Dependent runtime-indexed record-member source paths now have semantic and production verification.
  `groups[indices[slot] as UInt64].selected` preserves slot access, dependent group guarding, member projection, and
  scalar widening exactly once per selected branch before outer owner indexing.
- 2026-10-18: Dependent runtime-indexed record-member source paths now have group bounds-failure coverage for both
  ternary outcomes. An invalid derived group index traps after slot projection, load, and widening, before member
  projection or outer owner indexing; object emission and executable construction remain valid.
- 2026-10-19: Reusable runtime-index ternary conditions now accept pure Boolean member and index paths rooted in named
  bindings. Production coverage for `flags[condition_slot]` verifies one ordered bounds guard, Boolean projection and
  load, index-selection PHI, and outer owner guard per selected branch. Call-rooted and null-safe paths remain excluded.
- 2026-10-19: Boolean aggregate-path ternary conditions now have condition-slot bounds-failure coverage for both outer
  branch outcomes. Invalid slots trap before Boolean projection and load, index selection, or outer owner indexing;
  LLVM emission, object emission, and executable construction remain valid.
- 2026-10-19: Boolean record-member conditions reached through runtime-indexed named paths now have semantic and
  production coverage. `groups[group_slot].enabled` is evaluated once per selected branch in guard, array projection,
  member projection, load, index-selection PHI, and outer owner guard order.
- 2026-10-19: Boolean runtime-indexed record-member conditions now have group-slot bounds-failure coverage for both
  outer branch outcomes. Invalid slots trap before array or member projection, Boolean load, index selection, or outer
  owner indexing; LLVM emission, object emission, and executable construction remain valid.
- 2026-10-19: Dependent Boolean record-member conditions now have semantic and production coverage.
  `groups[indices[slot] as UInt64].enabled` preserves slot guard/load, widening, derived group guard, member projection
  and load, index-selection PHI, and outer owner guard order exactly once per selected branch.
- 2026-10-19: Dependent Boolean record-member conditions now have derived-group bounds-failure coverage for both outer
  branch outcomes. Invalid stored group indexes trap after slot projection, load, and widening but before Boolean
  member projection, index selection, or outer owner indexing; object and executable production remain valid.
- 2026-10-19: Dependent Boolean record-member conditions now have source-slot bounds-failure coverage for both outer
  branch outcomes. Invalid slots trap before the `indices` projection, load, widening, derived group access, Boolean
  member access, index selection, or outer owner indexing, completing the dependent condition failure matrix.
- 2026-10-20: Unary `not` composition around Boolean runtime-indexed record-member conditions now has semantic and
  production coverage. Each selected branch preserves group guard, aggregate projection, member load, Boolean
  inversion, index-selection PHI, and outer owner guard order exactly once.
- 2026-10-20: Boolean `and` and `or` now emit short-circuit CFG and merge PHIs. Runtime-indexed member-path `and`
  coverage verifies RHS bounds checks and loads occur only when the left operand is true, while false-left calls with
  invalid RHS indexes complete without trapping on both outer owner branches. Conditional RHS ownership transfers
  are rejected when the evaluated and skipped path states differ.
- 2026-10-20: Runtime-indexed member-path `or` now has production short-circuit coverage. True-left calls with invalid
  RHS indexes complete without trapping on both outer owner branches; false-left calls preserve RHS bounds-check,
  projection, load, true-value PHI, index-selection PHI, and outer owner guard order.
- 2026-10-20: Nested `or` and `and` now have runtime-indexed member-path production coverage. Invalid deepest indexes
  remain unreachable through either the outer true path or inner false path on both owner branches. Evaluated paths
  verify that the inner merge is the outer PHI predecessor before index selection and outer owner guarding.
- 2026-10-20: Nested `and` and `or` now have symmetric runtime-indexed member-path production coverage. Invalid
  deepest indexes remain unreachable through either the outer false path or inner true path on both owner branches.
  Evaluated paths verify reversed PHI constants and inner-merge predecessors before outer owner selection.
- 2026-10-20: Left-nested `and` within `or` now has runtime-indexed member-path production coverage. The outer branch
  consumes the inner merge value and names that merge as its skipped-path PHI predecessor. Composite true paths skip
  invalid member indexes on both owner branches; false paths preserve member evaluation before owner selection.
- 2026-10-20: Left-nested `or` within `and` now has symmetric runtime-indexed member-path production coverage. The
  outer branch consumes the inner merge value and names that merge as its false-path PHI predecessor. Composite false
  paths skip invalid member indexes on both owner branches; true paths preserve member evaluation before selection.
- 2026-10-20: Boolean `and` now has two-runtime-indexed-member-path production coverage. Each owner branch emits one
  first-slot guard/load before the short-circuit branch and one conditional second-slot guard/load. A false first
  member suppresses an invalid second index; evaluated paths merge before index selection and owner guarding.
- 2026-10-20: Boolean `or` now has symmetric two-runtime-indexed-member-path production coverage. Each owner branch
  emits one first-slot guard/load before the short-circuit branch and one conditional second-slot guard/load. A true
  first member suppresses an invalid second index; evaluated paths merge before index selection and owner guarding.
- 2026-10-20: Nested `first or (second and third)` now has three-runtime-indexed-member-path production coverage.
  Outer true paths suppress invalid second and third indexes, inner false paths suppress invalid third indexes, and
  evaluated paths preserve inner-and to outer-or PHI ordering before index selection and owner guarding.
- 2026-10-20: Symmetric `first and (second or third)` now has three-runtime-indexed-member-path production coverage.
  Outer false paths suppress invalid second and third indexes, inner true paths suppress invalid third indexes, and
  evaluated paths preserve inner-or to outer-and PHI ordering before index selection and owner guarding.
- 2026-10-20: Left-nested `(first and second) or third` now has three-runtime-indexed-member-path production coverage.
  False first members suppress invalid second indexes, true inner results suppress invalid third indexes, and the
  outer true-value PHI names the inner-and merge before index selection and owner guarding.
- 2026-10-20: Symmetric left-nested `(first or second) and third` now has three-runtime-indexed-member-path production
  coverage. True first members suppress invalid second indexes, false inner results suppress invalid third indexes,
  and the outer false-value PHI names the inner-or merge before index selection and owner guarding.
- 2026-10-20: Balanced `(first and second) or (third and fourth)` now has four-runtime-indexed-member-path production
  coverage. Both owner branches preserve sibling inner-and PHIs before the outer-or PHI, while short-circuit paths
  suppress invalid second, third, and fourth indexes.
- 2026-10-20: Symmetric balanced `(first or second) and (third or fourth)` now has four-runtime-indexed-member-path
  production coverage. Both owner branches preserve sibling inner-or PHIs before the outer-and PHI, while
  short-circuit paths suppress invalid second, third, and fourth indexes.
- 2026-10-20: Short-circuit `and` now composes with dependent runtime-indexed Boolean member paths. False gates
  suppress invalid source slots on both owner branches; evaluated paths preserve source-slot load, widening,
  derived-group access, member load, false-value PHI, index selection, and owner guarding.
- 2026-10-20: Short-circuit `or` now composes with dependent runtime-indexed Boolean member paths. True gates
  suppress invalid source slots on both owner branches; evaluated paths preserve source-slot load, widening,
  derived-group access, member load, true-value PHI, index selection, and owner guarding.
- 2026-10-21: Short-circuit `and` now supports two distinct dependent runtime-indexed Boolean member paths. False
  first members suppress invalid second source slots on both owner branches; evaluated paths preserve both dependent
  chains, false-value PHI selection, and owner guarding.
- 2026-10-21: Short-circuit `or` now symmetrically supports two distinct dependent runtime-indexed Boolean member
  paths. True first members suppress invalid second source slots on both owner branches; evaluated paths preserve
  both dependent chains, true-value PHI selection, and owner guarding.
- 2026-10-21: Nested `first or (second and third)` now supports three dependent runtime-indexed Boolean member paths.
  Outer true paths suppress invalid second and third source slots, inner false paths suppress invalid third source
  slots, and evaluated paths preserve both nested PHIs before index selection and owner guarding.
- 2026-10-21: Symmetric `first and (second or third)` now supports three dependent runtime-indexed Boolean member
  paths. Outer false paths suppress invalid second and third source slots, inner true paths suppress invalid third
  source slots, and evaluated paths preserve both reversed nested PHIs before index selection and owner guarding.
- 2026-10-21: Left-nested `(first and second) or third` now supports three dependent runtime-indexed Boolean member
  paths. False first members suppress invalid second source slots, true inner results suppress invalid third source
  slots, and both owner branches use the inner merge as the outer true-value PHI predecessor.
- 2026-10-21: Symmetric left-nested `(first or second) and third` now supports three dependent runtime-indexed Boolean
  member paths. True first members suppress invalid second source slots, false inner results suppress invalid third
  source slots, and both owners use the inner merge as the outer false-value PHI predecessor.
- 2026-10-21: Balanced `(first and second) or (third and fourth)` now supports four dependent runtime-indexed Boolean
  member paths. Both owners preserve sibling inner false-value PHIs before the outer true-value PHI, while
  short-circuit paths suppress invalid second, third, and fourth source slots.
- 2026-10-22: Symmetric balanced `(first or second) and (third or fourth)` now supports four dependent runtime-indexed
  Boolean member paths. Both owners preserve sibling inner true-value PHIs before the outer false-value PHI, while
  short-circuit paths suppress invalid second, third, and fourth source slots.
- 2026-10-22: Distinct-owner runtime indexes now accept scalar integer fields projected from exact record constructor
  temporaries when every constructor operand is reusable. LLVM coverage pins temporary spill, field projection, load,
  bounds checks, owner selection, cleanup, object emission, linking, and execution; ordinary calls remain rejected.
- 2026-10-22: Distinct-owner runtime indexes now accept member-only paths through nested exact record constructor
  temporaries when every scalar leaf is reusable. LLVM coverage pins outer spill, nested projection, scalar load,
  bounds checks, owner selection, cleanup, and artifacts; hidden calls and temporary indexes remain rejected.
- 2026-10-22: Distinct-owner runtime indexes now accept nested inferred generic record constructor projections when
  one concrete layout matches reusable operands. LLVM coverage pins concrete generic layouts, nested SSA insertion
  and extraction, bounds checks, owner selection, cleanup, object emission, linking, and execution.
- 2026-10-22: Generic record instantiation collection now tracks parameters and typed local bindings in statement
  order, including constructors nested in runtime-indexed `for` iterables. The production fixture registers
  `IndexEnvelope<UInt64>` and `IndexValue<UInt64>` directly from its typed local index with no marker signature.
- 2026-10-23: Generic record instantiation collection now tracks unannotated aliases inferred from concrete record
  members and indexed sequence elements. Coverage includes plain fields, substituted generic-record fields, and a
  production runtime-index fixture whose generic constructors depend on `config.values[0]` with no alias annotation.
- 2026-10-23: Generic record instantiation collection now tracks unannotated aliases from fixed and generic function
  returns. Collector coverage pins distinct layouts for each path; production coverage chains an indexed projection,
  a fixed call, and a specialized generic call before nested generic construction.
- 2026-10-23: Generic record instantiation collection now tracks unannotated aliases from ternary expressions whose
  result branches have the same exact source type. Collector coverage rejects incompatible branches; production
  coverage carries a fixed-call result through a ternary PHI before generic calls and nested generic construction.
- 2026-10-23: Generic record instantiation collection now tracks unannotated aliases returned by source methods after
  unique receiver and argument matching. Collector coverage includes ordinary extension methods, generic receiver
  substitution, and rejection of an exact receiver paired with an incompatible explicit argument.
- 2026-10-23: Unannotated ordinary method-call aliases now participate in generic function specialization discovery.
  Exact receiver, arity, and argument matching remains mandatory; production coverage emits the method call, ternary
  PHI, `identity<UInt64>`, nested generic constructors, runtime-index guards, cleanup, objects, and executables.
- 2026-10-23: Unannotated generic method and generic-receiver results now participate in statement-ordered source
  inference. A unique source-compatible specialization supplies the return type; ambiguity remains fail-closed.
  Production coverage emits both specialized method forms before generic function and record construction.
- 2026-10-23: Generic specialization collection now preserves statement-ordered inferred aliases in copied nested
  control-flow environments. An `if`-local generic method result drives generic receiver construction, a second
  specialized method, `identity<UInt64>`, nested generic record layout, linking, and successful execution.
- 2026-10-24: Scoped generic discovery now assigns iterable element source types to `for` bindings and declared
  variant payload types to switch-case bindings. Production fixtures compile, link, and run generic method, generic
  function, and nested generic-record chains rooted in those local bindings.
- 2026-10-24: Generic record layout discovery now carries iterable element types into loop-local environments.
  Annotation-free generic method results feed nested generic constructors in loop and switch fixtures through LLVM,
  object, executable, and runtime production paths.
- 2026-10-24: Iterable-family coverage now includes an executed `DynamicArray<UInt64>` generic chain and a compiled,
  linked `View<UInt32>` generic chain. Runtime view invocation is not covered while the source language lacks a view
  construction or conversion path.
- 2026-10-24: Annotation-free generic loop coverage now includes function-returned and method-returned dynamic arrays
  and views. Dynamic-array forwarding resolves one proven cleanup owner and executes both element-type paths; view
  forwarding emits both descriptor calls and both concrete generic specialization families.
- 2026-10-24: Unannotated generic calls now infer their source result from a unique argument-compatible concrete
  specialization before LLVM type inference. Computed dynamic-array and view loop fixtures use one `identity<T>`
  source declaration and emit distinct `UInt64` and `UInt32` calls in the same module.
- 2026-10-24: Unannotated `let` initializers now reject multiple source-compatible generic specializations with the
  concrete candidate symbols. Enclosing function result types no longer resolve local source ambiguity implicitly;
  annotated locals retain explicit contextual selection.
- 2026-10-24: Expected-type-independent generic ambiguity diagnostics now cover unannotated `let` and `var`
  initializers for free-function and method calls. Diagnostics list the concrete matching symbols; explicit local
  annotations continue through contextual specialization selection.
- 2026-10-24: Generic ambiguity checks now traverse nested unannotated initializer expressions. Resolver coverage
  pins outer-call arguments and ternary arms, while statement-emitter coverage proves an ambiguous nested argument is
  reported before the unresolved outer call.
- 2026-10-24: Unannotated `for` iterable expressions now receive the same recursive generic ambiguity diagnostic before
  sequence classification. Function-emitter coverage pins direct unit-body iteration, nested value-body arguments, and
  iteration nested inside `while`, preventing unrelated fixed-array fallback diagnostics.
- 2026-10-24: Standalone call statements now apply recursive expected-type-independent generic ambiguity checks before
  lowering a discarded result. Statement-emitter coverage pins direct free-function calls, nested ambiguous arguments,
  and ambiguous methods with concrete candidate-symbol diagnostics.
- 2026-10-24: Switch-subject lowering now applies recursive generic ambiguity checks before subject-type inference.
  Function-emitter coverage pins final, unit, non-void-prefix, and nested-while switches. The remaining audited
  inference sites have explicit destination, return, Boolean-condition, receiver, or aggregate-path context.
- 2026-10-25: Generic discovery must retain candidates encountered in source-independent expressions for later
  ambiguity checks. Lowering-context coverage now pins one canonical specialization for repeated identical generic
  calls; source duplicate-name checks and symbol deduplication prevent speculative duplicate candidates.
- 2026-10-25: Generic method discovery now pins the same deduplication invariant as generic functions. Repeated calls
  on `Box<UInt64>.value_copy` produce one canonical method specialization, including when one result is discarded.
- 2026-10-25: Generic method dispatch now has same-module production coverage for `Box<UInt32>` and `Box<UInt64>`.
  LLVM IR contains one definition and the correctly typed call for each specialization; object and executable paths run.
- 2026-10-25: Method-level generic dispatch now has same-module coverage for `UInt32.select<UInt32>` and
  `UInt32.select<UInt64>`. Each specialization has one canonical definition and a call with its concrete LLVM type.
- 2026-10-25: Combined generic receiver and method substitutions now have crossed production coverage. Canonical
  symbols retain method-parameter then receiver-parameter ordering, with matching LLVM signatures and calls.
- 2026-10-25: Inferred function and method type arguments now enforce declared `where` requirements at call analysis.
  Matching concrete or generic `implements` declarations admit specialization; missing implementations produce one
  source-line diagnostic before lowering, while prior argument conflicts do not produce duplicate constraint errors.
- 2026-10-25: Ordinary interface implementations now require a declared interface, exact interface generic arity, and
  a complete method contract. Generic substitutions and renamed method type parameters are supported; missing, extra,
  parameter-incompatible, return-incompatible, and constraint-incompatible methods have semantic regressions.
  Compiler marker interfaces remain exempt while implementation blocks require at least one parsed method.
- 2026-10-25: Bodyless interface declarations now match the tour and `interface_body_opt` grammar. Parser coverage pins
  consecutive marker declarations, visibility, generic parameters, and following top-level declarations; semantic
  coverage pins a declared `Transferable` marker used by an implemented concrete type and a constrained generic call.
- 2026-10-25: Constrained generic function calls now cross the production CLI boundary. A conforming implementation
  emits and executes its concrete specialization, while missing and return-incompatible implementations stop during
  semantic analysis before LLVM definitions are emitted.
- 2026-10-25: Parameterized `where` requirements now cross the production CLI boundary. Generic receiver substitution
  proves `Box<UInt32>: Contains<UInt32>` and emits the concrete `preserve` specialization; `Contains<UInt64>` and an
  implementation return-type mismatch are rejected before LLVM emission.
- 2026-10-25: Constrained generic methods now cross the production CLI boundary. `Ordered for Value` admits the
  concrete `UInt32.choose<Value>` specialization and runtime path; a missing implementation stops during semantic
  analysis before LLVM definitions are emitted.
- 2026-10-26: Multiple requirements on one generic parameter now cross the production CLI boundary.
  `Ordered + Identified` admits a concrete specialization only when both implementations exist; a partial
  implementation set reports the single missing requirement before LLVM emission.
- 2026-10-26: Constraints on separate generic parameters now cross the production CLI boundary. A concrete
  `select_left<Left, Right>` specialization emits and runs when `A: Ordered` and `B: Identified`; a missing
  implementation for `B` reports only that failed requirement before LLVM emission.
- 2026-10-26: Generic interface methods with their own `where` clauses now cross the production CLI boundary.
  A conforming implementation may alpha-rename the method type parameter and emits the concrete receiver-call
  specialization; a missing constraint implementation reports the implementation parameter name before LLVM emission.
- 2026-10-26: Generic implementation receivers now compose with constrained interface methods through production CLI
  lowering. One `Mapper<T> for Box<T>` implementation emits distinct `UInt32` and `UInt64` receiver specializations,
  while a missing method-argument constraint implementation remains a semantic error with no LLVM definitions.
- 2026-10-26: Receiver substitutions now flow into parameterized method constraints through the production CLI.
  `V: Contains<T>` accepts `Box<UInt32>` for a `Holder<UInt32>` receiver, while `Box<UInt64>` reports the substituted
  `Contains<UInt32>` requirement and emits no LLVM definitions.
- 2026-10-26: Generic implementation conformance preserves receiver-dependent method constraints through the
  production CLI. Hard-coding `V: Contains<UInt64>` where the interface requires `V: Contains<T>` reports an
  implementation-signature mismatch before any LLVM definition, without requiring a method call.
- 2026-10-26: Unannotated results from constrained generic interface implementations now propagate through the
  production CLI. An inferred `Box<UInt32>` method result selects a later constrained generic function specialization,
  retains its field type, emits both calls, links, and runs successfully.
- 2026-10-26: `where` requirements now receive declaration-time interface resolution and generic-arity validation
  across interface methods, functions, implementation methods, extension methods, and foreign exports. Compiler-known
  marker interfaces remain zero-arity; unknown interface-method requirements fail before LLVM definitions are emitted.
- 2026-10-26: `where` constraint subjects now resolve against their declaration's generic scope. Interface methods can
  constrain enclosing interface parameters, and receiver methods can constrain receiver-pattern parameters; an
  undeclared subject fails semantic analysis before LLVM definitions are emitted.
- 2026-10-26: Type references nested inside `where` requirement arguments now receive recursive declaration-time
  resolution. Known scoped, built-in, source-declared, imported, receiver, and integer type-level references pass;
  unknown nested references fail semantic analysis before LLVM definitions are emitted.
- 2026-10-26: Resolved nested `where` requirement types now receive generic-arity validation from built-in and source
  declaration metadata. Non-generic references reject type arguments, and malformed constructors fail before LLVM
  definitions are emitted; imported constructor arity awaits import metadata.
- 2026-10-26: Nested `where` requirement arguments now preserve the distinct roles in `Array<T, N>`. The element slot
  requires a type, the size slot requires an integer literal, and other generic constructors reject integer literals
  in type slots before LLVM definitions are emitted.
- 2026-10-27: Method generic declarations now reject names already bound by their enclosing generic interface or
  receiver pattern. Interface, implementation, and extension methods fail at declaration analysis before LLVM
  definitions are emitted; free functions retain their independent generic scope.
- 2026-10-27: Callable signatures now validate known generic constructor arity and fixed-array argument roles before
  callable analysis. Coverage spans functions, interface and receiver methods, and foreign imports; malformed
  signatures stop before LLVM definitions. Source declarations override matching built-in spellings, while unknown and
  imported nominal arity awaits module metadata.
- 2026-10-27: Record field and choice payload declarations now validate known generic constructor arity and fixed-array
  argument roles before aggregate metadata collection. Aggregate generic scopes support nested and recursive member
  types, while malformed declarations block LLVM definitions.
- 2026-10-27: Type-alias targets and top-level constant annotations now validate known generic constructor arity and
  fixed-array argument roles during declaration analysis. Malformed declarations report their alias or constant
  context and block LLVM definitions before lowering.
- 2026-10-27: Explicit local `let` and `var` annotations now validate known generic constructor arity and fixed-array
  argument roles before initializer analysis. Callable and receiver generic scopes remain available in nested statement
  blocks, and malformed annotations block LLVM definitions.
- 2026-10-27: `implements` interface arguments and receiver types plus `extend` receiver types now validate known
  constructor arity and fixed-array argument roles before method analysis. Invalid implementation heads do not proceed
  into interface conformance, and production diagnostics block LLVM definitions.
- 2026-10-27: Cast target types now validate known constructor arity and fixed-array argument roles through the normal
  recursive expression walk. Function, method, and receiver generic scopes remain available; invalid `This` use and
  malformed cast targets block LLVM definitions.
- 2026-10-27: Unresolved local nominal type references now fail semantic analysis in every type position covered by
  shared declaration validation. Named import bindings remain resolvable without local declarations, and imported
  constructor arity remains deferred until package metadata is available. Production diagnostics block LLVM output.
- 2026-10-28: Imported type constructor arity can now be supplied as typed semantic metadata and propagated through
  compile-pipeline options. Metadata matches the import's source package and exported name, including locally aliased
  bindings; malformed imported applications stop before LLVM output. Imports without metadata retain deferred arity.
- 2026-10-28: Parsed modules can now produce typed package interfaces containing only public type declarations, with
  explicit alias, record, choice, or interface kind and generic arity. Named imports consume matching package
  interfaces into semantic metadata through original package and declaration identity; storage and discovery remain
  separate future work.
- 2026-10-28: Compile-pipeline callers can now provide available typed package interfaces directly. The semantic stage
  resolves matching named imports automatically, validates imported generic arity, and retains explicit semantic
  metadata as the deterministic override for a matching source declaration. No package search behavior was added.
- 2026-10-28: Typed package interfaces now serialize to a canonical version-1 text artifact and parse back into the
  same typed representation. The parser reports unsupported versions, malformed declarations, unknown kinds, invalid
  arities, and duplicate exported names before any interface reaches semantic import resolution.
- 2026-10-28: `orisonc` production compile commands now accept repeatable leading `--package-interface <file>`
  arguments. Explicit artifacts are read and parsed before source compilation, and unreadable or malformed files fail
  with path-qualified diagnostics. No implicit package discovery or search path was introduced.
- 2026-10-28: `orisonc --emit-package-interface <source> -o <output>` now validates a source module and writes its
  canonical public type interface. The emitted artifact can immediately supply imported generic arity to another
  compiler invocation, completing the explicit producer-consumer path without package discovery.
- 2026-10-28: Package-interface version 1 now records generic parameter names, alias targets, public record fields,
  choice variants and payloads, and public free-function signatures. Field, variant, payload, and parameter ordering is
  preserved where it affects construction, tags, or calls; private fields and non-public functions are excluded.
- 2026-10-28: Imported version-1 aggregate metadata now participates in semantic analysis through the import's local
  alias. Public generic record fields resolve with substituted types, private fields remain inaccessible, and imported
  choice constructors and exhaustive payload patterns use the existing choice analysis. Imported record constructors
  fail explicitly until an artifact can prove the complete constructor shape. No source syntax changed.
- 2026-10-29: Imported public free-function metadata now participates in semantic analysis through the import's local
  alias. Calls receive generic return inference, arity and argument checks, constraint enforcement, and async/unsafe
  classification. Dependent signature types honor explicit aliases imported from the same package, while source
  package and exported function identity remain available for future lowering. No source syntax changed.
- 2026-10-29: Non-generic imported public functions now cross the LLVM emission boundary. Semantic function and call
  summaries preserve source package, exported declaration, and local alias identity; lowering emits a fixed external
  declaration and calls its exported symbol. Imported generic calls report an explicit unsupported-lowering diagnostic.
  Package-qualified symbol naming, generic specialization, and dependency-object linking remain open. No source syntax
  changed.
- 2026-10-29: Fixed imported public functions now cross the separate-object execution boundary. A producer interface
  supplies the checked signature, producer and consumer compile independently, the host linker accepts both in-memory
  objects, and the consumer executes the producer function through its local alias. Automatic dependency discovery,
  package-qualified symbol naming, and imported generic specialization remain open. No source syntax changed.
- 2026-10-29: Public top-level Orison functions now emit deterministic package-qualified LLVM symbols. Two producer
  packages can export the same function name, compile independently, link with one consumer, and execute through
  distinct local aliases. `main` and C ABI symbols remain unchanged; package-visible functions, methods, and imported
  generic specialization remain open. No source syntax changed.
- 2026-10-29: Non-generic implementation and extension methods now use deterministic LLVM symbols of the form
  `__orison_method.<package>.<receiver>.<method>`. Two packages can define the same method on the same receiver, compile
  separately, link with one consumer, and execute distinct behavior. Generic method specializations remain unchanged.
  A same-named record in two packages exposed a separate package-neutral owned-cleanup symbol collision for follow-up.
- 2026-11-01: Generated owned-cleanup definitions and calls now use
  `__orison_owned_cleanup.<mangled-type>.<package>`. Semantic authorization and every cleanup planning path preserve the
  source package. Two packages defining `Counter` compile separately, link together, and run without cleanup-symbol
  collisions. Package-neutral naming remains limited to module-free lowering fixtures. No source syntax changed.
- 2026-11-01: Generic method specialization symbols now use
  `__orison_method.<package>.<receiver>.<method>__<specialization-types>`. Two packages emit the same receiver and
  specialization, link in one executable, and run distinct behavior without symbol collisions. Module-free lowering
  fixtures remain package-neutral. No source syntax changed.
- 2026-11-01: Imported generic scalar calls now reuse concrete inference and emit external declarations and calls using
  `__orison_fn.<source-package>.<source-declaration>__<specialization-types>`. A separately compiled producer with the
  matching specialization links and runs, while the consumer emits no duplicate definition. Producer specialization
  coordination and imported aggregate ABI lowering remain open. No source syntax changed.
- 2026-11-02: Imported generic scalar consumers now publish typed specialization requests containing source package,
  exported declaration, and ordered concrete type arguments. Producer compilation consumes and deduplicates those
  requests, emits the matching public specialization without a local seed call, and links and runs with the consumer.
  Request artifact serialization and dependency build orchestration remain open. No source syntax changed.
- 2026-11-02: Generic specialization requests now serialize through the deterministic version-1
  `orison-specialization-requests` artifact. The driver emits consumer requests, loads repeatable request artifacts,
  aggregates them into producer options, and compiles separately linked producer and consumer objects successfully.
  Automatic dependency graph scheduling and object selection remain open. No source syntax changed.
- 2026-11-02: `orisonc --build-plan` now consumes an explicit version-1 package-to-source map, resolves paths relative
  to the plan, selects the entry package's reachable imports, builds typed interfaces, iterates specialization requests
  to a stable set, and links only reachable objects. Generic producer-consumer execution and exclusion of an unrelated
  second entry point are pinned through the driver. No source syntax changed.
- 2026-11-02: Version-1 build plans now accept explicit prebuilt package-interface/object pairs with declared package
  dependencies and host libraries. Reachable prebuilt interfaces participate in semantic analysis, while their object
  images link without source recompilation. A precompiled generic producer and source consumer now link and execute
  through one build plan. No source syntax changed.
- 2026-11-02: Build plans now support an explicit cache directory. SHA-256 keys cover source bytes, canonical reachable
  interfaces, the production compiler profile, and package-targeted generic specialization requests. Cached objects
  restore discovered requests and link libraries, unchanged rebuilds preserve entry timestamps, and source changes
  produce new entries. No source syntax changed.
- 2026-11-02: LLVM lowering now consumes imported record and choice declarations reconstructed from package interfaces.
  Fixed cross-package functions pass and return both aggregate kinds through separately compiled objects, and imported
  generic functions can request, emit, link, and execute record specializations. No source syntax changed.
- 2026-11-02: Imported type metadata now preserves local aliases, and imported generic specialization requests
  canonicalize aliases from the function's source package to producer declaration names. A consumer using
  `ExternalPair` now declares and requests `choose__Pair`, then links and executes the producer specialization. No
  source syntax changed.
- 2026-11-02: Generic specialization request artifacts use version 1 and pair lowering types with recursive
  package-qualified identities. A consumer and generic producer import `external.shared.Payload` under different aliases,
  emit one `external_shared_Payload` specialization symbol, link with the shared type producer, and execute. No source
  syntax changed.
- 2026-11-03: Generic specialization requests now identify concrete types declared by the consumer package. Build-plan
  producer lowering materializes the requested public record from the consumer package interface under a reserved
  internal name, while producer source analysis remains import-limited. The separately compiled objects link and run;
  no package cycle or source syntax was added.
- 2026-11-03: Specialization-only aggregate materialization now recursively closes over same-package public record
  fields and choice payloads. A consumer-owned `Payload` record containing a `State` choice carrying a `Detail` record
  passes through an external generic specialization, links, and preserves its runtime value. No source syntax changed.
- 2026-11-03: Package-interface format version 1 pairs public record-field and choice-payload types with recursive
  package-qualified identities. A consumer-owned choice carries an aliased record from a third package through an
  external generic specialization; producer lowering follows explicit interfaces, links, and preserves the value at
  runtime. No source syntax changed.
- 2026-11-03: All compiler-owned pre-release artifact formats are normalized to version 1. Package-interface alias
  records now preserve canonical target identities, imported aliases project resolved aggregate layouts, and
  specialization-only materialization expands cycle-safe alias chains. A three-package generic executable carries a
  choice layout containing an alias-backed record payload. No source syntax changed.
- 2026-11-03: LLVM lowering now resolves local type aliases cycle-safely for function signatures, aggregate members,
  choice payloads, casts, and expression types. A producer accepts and returns a local record alias while a separately
  compiled consumer imports that type under another name; the build-plan executable links and preserves the value.
  No source syntax changed.
- 2026-11-03: Semantic choice-shape queries now expand cycle-safe local alias chains for variant membership, payload
  bindings, and exhaustiveness. Separate producer and consumer objects pass a payload-bearing choice through two local
  aliases and a renamed import, then link and preserve the payload at runtime. No source syntax changed.
- 2026-11-04: Imported alias metadata now carries cycle-safe scalar and finite-composite lowering targets. Renamed aliases of
  `UInt32`, concrete `Maybe<UInt32>`, and `Array<UInt32, 2>` cross separately compiled function ABI boundaries, link,
  and execute. Alias-aware indexing and other semantic operation queries remain follow-up work. No source syntax changed.
- 2026-11-04: Index validation, element inference, and LLVM expression emission now expand cycle-safe local and imported
  alias chains. A renamed imported `Array<UInt32, 2>` is indexed in the consumer after a separate-object round trip,
  links, and preserves both elements at runtime. Other type-directed operations remain follow-up work. No syntax changed.
- 2026-11-04: Ordinary and null-safe member lookup now expand cycle-safe local and imported aliases before record and
  `Maybe` inspection. Nested imported alias targets use consumer-local import names, and separate producer/consumer
  objects execute direct record projection and `Maybe<Record>` null-safe projection. LLVM parse diagnostics now include
  the rejected generated line. Assignability remains nominal, and no syntax changed.
- 2026-11-04: Alias-typed expected contexts now select resolved record and choice constructor layouts. Local record and
  nested `Maybe<Record>` aliases construct directly, and a renamed imported `Maybe<UInt32>` alias constructs and crosses
  a separate-object ABI. Existing underlying values remain nominally incompatible without explicit conversion. No
  syntax changed.
- 2026-11-04: Ordinary and null-safe method calls now resolve cycle-safe receiver aliases before semantic selection and
  LLVM call emission. Local record aliases call methods owned by the concrete record, while a renamed imported scalar
  alias selects a local concrete extension through a separate-object build plan. Assignment remains nominal. No syntax
  changed.
- 2026-11-10: Scalar unary, arithmetic, comparison, logical, bitwise, and shift operations now expand cycle-safe local
  and imported aliases for semantic inference and LLVM lowering. Integer results retain their source alias through
  unannotated bindings, while comparison and logical results remain `Bool`. A separate-object executable covers
  imported `UInt32`, `Int32`, and `Bool` aliases. No syntax changed.
- 2026-11-10: `if`, `guard`, `while`, and trailing `repeat while` conditions now require a cycle-safe alias resolution
  to `Bool`. Scalar switch value patterns and Boolean exhaustiveness also resolve local and imported aliases, including
  alias-typed integer literal casts. Separate producer and consumer objects execute all condition forms and Bool/integer
  switches, while negative fixtures preserve source alias names in diagnostics. No syntax changed.
- 2026-11-10: Unsafe `Address`, `Pointer<T>`, pointee, integer-offset, and raw/volatile write checks now expand local and
  imported aliases cycle-safely. LLVM lowering resolves aliased pointer and pointee representations for address
  conversion, GEP, load, and store emission. A separate-object executable exercises all current low-level intrinsics;
  negative coverage rejects mismatched writes, and existing nominal alias compatibility remains unchanged. No syntax changed.
- 2026-11-10: C foreign signatures now resolve local and imported type aliases before LLVM ABI mapping and adapter
  validation. The foreign-call-only string-literal conversion recognizes alias chains ending at `Pointer<Byte>` and
  continues to reject aliases to other pointer element types. Imported alias execution covers fixed `printf` and
  `strcmp` declarations without changing ordinary nominal compatibility or language syntax.
- 2026-11-11: Constant initializer validation now resolves local and imported aliases for integer, address, Boolean,
  floating-point, text, fixed-array, record, and choice construction contexts. Alias-preserving compile-time operators
  retain the alias, while an underlying typed constant still requires explicit conversion before entering a distinct
  alias. This is frontend validation only; module-constant LLVM emission remains pending. No syntax changed.
- 2026-11-11: LLVM lowering now substitutes local primitive module constants directly into function IR. Cycle-safe
  dependency evaluation covers integer, address, Boolean, and floating literals plus scalar references and supported
  compile-time unary, arithmetic, bitwise, and shift expressions. Constants add no runtime global storage. Aggregate
  constants, imported constants, comparisons, and semantic address arithmetic remain open. No syntax changed.
- 2026-11-11: Address-typed constants now accept the documented `Address + integer` expression shape. Validation
  preserves aliased address bases, rejects non-integer offsets, and lowering emits a storage-free LLVM constant `add`.
  General runtime address arithmetic and additional address operators remain outside this rule. No syntax changed.
- 2026-11-11: Primitive module constants now evaluate to final scalar literals before LLVM emission. Integer and
  floating arithmetic, comparisons, logical and unary operations, integer casts, and ternary selection compose across
  forward references; `Float32` uses 32-bit rounding. Generated function IR contains no primitive constant-expression
  instructions or global storage. Aggregate and imported constants remain open. No syntax changed.
- 2026-11-11: Fixed-array module constants now lower recursively into immutable LLVM aggregate literals. Supported
  scalar constant expressions, whole-array references, nested arrays, function returns, and constant indexing emit
  without runtime global storage. Record, choice, and imported constants remain open. No syntax changed.
- 2026-11-11: Record module constants now lower recursively into immutable LLVM named-struct literals. Ordinary,
  aliased, nested, and concrete generic records compose with supported primitive and fixed-array constant fields, and
  fixed arrays may contain records. Whole-record references, returns, and field projections emit without runtime
  globals. Choice and imported constants remain open. No syntax changed.
- 2026-11-12: Choice module constants now lower into immutable tag or direct `{ tag, payload }` LLVM literals.
  Payload-free, single-payload, multi-payload, aliased, and concrete generic choices recursively compose with supported
  constant values and arrays when every variant uses the direct payload ABI. Erased byte-array payload storage and
  imported constants remain open. No syntax changed.
- 2026-11-12: Built-in `Maybe<T>` choice metadata now participates in constant validation, switch-pattern typing, and
  exhaustiveness without a source redeclaration. `Some(value)` and `Empty` module constants lower into immutable
  `{ i1, payload }` LLVM literals and recursively compose with aliases, records, and fixed arrays without runtime
  globals. No syntax changed.
- 2026-11-12: Choice module constants with distinct variant payload types now lower into immutable erased byte-array
  payloads. Encoding follows target byte order and ABI field offsets, preserves aggregate padding as zero, and
  zero-fills unused trailing storage. Scalar and padded-record payloads round-trip through ordinary switch lowering
  without runtime globals. Imported constants remain open. No syntax changed.
- 2026-11-12: Public constants now cross package boundaries through version-1 package interfaces. Interfaces preserve
  backend-neutral type and initializer metadata, expand producer-private constant dependencies, and localize imported
  constructor names. Consumers reuse semantic validation and constant lowering, producing storage-free IR without a
  producer runtime global. Serialized `.opi` compile, link, and execution coverage passes. No syntax changed.
- 2026-11-13: Protected generic constructor expressions now retain type arguments in the AST and package interfaces.
  A root `Pointer<T>(Address)` initializer for a `Pointer<T>` constant validates its explicit element type and lowers
  to a storage-free LLVM `inttoptr` expression. Pointer returns and `address_of` field paths cover the tour's MMIO
  register-block pattern. Nested pointer construction in other constant aggregates remains rejected. No syntax changed.
- 2026-11-13: Imported pointer constants now have real version-1 `.opi` producer/consumer coverage. The consumer renames
  the imported register-block type and pointer constant, then lowers pointer return and volatile field access without a
  runtime global. LLVM IR and object emission pass. No syntax changed.
- 2026-11-13: `address_of(value)` now retains `Pointer<ValueType>` in lowering source-type queries. This lets local and
  imported register-block `volatile_write(address_of(field), literal)` calls infer the field type, emit volatile stores,
  and pass object emission. Existing semantic write-type compatibility remains enforced. No syntax changed.
- 2026-11-13: Ordinary aggregate field addresses now have end-to-end raw-memory coverage. A stack-backed record passes
  `address_of(field)` directly to `raw_write` and `raw_read`; lowering emits the field GEP, typed store, and typed load,
  while the CLI compile-link-run path returns success. No syntax changed.
- 2026-11-13: Runtime-indexed nested aggregate field addresses now have direct raw-memory coverage. A local record owns
  an array of records, and `address_of(log.entries[index].control)` lowers through the outer field, runtime index, and
  inner field GEPs before typed raw store/load. The CLI compile-link-run path passes. No syntax changed.
- 2026-11-13: Pointer-backed runtime-indexed nested aggregate fields now have direct raw-memory coverage. A
  `Pointer<Log>` base uses `address_of(log.entries[index].control)` for typed raw store/load, proving the GEP chain does
  not depend on stack-local aggregate ownership. The CLI compile-link-run path passes. No syntax changed.
- 2026-11-15: Fixed-arity C FFI lowering is signature-driven for ordinary imports. Renamed `strlen` and `memcmp`
  declarations generate LLVM signatures from their parsed Orison return and parameter types, emit matching calls,
  link against the host C runtime, and execute successfully. No symbol-specific IR or source varargs were added. The
  existing `printf` fixed-to-varargs compatibility adapter remains bounded target ABI policy. No syntax changed.
- 2026-11-15: Lowering now records deterministic interface dispatch metadata for non-generic interfaces implemented by
  concrete receiver types. Interface declaration order defines method slots, and each slot retains its concrete method
  symbol and lowered signature. No table globals, erased values, indirect calls, or syntax changes were introduced.
- 2026-11-15: The initial borrowed interface existential ABI is now explicit lowering metadata: `{ ptr, ptr }` stores
  concrete-storage and dispatch-table pointers. Each slot classifies shared or exclusive receiver access and derives a
  thunk signature by replacing only the concrete receiver with `ptr`. No LLVM bodies, globals, calls, or syntax changed.
- 2026-11-15: LLVM lowering now emits private immutable interface dispatch tables and receiver thunks for shared scalar
  and record implementations. Thunks load concrete values from erased storage, call the existing concrete method, and
  forward its result. Exclusive by-value receivers remain blocked. No existential construction or syntax changed.
- 2026-11-15: Lowering-only emitters now construct the borrowed `{ ptr, ptr }` interface pair from addressable storage
  and a known table, then extract it, load a validated method slot, and issue a typed indirect call. LLVM verifier
  coverage proves the complete internal composition. Production source integration remains gated: interface
  declarations are not ordinary value types in current semantic validation. No syntax changed.
- 2026-11-15: Interface dispatch now has production-source proof for an exclusive pointer-native receiver. An
  `implements` method on `Pointer<UInt32>` lowers its receiver to `ptr`; the generated thunk forwards the erased
  receiver directly without loading or copying the pointee. Exclusive by-value receiver tables remain suppressed.
  No syntax changed.
- 2026-11-15: Record-valued task lowering now has a checked-in compile-link-run example. A two-field record crosses the
  existing source-type-agnostic runtime ABI through compiler-owned typed result storage, then `await` restores both
  fields for ordinary expression lowering. Interface value semantics and source syntax remain unchanged.
- 2026-11-15: Record-valued thread lowering now has matching compile-link-run coverage. A `Transferable` two-field
  record crosses the existing runtime ABI through compiler-owned result storage, then `.join()` restores both fields
  for ordinary expression lowering. No source syntax or runtime ABI changed.
- 2026-11-15: Record-valued task and thread examples now capture an outer `UInt32`. Focused IR checks pin scalar
  environment storage, thunk-side capture loading, record construction, typed result storage, and synchronized typed
  loads; both compile-link-run paths preserve the expected field values. No source syntax or runtime ABI changed.
- 2026-11-16: Fixed-arity two-field choice payloads now have checked-in task and thread proof. Both paths pack two
  captured `UInt32` values into `{ i32, i32 }`, erase that aggregate into `{ i32, [8 x i8] }`, use 12-byte result
  storage, and reconstruct both switch bindings after synchronization. No source syntax or runtime ABI changed.
- 2026-11-16: Mixed-layout two-field choice payloads now have checked-in task and thread proof. Both paths pack captured
  `UInt32` and `Bool` values into `{ i32, i1 }`, preserve target padding through `[8 x i8]` payload erasure, and
  reconstruct both typed switch bindings. No source syntax or runtime ABI changed.
- 2026-11-16: Aggregate-plus-scalar choice payloads now have checked-in task and thread proof. Both paths pack
  `Array<UInt32, 2>` and `UInt32` into `{ [2 x i32], i32 }`, expand the choice to `{ i32, [12 x i8] }`, use 16-byte
  result storage, and reconstruct indexed array values plus the scalar marker. No source syntax or runtime ABI changed.
- 2026-11-16: Named-record-plus-scalar choice payloads now have checked-in task and thread proof. Both paths pack
  `Pair` and `UInt32` into `{ %record.Pair, i32 }`, retain `{ i32, [12 x i8] }` with 16-byte result storage, and
  reconstruct both record fields plus the scalar marker. No source syntax or runtime ABI changed.
- 2026-11-17: Concrete generic multi-payload choices now have checked-in task and thread proof. `Result<UInt32>`
  specializes two `T` payload fields to `{ i32, i32 }`, retains `{ i32, [8 x i8] }` with 12-byte result storage,
  reconstructs both bindings, and emits concrete `Result_UInt32_` implementation symbols. No syntax or ABI changed.
- 2026-11-17: Concrete generic named-record multi-payload choices now have checked-in task and thread proof.
  `Result<Pair>` specializes two `T` payload fields to `{ %record.Pair, %record.Pair }`, retains
  `{ i32, [16 x i8] }` with 20-byte result storage, reconstructs all four record fields, and emits concrete
  `Result_Pair_` implementation symbols. No syntax or ABI changed.
- 2026-11-17: Concrete generic fixed-array multi-payload choices now have checked-in task and thread proof.
  `Result<Array<UInt32, 2>>` specializes two `T` payload fields to `{ [2 x i32], [2 x i32] }`, retains
  `{ i32, [16 x i8] }` with 20-byte result storage, reconstructs all four indexed values, and emits concrete
  `Result_Array_UInt32__2__` implementation symbols. No syntax or ABI changed.
- 2026-11-17: Concrete generic nested-array multi-payload choices now have checked-in task and thread proof.
  `Result<Array<Array<UInt32, 2>, 2>>` specializes two `T` payload fields to
  `{ [2 x [2 x i32]], [2 x [2 x i32]] }`, retains `{ i32, [32 x i8] }` with 36-byte result storage, reconstructs
  all eight indexed values, and emits concrete `Result_Array_Array_UInt32__2___2__` implementation symbols. No
  syntax or ABI changed.
- 2026-11-17: Concrete generic record-array multi-payload choices now have checked-in task and thread proof.
  `Result<Array<Pair, 2>>` specializes two `T` payload fields to
  `{ [2 x %record.Pair], [2 x %record.Pair] }`, retains `{ i32, [32 x i8] }` with 36-byte result storage,
  reconstructs all eight record fields, and emits concrete `Result_Array_Pair__2__` implementation symbols. No
  syntax or ABI changed.
- 2026-11-17: Concrete generic record payloads containing fixed arrays now have checked-in task and thread proof.
  `Result<Batch>` specializes two `T` payload fields to `{ %record.Batch, %record.Batch }`, where `%record.Batch` is
  `{ [2 x i32], i32 }`; it uses `{ i32, [24 x i8] }` with 28-byte result storage, reconstructs both array fields and
  scalar fields, and emits concrete `Result_Batch_` implementation symbols. No syntax or ABI changed.
- 2026-11-17: Concrete generic record payloads containing fixed arrays of named records now have checked-in task and
  thread proof. `Result<Batch>` specializes two `T` payload fields to `{ %record.Batch, %record.Batch }`, where
  `%record.Batch` is `{ [2 x %record.Pair], i32 }`; it uses `{ i32, [40 x i8] }` with 44-byte result storage,
  reconstructs all nested record fields and scalar markers, and emits concrete `Result_Batch_` implementation symbols.
  No syntax or ABI changed.
- 2026-11-19: Composed task `await` ternaries now have compile-link-run coverage for both outcomes. The checked-in
  examples verify the selected value, branch-local synchronization, null/live handle joins, and automatic cleanup of
  the unselected task handle. No syntax or ABI changed.
- 2026-11-19: Direct task `await` in an `if` condition now has compile-link-run coverage for true and false results.
  The checked-in examples verify await, Boolean result load, consumed-handle destruction, branch selection, and final
  result merging. No syntax or ABI changed.
- 2026-11-19: Direct task `await` in a `guard` condition now has compile-link-run coverage for continuation and early
  return. The checked-in examples verify await, Boolean result load, consumed-handle destruction, guard branching, and
  both runtime outcomes. No syntax or ABI changed.
- 2026-11-20: Direct task `await` as a scalar `switch` subject now has compile-link-run coverage for matched and default
  outcomes. The checked-in examples verify await, scalar result load, consumed-handle destruction, switch dispatch,
  and final result merging. No syntax or ABI changed.
- 2026-11-20: Direct task `await` as a fixed-array index now has compile-link-run coverage for an in-bounds load.
  Prelude discovery infers unannotated array-literal locals so emitted runtime bounds checks receive their declaration.
  IR verifies await, handle destruction, bounds checking, indexed addressing, and element loading. No syntax changed.
- 2026-11-20: The out-of-bounds counterpart for direct task `await` as a fixed-array index now has compile-link-run
  coverage. IR verifies consumed-handle destruction before bounds dispatch; runtime execution deterministically exits
  with code `134` after the bounds abort. No syntax or ABI changed.
- 2026-11-20: Direct task `await` as a fixed-array assignment index now has compile-link-run coverage. IR verifies one
  await/result load, consumed-handle destruction, bounds checking, GEP, and element store; runtime execution verifies
  the selected element changed. No syntax or ABI changed.
- 2026-11-20: The out-of-bounds awaited fixed-array assignment counterpart now has compile-link-run coverage. IR keeps
  the target element store in the in-bounds block after task cleanup and bounds dispatch; index `2` against length `2`
  reaches the bounds abort with exit code `134`. No syntax or ABI changed.
- 2026-11-20: Direct task `await` as a `DynamicArray<UInt32>` read index now has compile-link-run coverage. IR verifies
  consumed-handle destruction, descriptor-length bounds checking, data addressing, element loading, and automatic
  DynamicArray deallocation before return. No syntax or ABI changed.
- 2026-11-20: The out-of-bounds awaited `DynamicArray<UInt32>` read-index counterpart now has compile-link-run coverage.
  IR verifies task cleanup before descriptor-length bounds dispatch and isolates element addressing/loading to the
  in-bounds block; runtime execution exits through the bounds abort with code `134`. No syntax or ABI changed.
- 2026-11-20: Direct task `await` as a `DynamicArray<UInt32>` assignment index now has compile-link-run coverage. IR
  verifies one awaited result, task cleanup, descriptor-length bounds checking, indexed storage, readback, and automatic
  DynamicArray deallocation before return. No syntax or ABI changed.
- 2026-11-21: The out-of-bounds awaited `DynamicArray<UInt32>` assignment counterpart now has compile-link-run coverage.
  IR verifies task cleanup before descriptor-length bounds dispatch and isolates the target store to the in-bounds
  block; runtime execution exits through the bounds abort with code `134`. No syntax or ABI changed.
- 2026-11-21: Direct task `await` as the read index of a `DynamicArray<UInt32>` record field now has compile-link-run
  coverage. Lowering projects the field before descriptor-length bounds checking, loads the selected scalar, destroys
  the consumed task handle, and automatically cleans the aggregate-owned array. No syntax or ABI changed.
- 2026-11-21: The out-of-bounds awaited `DynamicArray<UInt32>` record-field read counterpart now has compile-link-run
  coverage. Field projection and task cleanup precede descriptor-length bounds dispatch; runtime exits with code `134`
  before the isolated data projection, element address, and load block. No syntax or ABI changed.
- 2026-11-21: Direct task `await` as the read index of a nested `DynamicArray<UInt32>` record field now has compile-link-
  run coverage. IR verifies two record projections, task cleanup, descriptor bounds, scalar loading, and recursive
  outer-to-inner aggregate cleanup. No syntax or ABI changed.
- 2026-11-21: The out-of-bounds awaited nested `DynamicArray<UInt32>` record-field read counterpart now has compile-
  link-run coverage. Two projections and task cleanup precede descriptor bounds failure; runtime exits with code `134`
  before data projection, element addressing, or loading. No syntax or ABI changed.
- 2026-11-22: Direct task `await` as the assignment index of a `DynamicArray<UInt32>` record field now has compile-link-
  run coverage. IR verifies field projection, task cleanup, descriptor bounds, indexed storage, readback, and aggregate
  cleanup. No syntax or ABI changed.
- 2026-11-22: The out-of-bounds awaited `DynamicArray<UInt32>` record-field assignment counterpart now has compile-link-
  run coverage. Field projection and task cleanup precede descriptor bounds failure; runtime exits with code `134`
  before element addressing or storage. No syntax or ABI changed.
- 2026-11-22: Direct task `await` as the assignment index of a nested `DynamicArray<UInt32>` record field now has
  compile-link-run coverage. IR verifies recursive projection, task cleanup, descriptor bounds, indexed storage,
  readback, and outer-to-inner aggregate cleanup. No syntax or ABI changed.
- 2026-11-22: The out-of-bounds awaited nested `DynamicArray<UInt32>` record-field assignment counterpart now has
  compile-link-run coverage. Recursive projection and task cleanup precede descriptor bounds failure; runtime exits
  with code `134` before element addressing or storage. No syntax or ABI changed.
- 2026-11-22: Direct task `await` as a `DynamicArray<UInt32>.push()` value now has compile-link-run coverage. IR
  verifies task cleanup, zero-capacity growth, awaited scalar storage, descriptor update, readback, and automatic array
  cleanup. No syntax or ABI changed.
- 2026-11-22: DynamicArray append lowering now supports mutable record-field receivers. Direct task `await` as the
  appended `UInt32` has compile-link-run coverage for field projection, task cleanup, growth, descriptor writeback,
  readback, and enclosing-record cleanup. No syntax or ABI changed.
- 2026-11-22: Awaited DynamicArray append through nested mutable record fields now has compile-link-run coverage. IR
  verifies two receiver projections, task cleanup, growth, nested descriptor writeback, readback, and recursive
  outer-to-inner cleanup. No syntax or ABI changed.
- 2026-11-22: Aggregate-field DynamicArray append safety boundaries now have source-backed diagnostics coverage.
  Immutable record roots and transferred fields are rejected before append IR emission, preserving mutability and
  ownership checks after receiver generalization. No syntax or ABI changed.
- 2026-11-22: Awaited DynamicArray append through a fixed-array indexed record field now has compile-link-run coverage.
  IR verifies indexed projection, task cleanup, descriptor growth and writeback, scalar readback, and recursive
  enclosing-record cleanup. Aggregate-path read lowering now crosses fixed-array indices before DynamicArray reads. No
  syntax or ABI changed.
- 2026-11-22: Awaited DynamicArray append through a runtime-selected fixed-array record field now has compile-link-run
  coverage. IR verifies fixed-array bounds checks for append and readback, indexed descriptor writeback, task cleanup,
  and enclosing-record cleanup. Runtime-index semantic names are sanitized only when rendered as LLVM temporaries. No
  syntax or ABI changed.
- 2026-11-22: The out-of-bounds runtime-selected fixed-array record-field append counterpart now has compile-link-run
  coverage. Index `2` against length `2` exits with code `134` before task synchronization, DynamicArray growth,
  descriptor writeback, or readback. No syntax or ABI changed.
- 2026-11-22: Awaited DynamicArray append through two runtime-selected fixed-array record layers now has compile-link-
  run coverage. IR verifies row and column bounds checks, nested descriptor growth/writeback, repeated readback checks,
  task cleanup, and `Holder`-to-`Group`-to-`Bucket` aggregate cleanup. No syntax or ABI changed.
- 2026-11-22: The outer-dimension out-of-bounds nested append counterpart now has compile-link-run coverage. Row index
  `2` against length `2` exits with code `134` before `Group` projection, column bounds, task synchronization,
  DynamicArray growth, descriptor writeback, or readback. No syntax or ABI changed.
- 2026-11-22: The inner-dimension out-of-bounds nested append counterpart now has compile-link-run coverage. A valid
  row projection reaches column index `2`, which exits with code `134` before `Bucket` projection, task synchronization,
  DynamicArray growth, descriptor writeback, or readback. No syntax or ABI changed.
- 2026-11-22: Awaited owned-record append now has compile-link-run coverage. A typed `Payload` task result moves into
  grown `DynamicArray<Payload>` storage, supports field readback, and receives automatic initialized-element cleanup
  before descriptor deallocation. No syntax or ABI changed.
- 2026-11-22: Awaited nested-owned-record append now has compile-link-run coverage. A task-created
  `DynamicArray<UInt32>` moves inside a 24-byte `Payload` result into `DynamicArray<Payload>` storage; generated record
  cleanup releases the inner descriptor before outer storage deallocation. No syntax or ABI changed.
- 2026-11-23: Aggregate-path scalar reads now cross multiple DynamicArray descriptors. The awaited nested-owned-record
  fixture reads `payloads[0].values[0]` through independent outer and inner bounds checks, then retains recursive inner-
  before-outer cleanup. No syntax or ABI changed.
- 2026-11-23: The nested DynamicArray inner bounds-failure counterpart now has compile-link-run coverage. Outer index
  `0` succeeds, inner index `1` against length `1` exits with code `134`, and inner data projection plus scalar loading
  remain isolated in the unexecuted in-bounds block. No syntax or ABI changed.
- 2026-11-23: The nested DynamicArray outer bounds-failure counterpart now has compile-link-run coverage. Outer index
  `1` against length `1` exits with code `134`; record-element addressing, field projection, inner descriptor loading,
  and scalar loading remain isolated in the unexecuted outer in-bounds block. No syntax or ABI changed.
- 2026-11-23: Runtime-selected nested DynamicArray scalar readback now has compile-link-run coverage. Separate `UInt64`
  bindings drive the outer and inner bounds checks plus their respective GEPs, scalar readback succeeds, and recursive
  inner-before-outer cleanup remains intact. No syntax or ABI changed.
- 2026-11-23: The runtime-selected nested DynamicArray inner bounds-failure counterpart now has compile-link-run
  coverage. Outer value `0` reaches record projection; inner value `1` exits with code `134` before inner data
  projection, element addressing, or scalar loading. No syntax or ABI changed.
- 2026-11-23: The runtime-selected nested DynamicArray outer bounds-failure counterpart now has compile-link-run
  coverage. Outer value `1` exits with code `134`; record-element addressing, field projection, inner descriptor
  loading, and scalar loading remain isolated in the unexecuted outer in-bounds block. No syntax or ABI changed.
- 2026-11-23: Runtime-selected scalar assignment through two DynamicArray descriptors now has compile-link-run
  coverage. Both assignment checks and GEPs consume their corresponding `UInt64`, `53` stores and reads back through
  repeated checked projections, and recursive cleanup remains intact. No syntax or ABI changed.
- 2026-11-23: Runtime-selected inner assignment bounds failure through two DynamicArray descriptors now has compile-
  link-run coverage. Outer value `0` reaches record projection; inner value `1` exits with code `134` before scalar
  element addressing or storage. No syntax or ABI changed.
- 2026-11-23: Generic aggregate-path fallback no longer accepts an owned DynamicArray element read rejected by the
  specialized index path. Receiver and local negative fixtures retain the required non-owning-projection diagnostic.
  No syntax or ABI changed.
- 2026-11-24: Runtime-selected outer assignment bounds failure through two DynamicArray descriptors now has compile-
  link-run coverage. Outer value `1` exits with code `134` before record projection, inner descriptor inspection, or
  scalar storage. The two-level runtime-selected assignment bounds matrix is complete. No syntax or ABI changed.
- 2026-11-24: Direct task `await` now composes as the inner assignment index after a valid outer DynamicArray
  projection. IR verifies index synchronization and handle cleanup before inner bounds and storage; readback and
  recursive cleanup complete during linked execution. No syntax or ABI changed.
- 2026-11-24: The out-of-bounds awaited inner assignment-index counterpart now has compile-link-run coverage. The
  consumed index handle is destroyed before the inner bounds abort, and scalar addressing plus storage remain in the
  unexecuted in-bounds block. No syntax or ABI changed.
- 2026-11-24: Direct task `await` now composes as the outer assignment index through two DynamicArray descriptors.
  Index synchronization and handle cleanup precede outer bounds and record projection; inner bounds, scalar storage,
  readback, and recursive cleanup complete during linked execution. No syntax or ABI changed.
- 2026-11-24: The out-of-bounds awaited outer assignment-index counterpart now has compile-link-run coverage. The
  consumed index handle is destroyed before the outer bounds abort; record projection, inner bounds, and scalar storage
  remain in the unexecuted in-bounds continuation. No syntax or ABI changed.
- 2026-11-25: A nested DynamicArray assignment now has compile-link-run coverage with direct awaits in both index
  expressions. IR pins left-to-right task synchronization, one handle cleanup per await, both descriptor bounds checks,
  scalar storage, literal readback, and recursive cleanup. No syntax or ABI changed.
- 2026-11-25: The two-awaited-index inner bounds-failure counterpart now has compile-link-run coverage. Outer index `0`
  and inner index `1` are synchronized and cleaned in source order; inner bounds abort before scalar addressing or
  storage. No syntax or ABI changed.
- 2026-11-25: The two-awaited-index outer bounds-failure counterpart now has compile-link-run coverage. Outer index `1`
  is synchronized and cleaned before the first bounds abort; record projection, inner synchronization and cleanup,
  inner bounds, and scalar storage remain in the unexecuted continuation. No syntax or ABI changed.
- 2026-11-25: Nested DynamicArray scalar reads now have compile-link-run coverage with direct awaits in both index
  expressions. IR pins left-to-right synchronization and cleanup, both descriptor checks, scalar loading, subtraction,
  and recursive cleanup. No syntax or ABI changed.
- 2026-11-25: The two-awaited-index inner scalar-read bounds-failure counterpart now has compile-link-run coverage.
  Outer index `0` and inner index `1` are synchronized and cleaned in source order; inner bounds abort before data
  projection, scalar addressing, or loading. No syntax or ABI changed.
- 2026-11-25: The two-awaited-index outer scalar-read bounds-failure counterpart now has compile-link-run coverage.
  Outer index `1` is synchronized and cleaned before the first bounds abort; record projection, inner synchronization
  and cleanup, inner descriptor access, and scalar loading remain in the unexecuted continuation. No syntax or ABI
  changed.
- 2026-11-18: Concrete generic record payloads containing nested fixed arrays of named records now have checked-in task
  and thread proof. `Result<Batch>` specializes two `T` payload fields to `{ %record.Batch, %record.Batch }`, where
  `%record.Batch` is `{ [2 x [2 x %record.Pair]] }`; it uses `{ i32, [64 x i8] }` with 68-byte result storage,
  reconstructs all sixteen nested record fields, and emits concrete `Result_Batch_` implementation symbols. No syntax
  or ABI changed.
- 2026-11-26: Nested constant fixed-array ownership paths now have direct and compile-link-run coverage. Two independent
  indices produce canonical paths such as `holder.buckets.element1.items.element0`; sibling elements remain separately
  consumable, a repeated move from the same element is rejected, and final-if/final-switch merges preserve post-merge
  use-after-move diagnostics. No compiler, syntax, or ABI change was required.
- 2026-11-27: Final-control no-op reconciliation now accepts runtime-selected fixed-array paths whose terminal type is
  recursively trivial to finalize. The selected arm retains its checked access, the retaining arm emits no access or
  cleanup, and merged ownership rejects same-index and root reuse while preserving distinct siblings. Compile-link-run
  coverage includes unselected out-of-range indices for final `if` and final `switch`. No syntax or ABI changed.
- 2026-11-27: Nested runtime-selected fixed-array ownership paths now have direct and compile-link-run coverage with two
  independent indices. Final `if` and final `switch` preserve checked selected-arm access, skip both out-of-range
  indices in retaining arms, keep distinct siblings available, and reject exact deep-path plus post-merge root reuse.
  The recursively trivial fixed-array reconciliation slice is complete. No compiler, syntax, or ABI change was needed.
- 2026-11-27: `return tail f(...)` now has bounded frontend and LLVM lowering support. The parser records only direct
  call forms, while ordinary identifiers named `tail` remain valid outside that return context. ABI-compatible scalar
  calls with no pending automatic cleanup emit LLVM `musttail call`; incompatible signatures, constructors, member
  calls, and pending cleanup retain explicit diagnostics. General cleanup-before-tail lowering and `recur(...)` remain.
- 2026-11-27: `recur(...)` now has an explicit statement AST and semantic tail-position, arity, and argument-type
  validation. A final top-level recur in a non-Unit scalar function lowers through parameter PHIs and one fixed
  backedge, evaluates all next arguments from the current iteration, and has compile-link-run coverage. Pending
  automatic cleanup and non-scalar parameters remain rejected. Final `if` and `switch` recur arms remain unsupported.
- 2026-11-27: A final exhaustive scalar `switch` now supports one direct recurrent arm and one terminating statement
  per arm. Value-producing arms return directly, the recurrent arm evaluates all next parameters before routing to the
  existing backedge, and no invalid switch-result PHI is emitted. Object and compile-link-run coverage use the
  tour-shaped zero/default recurrence.
  Multiple recurrent arms, nested recurrent control flow, pending cleanup, and non-scalar parameters remain rejected.
- 2026-11-27: A final scalar `if` with an `else` arm now supports one direct recurrent arm and one terminating statement
  per arm. The value arm returns directly, the recurrent arm routes simultaneous next-parameter values through the
  existing backedge, and no result PHI is emitted. Object and compile-link-run coverage execute both arms across ten
  iterations. Multiple recurrent exits and nested or multi-statement recurrent arms remain explicit gaps.
- 2026-11-27: Final scalar `if` and `switch` lowering now accepts multiple direct recurrent exits. Each exit records its
  predecessor and simultaneous next-parameter values; one shared backedge emits a PHI per parameter with all recurrent
  predecessors before returning to the recurrence header. LLVM, object, diagnostic, and linked runtime coverage prove
  two recurrent switch exits, while LLVM coverage proves both final-if arms recurrent. Nested and multi-statement
  recurrent arms remain explicit gaps.
- 2026-11-27: Scalar recurrence now composes through one nested final-control layer. Nested `if` and `switch` exits
  contribute directly to the function-level backedge PHIs; compile-link-run coverage executes both nested `if` exits,
  and deeper nesting retains a stable diagnostic. Multi-statement and cleanup-bearing recurrent arms remain gaps. No
  syntax or ABI changed.
- 2026-11-27: Final recurrent control-flow arms now accept ordinary prefix statements before their terminating value,
  return, nested control, or `recur(...)`. Compile-link-run coverage executes scalar bindings in both value and recur
  arms, while an owned DynamicArray prefix retains the no-pending-cleanup diagnostic at the recurrent exit. Deeper
  nesting and cleanup-bearing recurrence remain gaps. No syntax or ABI changed.
- 2026-11-27: Final scalar recurrence now composes through arbitrary `if` and `switch` nesting depth. Recursive arm
  lowering sends every recurrent predecessor directly to one function-level backedge PHI set. Compile-link-run coverage
  executes a `switch -> if -> switch` fixture, and LLVM coverage pins all four inner-switch predecessors. Cleanup-bearing
  recurrence remains blocked. No syntax or ABI changed.
- 2026-11-27: A recurrent scalar exit now automatically finalizes one local `DynamicArray<UInt32>` after recur-argument
  evaluation and before the shared backedge. Compile-link-run coverage allocates, appends, deallocates, zeroes, and
  repeats across ten iterations; PHIs use the cleanup exit predecessor. Two pending arrays retain the cleanup diagnostic.
  Cleanup remains absent from source syntax, and no ABI changed.
- 2026-11-28: Recurrent scalar exits now automatically finalize multiple local `DynamicArray<UInt32>` descriptors in
  stable plan-registration order after recur-argument evaluation. Compile-link-run coverage allocates, appends,
  deallocates, and zeroes two arrays per iteration; the second cleanup exit feeds the shared PHIs. A mixed UInt32/UInt64
  pair retains the cleanup diagnostic. Cleanup remains absent from source syntax, and no ABI changed.
- 2026-11-28: Recurrence-local automatic cleanup now accepts every scalar or non-owning `DynamicArray<T>` element type
  recognized by the shared cleanup policy. Linked mixed-`UInt32`/`UInt64` coverage exercises distinct element widths;
  owned-element and owned-parameter recurrence cleanup remain rejected. No syntax or ABI changed.
- 2026-11-28: Recurrence-local owned-element `DynamicArray<T>` values now use the existing authorized element-cleanup
  walk before descriptor deallocation and zeroing. Linked coverage executes one owned payload cleanup per iteration,
  and the final `.drop.done` block feeds the recurrence PHI. Owned DynamicArray parameters remain rejected. No syntax
  or ABI changed.
- 2026-11-28: Owned DynamicArray parameters now recur through aggregate PHIs with replacement semantics. Replacement
  finalizes the unconsumed current descriptor after next-argument evaluation; direct forwarding transfers the current
  descriptor without edge cleanup. Linked coverage executes both paths. Other owned aggregate parameter types remain
  rejected. No syntax or ABI changed.
- 2026-11-28: Mixed owned-parameter recurrence now has compile-link-run coverage across nested final control. Four
  recurrent exits independently select direct forwarding or replacement cleanup and feed one aggregate backedge PHI.
  Existing branch-state restoration handled the sibling ownership states without a lowering change. No syntax or ABI
  changed.
- 2026-11-28: Two owned DynamicArray recurrence parameters now have compile-link-run coverage with independent
  replacement decisions on each backedge. Each edge forwards one descriptor, finalizes the other, and supplies both
  aggregate PHIs. Existing argument-transfer and parameter-cleanup collection required no lowering change. No syntax
  or ABI changed.
- 2026-11-28: Recurrence-local owned DynamicArray cleanup now has compile-link-run composition coverage with an owned
  DynamicArray parameter. The replacement edge orders local cleanup before parameter cleanup and uses the parameter
  cleanup exit as its PHI predecessor; the forwarding edge cleans only the local value. No lowering, syntax, or ABI
  change was required.
- 2026-11-28: Recursively trivial owned record parameters now recur through aggregate PHIs with replacement and
  forwarding coverage. The recursive finalization proof moved into shared source-type queries and remains the single
  policy used by final-control reconciliation and recurrence admission. Cleanup-bearing records remain rejected. No
  syntax or ABI changed.
- 2026-11-28: Recursively trivial fixed-array parameters now recur through aggregate PHIs with replacement and
  forwarding coverage. The same recursive finalization proof admits nested trivial element graphs and rejects arrays
  whose elements contain DynamicArray fields. No syntax or ABI changed.
- 2026-11-28: Recursively trivial choice parameters now recur through aggregate PHIs with replacement and forwarding
  coverage. The shared proof traverses every variant payload, and trivial choices no longer emit a no-op DynamicArray
  payload cleanup prelude. Choices with DynamicArray payload descendants remain rejected. No syntax or ABI changed.
- 2026-11-29: A record parameter with one direct scalar-or-non-owning-element `DynamicArray<T>` field now recurs with
  replacement semantics. Linked coverage executes replacement cleanup, direct forwarding, final cleanup, and aggregate
  PHI refresh. A two-field record retains the unsupported diagnostic. Owned-cleanup-only modules now declare the
  deallocation runtime dependency. No syntax or ABI changed.
- 2026-11-29: One-field cleanup-bearing record recurrence now accepts named-record-element `DynamicArray<T>`.
  Checked-in IR coverage proves per-element cleanup precedes descriptor deallocation inside the generated record
  cleanup definition; linked coverage executes replacement, forwarding, and final cleanup. Multi-field and
  choice-element boundaries remain rejected. Explicit recurrent-parameter registration prevents ordinary aggregate
  forwarding paths from acquiring record-parameter cleanup. No syntax or ABI changed.
- 2026-11-30: Recurrent records now support two direct DynamicArray fields with independent partial transfer. Each
  moved current descriptor is zeroed before whole-record cleanup; remaining fields finalize in declaration order.
  Checked-in IR covers scalar and owned-record element fields, both alternating transfer directions, two replacement
  edges, and final cleanup. Linked coverage executes the complete path. No syntax or ABI changed.
- 2026-11-30: Recurrent records now support any nonzero finite number of direct supported DynamicArray fields. A
  three-field fixture rotates replacement across scalar-element and owned-record-element arrays while forwarding the
  other two fields. IR coverage proves every forwarded descriptor is zeroed, cleanup remains in declaration order,
  and recurrence uses PHIs plus a backedge without a self-call. No syntax or ABI changed.
- 2026-11-30: Recurrent records now support nested named-record fields whose leaves are supported DynamicArrays.
  Ownership transfer zeroes nested descriptor paths or an entire transferred inner record before outer cleanup.
  Generated cleanup was corrected to preserve declaration order across mixed nested-record and DynamicArray fields.
  Compile-link-run and IR coverage execute all three transfer shapes. No syntax or ABI changed.
- 2026-11-30: Recurrent fixed arrays now support owned record elements with supported DynamicArray cleanup graphs.
  Static-index element transfer uses independent ownership names, moved elements are zeroed before index-order cleanup,
  full forwarding emits no edge cleanup, and final exit cleans both elements. Cleanup definitions are emitted only for
  recurrent fixed-array element types. No syntax or ABI changed.
- 2026-11-30: Recurrent choices now support direct, record, and fixed-array payload graphs containing supported
  DynamicArrays. Active tags gate replacement and final cleanup, reconstructed variants preserve transferred payload
  descendants, and whole-choice forwarding emits no edge cleanup. Repeated cleanup sites now use unique LLVM locals.
  Compile-link-run and IR coverage execute payload reconstruction, both variant replacements, forwarding, and final
  cleanup. No syntax or ABI changed.
- 2026-11-30: Recurrent choices now support nested cleanup-bearing choice payloads. Recursive tag guards protect each
  nested descriptor cleanup, consumed outer payloads suppress all descendant cleanup, and live local inner choices
  finalize before the recurrence backedge. Compile-link-run and IR coverage execute nested reconstruction, empty and
  owned replacement, whole-choice forwarding, and final cleanup. No syntax or ABI changed.
- 2026-11-30: Recurrent records and fixed arrays of records now support cleanup-bearing choice fields. Generated record
  cleanup checks the active variant before recursively finalizing its payload, while fixed-array recurrence retains
  moved-element zeroing and index-order cleanup. Compile-link-run and IR coverage execute replacement, forwarding,
  final cleanup, and one transferred fixed-array element. No syntax or ABI changed.
- 2026-11-30: Partial choice-field transfer in recurrent records and statically indexed fixed-array record elements now
  has compile-link-run and IR coverage. Existing lowering zeroes each moved choice field before generated record
  cleanup, while sibling choice fields finalize through their active tags. An uncast literal index retains the static
  `elementN` ownership identity; casted constants remain a separate normalization gap. No compiler, syntax, or ABI
  change was required.
- 2026-11-30: Casted decimal fixed-array indices now normalize to the same static `elementN` ownership identity as
  uncast literals. Two casted indices independently transfer choice fields from separate recurrent array elements;
  source fields are zeroed before per-element sibling cleanup, and linked execution completes without false use-after-
  move diagnostics. No syntax or ABI changed.
- 2026-11-30: Explicitly typed immutable locals now preserve ownership transfers from statically indexed aggregate
  projections. Two cleanup-bearing choice fields move from separate fixed-array elements through local bindings into
  reconstructed records; the original fields are zeroed before sibling cleanup, and the consumed locals are not
  finalized again. Member-only, inferred, mutable, and runtime-indexed local projection reads remain unchanged. No
  syntax or ABI changed.
- 2026-11-30: Runtime-indexed fixed-array owned projections now transfer into explicitly typed immutable locals. The
  existing runtime move gate supplies bounds checking and selected-slot zeroing, the local may reconstruct a recurrent
  aggregate without duplicate cleanup, and a repeated read of the same owner/index identity is rejected. Mutable and
  inferred local projections remain unchanged. Multiple runtime indices into one owner remain conservatively aliasing.
  No syntax or ABI changed.
- 2026-12-01: Distinct fixed-array roots now have executable runtime-indexed typed-local transfer coverage. Two owned
  projections move independently on one recurrent edge, each selected field is zeroed, both replaced roots clean their
  remaining elements, and separate aggregate PHIs feed the shared backedge. Existing lowering required no compiler,
  syntax, or ABI change. Same-root runtime-index inequality remains unproven.
- 2026-12-01: Same-root runtime-index inequality is now proven for differently valued immutable integer bindings whose
  initializers are decimal literals with optional casts. Compile-link-run and IR coverage move the same owned field
  from elements zero and one, clear both source slots, clean the replaced root, and recur through an aggregate PHI.
  Equal constants and parameter-derived pairs remain rejected. No syntax or ABI changed.
- 2026-12-01: Same-root runtime-index inequality now folds immutable UInt64 arithmetic transitively through known
  local bindings. Compile-link-run coverage proves zero and one derived through addition and multiplication; an equal
  pair derived through subtraction retains the use-after-move diagnostic. Invalid and parameter-derived expressions
  remain unproven. No syntax or ABI changed.
- 2026-12-01: Same-root runtime-index inequality now consumes canonical UInt64 values from module constants and
  imported constant aliases. Direct module constants pass compile-link-run coverage; imported aliases pass package-
  interface lowering coverage. Casts from UInt32 constants remain conservatively rejected. No syntax or ABI changed.
- 2026-12-01: Runtime-index ownership metadata now carries a resolved UInt64 value for complete foldable index
  expressions. Compile-link-run coverage moves from `FIRST_INDEX + ZERO` and `SECOND_INDEX + ZERO` directly; equal
  expressions derived through subtraction retain the use-after-move diagnostic. No syntax or ABI changed.
- 2026-12-01: Folded runtime-index metadata now retains value, width, and signedness. Compile-link-run coverage proves
  disjoint same-root transfers from UInt32 module constants explicitly widened to UInt64 through both a direct index
  expression and an immutable local. Signed widening and narrowing remain rejected by the proof. No syntax or ABI
  changed.
- 2026-12-01: Package-interface pipeline coverage now proves imported UInt32 constant aliases retain typed arithmetic
  facts through explicit widening to UInt64. A direct widened expression and a final UInt64 local independently move
  same-root owned fields without weakening signed or narrowing rejection. Existing compiler behavior required no
  syntax, package-interface, or ABI change.
- 2026-12-02: Immutable narrow unsigned locals now retain exact-width facts from foldable arithmetic. Compile-link-run
  coverage binds two UInt32 arithmetic results, widens one directly and one through a final UInt64 local, then moves
  disjoint same-root owned fields. Signed, narrowing, width-mismatched, and unresolved facts remain excluded. No syntax
  or ABI changed.
- 2026-12-02: Bare decimal literals in folded index arithmetic now inherit a proven unsigned sibling width when the
  value fits. Unit coverage checks both operand orders plus overflow, signed, and mixed-width rejection. Compile-link-
  run coverage widens contextual UInt32 local results and moves disjoint same-root owned fields. No syntax or ABI
  changed.
- 2026-12-02: Recurrent record parameters now accept DynamicArray fields with recursively trivial choice elements.
  Existing ownership transfer remains active, while push and descriptor finalization need no element cleanup symbol.
  Compile-link-run and IR coverage execute replacement and forwarding, assert descriptor deallocation, and reject an
  Item cleanup call. Cleanup-bearing choice elements remain outside this admission rule. No syntax or ABI changed.
- 2026-12-02: Recurrent fixed arrays of records now have compile-link-run coverage for DynamicArray fields containing
  recursively trivial choices. Existing lowering replaces element zero, transfers and clears element one, and cleans
  descriptors in index order on replacement and termination. IR emits no Item cleanup symbol. No compiler, syntax, or
  ABI change was required.
- 2026-12-03: Recurrent record parameters now accept DynamicArray fields whose choice elements contain supported owned
  payloads. Compiler-intrinsic choice cleanup definitions reuse the existing tag-sensitive recursive emitter. Unit
  coverage resolves declared choices as intrinsic cleanup implementations; compile-link-run and IR coverage verify the
  Item element walk, active Ready payload cleanup, and outer descriptor deallocation. No syntax or ABI changed.
- 2026-12-03: Fixed arrays of recurrent records compose the same cleanup-bearing DynamicArray choice elements without a
  compiler change. Coverage verifies aggregate PHIs, index-order record cleanup, transferred-element clearing, nested
  active-payload deallocation, outer descriptor deallocation, and loop backedges rather than recursive calls. No syntax
  or ABI changed.
- 2026-12-03: Nested recurrent record fields compose cleanup-bearing DynamicArray choice elements without a compiler
  change. Coverage verifies Item-to-Inner-to-Outer cleanup ordering, active payload and containing descriptor cleanup,
  direct-tail transfer clearing, whole-inner transfer clearing, aggregate PHIs, and loop backedges. No syntax or ABI
  changed.
- 2026-12-03: DynamicArray choice elements compose cleanup-bearing record payloads without a compiler change. Coverage
  verifies Buffer-to-Item-to-Holder cleanup ordering, active-tag-gated Buffer finalization, inner values deallocation,
  outer items deallocation, recurrent replacement cleanup, aggregate PHIs, and loop backedges. No syntax or ABI
  changed.
- 2026-12-03: DynamicArray choice elements compose cleanup-bearing choice payloads without a compiler change. Coverage
  verifies Payload-to-Item-to-Holder cleanup ordering, nested Ready and Data tag guards, inner values deallocation,
  outer items deallocation, recurrent replacement cleanup, aggregate PHIs, and loop backedges. No syntax or ABI
  changed.
- 2026-12-03: DynamicArray choice elements compose multiple cleanup-bearing variants without a compiler change.
  Coverage verifies declaration-order Primary and Secondary tag guards, both payload deallocation paths, per-element
  Item cleanup, outer descriptor deallocation, recurrent replacement cleanup, aggregate PHIs, and loop backedges. No
  syntax or ABI changed.
- 2026-12-03: DynamicArray choice elements compose heterogeneous cleanup-bearing variants without a compiler change.
  Coverage verifies 48-byte shared payload storage, direct Values descriptor cleanup, two-field Bundle cleanup for
  Group, 52-byte Item stride, per-element dispatch, recurrent replacement cleanup, aggregate PHIs, and loop backedges.
  No syntax or ABI changed.
- 2026-12-03: One DynamicArray composes Values and Group elements in different active owned variants without a compiler
  change. Coverage verifies both constructor tags, descriptor growth between appends, one indexed Item cleanup walk,
  tag-specific payload finalization, 52-byte element stride, recurrent forwarding, aggregate PHIs, and loop backedges.
  No syntax or ABI changed.
- 2026-12-03: Helper-returned DynamicArray values preserve mixed owned choice elements without a compiler change.
  Coverage verifies Values and Group construction, descriptor return without premature cleanup, caller binding and
  Holder transfer, recurrent forwarding, one indexed Item cleanup walk, and final descriptor deallocation. No syntax
  or ABI changed.
- 2026-12-03: Unary plus now matches the existing grammar across parsing, integer type inference, source-type queries,
  constant evaluation, LLVM lowering, examples, and compile-link-run coverage. Lowering forwards the signed or unsigned
  operand without emitting an identity instruction. No syntax or ABI changed.
- 2026-12-03: Ordered comparisons with Boolean operands and unary negation of unsigned integers now fail during
  semantic analysis with operand-specific diagnostics. Direct returns, final `if`, final `switch`, pipeline, driver,
  and cleanup-report boundaries pin the earlier failure stage. Boolean equality, ordered floating-point comparisons,
  and signed negation remain valid. No syntax or ABI changed.
- 2026-12-03: All source unary operators now validate operand categories during semantic analysis. Unary `+` and
  `bit_not` require integers, unary `-` requires signed integers, and `not` requires `Bool`. Diagnostics preserve source
  alias names; malformed internal trees still meet defensive lowering guards. No syntax or ABI changed.
- 2026-12-03: Binary arithmetic, bitwise, and shift operators now require compatible integer operands during semantic
  analysis; `and` and `or` require `Bool` operands. Existing contextual integer literals, equal-width integer
  compatibility, constant `Address + integer`, and constant Float arithmetic remain accepted. Diagnostics preserve
  source alias names. Unresolved generic operands defer to specialization or their primary type diagnostic. No syntax
  or ABI changed.
- 2026-12-03: Equality now requires compatible Boolean, integer, or Float operands; ordering requires compatible
  integer or Float operands. Bare numeric literals remain contextual, source aliases remain visible in diagnostics,
  and unresolved generic operands still defer. Unsupported Text and aggregate comparisons now stop before lowering.
  No syntax or ABI changed.
- 2026-12-03: Compound `+=`, `-=`, `*=`, `/=`, and `%=` assignment now requires compatible integer target and value
  operands during semantic analysis. Contextual integer literals and aliases remain accepted, invalid categories and
  widths stop before lowering, unresolved generic operands defer, and successful compound assignment retains the
  target binding's type and origin. No syntax or ABI changed.
- 2026-12-03: Direct-name assignment now requires an existing reassignable local binding during semantic analysis.
  Mutable `var` locals remain valid; fixed `let` locals, parameters, and module constants receive one target diagnostic
  before assignment compatibility or compound-operand checks. Member and index target access is unchanged. No syntax
  or ABI changed.
- 2026-12-04: Member and index assignment now rejects named roots with `shared` access and projections rooted in module
  constants during semantic analysis. Exclusive receivers and views, mutable locals, owned roots, and pointer-backed
  unsafe paths retain their existing behavior. Fixed `let` bindings are not interpreted as deep immutability. No
  syntax or ABI changed.
- 2026-12-04: Exclusive record receiver methods now use a pointer receiver ABI and bind `this` directly to caller-owned
  aggregate storage. Field assignment through `this` mutates the caller-visible record; shared record receivers remain
  by value and read-only. Backend and compile-link-run coverage pin the tour-defined mutation model. No syntax changed.
- 2026-12-05: Exclusive record method calls now pass caller-owned storage reached through addressable member and
  fixed-array index projections. Computed fixed-array indices emit the existing bounds check before dispatch, and
  mutations remain visible through the enclosing record or array. Shared receiver behavior is unchanged. No syntax or
  ABI changed.
- 2026-12-05: Exclusive record method calls now pass a checked element pointer for addressable DynamicArray index
  projections. Lowering preserves ownership checks, traps an invalid index before dispatch, and exposes mutations
  through the owning descriptor. Compile-link-run and IR coverage use only existing source syntax. No syntax changed.
- 2026-12-05: Record-owned DynamicArray fields compose with fixed-array projections inside each element for exclusive
  receiver calls. Runtime coverage proves caller-visible mutation; separate fixtures prove outer descriptor and inner
  fixed-array bounds failure. Existing automatic nested cleanup remains active. No compiler, syntax, or ABI changed.
- 2026-12-05: Concrete shared record receivers now use non-owning pointers instead of by-value record copies. Checked
  DynamicArray element calls can read ownership-bearing fields without duplicating descriptor ownership; temporary and
  null-safe pre-lowered records use call-duration spills. Semantic read-only enforcement is unchanged. No syntax changed.
- 2026-12-05: Concrete shared DynamicArray receivers now borrow descriptor storage through the same pointer ABI as
  exclusive receivers. Named receivers pass their existing descriptor address; direct and branch-selected temporaries
  pass synthesized cleanup storage. Method bodies remain read-only, and caller-side element cleanup and descriptor
  deallocation are unchanged. Ordinary DynamicArray parameters remain descriptor values. No syntax changed.
- 2026-12-05: Shared DynamicArray receiver calls through addressable record-field and fixed-array projections now pass
  the projected descriptor address directly. Computed fixed-array indices retain their bounds check, no temporary
  receiver owner is synthesized, and the enclosing aggregate performs the only descriptor cleanup. Compile-link-run,
  trap, and IR coverage pin the behavior. No syntax or public ABI changed.
- 2026-12-06: Lowered method signatures now retain `shared` and `exclusive` receiver access independently from LLVM
  pointer parameter shape. Shared DynamicArray receiver calls through checked DynamicArray element projections borrow
  the nested descriptor field directly, permit repeated reads, preserve bounds traps, and leave cleanup with the
  enclosing owner. Previously consumed paths retain precise use-after-move diagnostics. No syntax or public ABI changed.
- 2026-12-06: Shared DynamicArray receiver borrowing composes through nested checked DynamicArray element projections
  without a compiler change. Runtime and IR coverage pin repeated non-consuming calls, independent outer and inner
  bounds traps, direct final descriptor-field addressing, and one recursive enclosing cleanup. No syntax or ABI changed.
- 2026-12-06: Shared DynamicArray receiver borrowing composes with choice payload bindings without a compiler change.
  Compile-link-run and IR coverage pin repeated non-consuming calls through a checked payload element projection,
  out-of-bounds trapping, direct final descriptor addressing, and one arm-local payload cleanup. No syntax or ABI changed.
- 2026-12-06: Shared DynamicArray receiver borrowing composes across multi-payload and multi-variant choice arms without
  a compiler change. Runtime and IR coverage pin both payload field orders, retained scalar siblings, repeated checked
  borrows, alternate-arm bounds trapping, and one cleanup walk per selected arm. No syntax or ABI changed.
- 2026-12-06: Direct choice payload DynamicArray receivers already borrow arm-local descriptor storage without a
  compiler change. Runtime and IR coverage pin repeated calls in both payload orders, retained scalar siblings, no
  projection or bounds machinery, and one automatic deallocation per selected arm. No syntax or ABI changed.
- 2026-12-07: Direct choice payload DynamicArray receivers with owned record elements already preserve recursive
  cleanup without a compiler change. Runtime and IR coverage pin repeated non-consuming calls, both payload orders,
  per-element record cleanup before outer descriptor deallocation, and no duplicate choice cleanup. No syntax changed.
- 2026-12-07: Direct choice payload DynamicArray receivers with cleanup-bearing choice elements already preserve
  tag-sensitive cleanup without a compiler change. Runtime and IR coverage pin both active element variants, repeated
  non-consuming calls, active nested-payload cleanup, and arm-local outer deallocation. No syntax or ABI changed.
- 2026-12-07: Block-form switch arms inside a while loop already route `continue` and `break` to the enclosing loop
  condition and exit blocks. Compile-link-run and IR coverage pin both paths. No compiler, syntax, or ABI changed.
- 2026-12-07: While bodies now dispatch direct `return` statements through the established function-return lowering
  path. Runtime coverage proves early return and ordinary loop completion; terminating body paths no longer commit
  unreachable ownership state into the loop exit. No syntax or ABI changed.
- 2026-12-07: Repeat bodies now use return-aware function statement lowering in Unit and non-Unit functions.
  Compile-link-run and IR coverage prove conditional early return plus ordinary condition-driven completion. Fully
  terminating bodies remain conservative until function-return flow is distinct from loop control. No syntax or ABI
  changed.
- 2026-12-07: For bodies now use return-aware function statement lowering for sequence, fixed-array, and array-literal
  iteration. Compile-link-run and IR coverage prove early scalar return plus normal exhaustion for fixed arrays and
  literals while existing iterator cleanup and loop-control behavior remain unchanged. No syntax or ABI changed.
- 2026-12-07: Unsafe block bodies now use return-aware function statement lowering. Compile-link-run and IR coverage
  prove conditional scalar return plus ordinary fallthrough while preserving the existing unsafe context and binding
  scope. No syntax or ABI changed.
- 2026-12-07: Deferred cleanup registered inside an unsafe block already runs before a function return from that block.
  Compile-link-run coverage observes the deferred call, and IR coverage pins the call before the scalar return. No
  compiler, syntax, or ABI changed.
- 2026-12-07: Deferred cleanup registered in a while body already runs once per entered iteration before an early
  function return or ordinary loop backedge. Compile-link-run coverage proves both runtime paths, and IR coverage pins
  both cleanup edges. No compiler, syntax, or ABI changed.
- 2026-12-07: Deferred cleanup registered in a repeat body already runs once per entered iteration before an early
  function return or post-test condition evaluation. Compile-link-run coverage proves early return and condition-driven
  completion, and IR coverage pins both cleanup edges. No compiler, syntax, or ABI changed.
- 2026-12-07: Deferred cleanup registered in a fixed-array for body already runs once per entered iteration before an
  early function return or ordinary iteration continuation. Compile-link-run coverage proves early return and full
  exhaustion, and IR coverage pins both cleanup edges. No compiler, syntax, or ABI changed.
- 2026-12-07: Deferred cleanup registered in a DynamicArray for body already runs once per entered iteration through
  the runtime sequence loop. On early return, IR orders the deferred call before automatic iterable deallocation and
  the scalar return; ordinary iterations order it before the continue edge. Compile-link-run coverage proves early
  return and full exhaustion. No compiler, syntax, or ABI changed.
- 2026-12-07: Deferred cleanup registered in an array-literal for body already runs once per entered compile-time-
  unrolled iteration before an early function return or the next literal element. Compile-link-run coverage proves
  early return and full exhaustion, completing independent defer-return coverage for all three iterable lowering
  paths. No compiler, syntax, or ABI changed.
- 2026-12-07: Deferred cleanup registered in an if body already runs before an early function return and before the
  ordinary branch merge. Compile-link-run coverage also proves an unentered branch emits no cleanup at runtime, while
  IR coverage pins both entered cleanup edges. No compiler, syntax, or ABI changed.
- 2026-12-07: Deferred cleanup registered in a block-form switch arm already runs before an arm-local function return
  and before ordinary arm merge. Compile-link-run coverage also proves an unselected default arm emits no cleanup at
  runtime, while IR coverage pins both selected cleanup edges. No compiler, syntax, or ABI changed.
- 2026-12-08: Deferred cleanup registered in a guard failure scope already runs before its required early function
  return. Compile-link-run coverage also proves a successful guard emits no cleanup at runtime, while IR coverage pins
  the failure cleanup before its return. No compiler, syntax, or ABI changed.
- 2026-12-08: Deferred cleanup registered in a nested if scope inside a while loop already runs before `continue`
  branches to the loop condition. Compile-link-run coverage proves exactly one cleanup for the selected iteration,
  while IR coverage pins the call before the continue edge. No compiler, syntax, or ABI changed.
- 2026-12-08: Deferred cleanup registered in a block-form switch arm inside a while loop already runs before `break`
  branches to the loop exit. Compile-link-run coverage proves exactly one cleanup for the selected arm, while IR
  coverage pins the call before the break edge. No compiler, syntax, or ABI changed.
- 2026-12-08: Deferred cleanup registered in a nested if scope inside a repeat loop already runs before `continue`
  branches to the post-test condition. Compile-link-run coverage proves exactly one cleanup for the selected iteration,
  while IR coverage pins the call before the repeat-condition edge. No compiler, syntax, or ABI changed.
- 2026-12-08: Deferred cleanup registered in nested if scopes inside fixed-array and DynamicArray for loops already
  runs before explicit `continue`. Compile-link-run coverage proves one cleanup per selected loop, while IR pins the
  unrolled next-iteration and runtime continue targets. Array literals share the fixed-array control-flow planner and
  already have independent ordinary-cleanup coverage. No compiler, syntax, or ABI changed.
- 2026-12-08: Deferred cleanup registered in nested if scopes inside fixed-array and DynamicArray for loops already
  runs before explicit `break`. Compile-link-run coverage proves one cleanup per selected loop, while IR pins both the
  shared unrolled exit and the runtime sequence exit. Array literals share the fixed-array control-flow planner. No
  compiler, syntax, or ABI changed.
- 2026-12-08: Deferred cleanup registered in a nested if scope inside a repeat loop already runs before explicit
  `break`. Compile-link-run coverage proves exactly one cleanup and confirms the remaining body is bypassed, while IR
  pins the cleanup call before the repeat-exit edge. No compiler, syntax, or ABI changed.
- 2026-12-08: Internal statement flow now distinguishes proven function return from loop-local or mixed termination.
  All-return if and switch bodies propagate the stronger flow through mandatory-first-iteration repeat loops, allowing
  lowering to omit unreachable repeat condition and exit blocks while preserving `break`, `continue`, and recurrent
  backedge targets. Compile-link-run and IR coverage exercise both branch forms. No syntax or ABI changed.
- 2026-12-08: Mixed explicit-return and implicit-value arms in a final `unsafe` block now have compile-run and IR
  coverage for `if`, `switch`, branch-local `defer`, and returned `DynamicArray<UInt32>` ownership. Existing lowering
  emits cleanup before scalar PHIs, transfers the selected descriptor through an aggregate PHI, and leaves automatic
  deallocation with the caller. No compiler, syntax, or ABI change was needed.
- 2026-12-08: Nested mixed-return/value `if` and `switch` joins inside a final `unsafe` block compose without a compiler
  change. Compile-run and IR coverage pin nested scalar and aggregate PHIs, deferred cleanup before the inner merge,
  branch-local DynamicArray scratch cleanup, and caller cleanup of every returned descriptor. No syntax or ABI changed.
- 2026-12-09: Final `unsafe` mixed-return/value joins now have production coverage for choice values carrying an owned
  `DynamicArray<UInt32>` payload. Payload-to-payload and payload-to-empty joins emit whole-choice PHIs without premature
  selector cleanup; caller consumption selects the active payload and deallocates it once. No compiler, syntax, or ABI
  change was needed.
- 2026-12-09: Final `unsafe` mixed-return/value joins now have production coverage for records carrying an owned
  `DynamicArray<UInt32>` field. Existing lowering emits a whole-record PHI, cleans the explicit-return branch's scratch
  field before merge, preserves both returned fields, and runs generated record cleanup for each caller-owned result.
  No compiler, syntax, or ABI change was needed.
- 2026-12-09: Final `unsafe` mixed-return/value joins now have production coverage for fixed arrays of records carrying
  owned `DynamicArray<UInt32>` fields. Existing lowering emits a whole-array PHI, recursively cleans both scratch-array
  element descriptors before merge, preserves all returned elements, and cleans each nested descriptor in the caller.
  No compiler, syntax, or ABI change was needed.
- 2026-12-09: Tail-position recurrence now composes through a final `unsafe` block. Recurrence discovery traverses the
  unsafe tail, existing parameter PHIs and the shared backedge remain stack-safe, and compile-link-run coverage proves
  the nested final-if value and recurrent outcomes. No syntax or ABI changed.
- 2026-12-09: Nested `unsafe` blocks in while bodies and guard failure paths already preserve return-aware lowering.
  Compile-link-run and IR coverage prove loop early return versus exhaustion and guard failure return versus successful
  continuation. No compiler, syntax, or ABI change was needed.
- 2026-12-09: Scalar early returns already compose across mixed nested loop families. Compile-link-run and IR coverage
  now prove `while` containing `repeat` and fixed-array `for`, plus `repeat` and fixed-array `for` containing `while`,
  through both inner-loop return and full-exhaustion outcomes. No compiler, syntax, or ABI change was needed.
- 2026-12-09: Nearest-loop `break` and `continue` routing already composes across all six ordered mixed pairs of
  `while`, `repeat`, and fixed-array `for`. Runtime scoring proves each outer loop survives both inner transfers, while
  IR checks pin the inner condition, next-iteration, and exit targets. No compiler, syntax, or ABI change was needed.
- 2026-12-09: Direct `guard ... else` statements now lower inside specialized while bodies through the shared non-value
  guard CFG helper already used by return-aware function dispatch. Compile-link-run and IR coverage prove failure-path
  scalar returns and successful continuation in while, repeat, and fixed-array for bodies. No syntax or ABI changed.
- 2026-12-09: Guard-local and loop-body deferred cleanup already compose in while, repeat, and fixed-array for bodies.
  Runtime and IR coverage prove guard cleanup precedes body cleanup exactly once before failure returns, while success
  paths schedule only one body cleanup per completed iteration. No compiler, syntax, or ABI change was needed.
- 2026-12-10: Direct local `DynamicArray<UInt32>` ownership cleanup now composes with guard failure returns in while,
  repeat, and fixed-array for bodies. Production runtime and IR coverage prove inner-before-outer failure cleanup,
  per-iteration success cleanup, returned-descriptor transfer, and caller cleanup of all six results. No syntax or ABI
  changed.
- 2026-12-10: The same ownership cleanup composes through named DynamicArray iteration's runtime indexed CFG. Failure
  cleanup orders guard scratch, body scratch, and iterable before return; success cleanup precedes each continue edge,
  and both returned descriptors clean in the caller. No compiler, syntax, or ABI change was needed.
- 2026-12-10: Loop-local records containing owned DynamicArray fields now clean through generated record cleanup at
  lexical scope exit. Runtime and IR coverage prove inner-before-outer failure cleanup, body cleanup before the while
  backedge, and no direct descendant deallocation. No source syntax or ABI changed.
- 2026-12-10: Loop-local choices containing owned DynamicArray payloads now clean at lexical scope exit through the
  existing tag-sensitive choice path. Runtime and IR coverage prove active-variant deallocation, inner-before-outer
  failure cleanup, and body cleanup before the while backedge. No source syntax or ABI changed.
- 2026-12-10: Loop-local `Maybe<T>` values containing owned DynamicArray payloads now clean at lexical scope exit
  through the existing presence-sensitive path. Runtime and IR coverage prove present-payload deallocation,
  inner-before-outer failure cleanup, body cleanup before the while backedge, and no duplicate direct cleanup after
  payload ownership transfer. No source syntax or ABI changed.
- 2026-12-11: Loop-local fixed arrays of records containing owned DynamicArray fields now clean at lexical scope exit.
  Runtime and IR coverage prove both guard-array elements clean before both body-array elements on failure, both body
  elements clean before the successful while backedge, and existing direct descendant descriptor cleanup remains in
  use when no element-record cleanup symbol is emitted. No source syntax or ABI changed.
- 2026-12-11: Nested loop-local fixed arrays of records containing owned DynamicArray fields now clean at lexical
  scope exit. Runtime and IR coverage prove all four guard descendants clean before body descendants on failure and
  all four body descendants clean before the successful while backedge. Existing nested descriptor-plan naming and
  cleanup emission remain unchanged. No source syntax or ABI changed.
- 2026-12-11: Loop-local fixed arrays with direct choice elements carrying owned DynamicArray payloads now clean at
  lexical scope exit. Runtime and IR coverage prove per-element tag-sensitive cleanup, guard-array cleanup before
  body-array cleanup on failure, and body-array cleanup before successful while backedges. No source syntax or ABI
  changed.
- 2026-12-11: Loop-local fixed arrays with direct `Maybe<T>` elements carrying owned DynamicArray payloads now clean
  at lexical scope exit. Runtime and IR coverage prove per-element presence-gated cleanup, guard-array cleanup before
  body-array cleanup on failure, and body-array cleanup before successful while backedges. No source syntax or ABI
  changed.
- 2026-12-11: Helpers may now return fixed arrays of `Maybe<T>` elements carrying owned DynamicArray payloads. Runtime
  and IR coverage prove the concrete aggregate return ABI, ownership transfer without callee deallocation, and
  presence-gated caller cleanup before failure returns and successful while backedges. No source syntax or ABI changed.
- 2026-12-12: Nested fixed arrays with choice or `Maybe<T>` leaves carrying owned DynamicArray payloads now clean at
  lexical scope exit. Runtime, semantic-obligation, and IR coverage prove recursive element storage traversal,
  tag-/presence-gated cleanup, guard-before-body failure ordering, and cleanup before successful while backedges.
  No source syntax or ABI changed.
- 2026-12-12: Recurrent nested fixed arrays with owned choice or `Maybe<T>` leaves now compile, link, and run.
  Replacement cleanup finalizes only retained leaves, transferred rows are cleared, forwarding edges skip cleanup,
  and terminal paths finalize all active leaves. No source syntax or ABI changed.
- 2026-12-12: Recurrent nested fixed arrays with cleanup-bearing record leaves now compile, link, and run. Runtime and
  IR coverage prove generated record cleanup discovery, four-leaf terminal cleanup, retained-leaf replacement cleanup,
  transferred leaf and row clearing, whole-parameter forwarding, and PHI-based recurrence. No syntax or ABI changed.
- 2026-12-12: Partial owned-field transfer inside recurrent nested fixed-array record leaves already composes with the
  established record cleanup path. Runtime and IR coverage prove moved-field clearing before sibling cleanup, aggregate
  transfer suppression, four-leaf terminal cleanup, and cleanup-free forwarding. No compiler, syntax, or ABI changed.
- 2026-12-12: Recursive owned-field transfer through `Outer.inner.first` already composes within recurrent nested
  fixed-array leaves. Runtime and IR coverage prove Inner-before-Outer cleanup dependency order, recursive moved-field
  zeroing, aggregate transfer suppression, four-leaf terminal cleanup, and cleanup-free forwarding. No compiler,
  syntax, or ABI changed.
- 2026-12-08: Non-Unit functions may now end with a repeat statement when every mandatory first-iteration path returns
  a correctly typed value. Compile-link-run and IR coverage prove all-return if and switch bodies without trailing
  expressions; a condition-reaching body receives a dedicated diagnostic. No syntax or ABI changed.
- 2026-12-08: Non-Unit functions may now end with an unsafe block when every path explicitly returns a correctly typed
  value. Compile-link-run and IR coverage prove direct, all-return if, and all-return switch bodies. This explicit-
  return path remains distinct from established value-producing unsafe bodies. No syntax or ABI changed.
- 2026-12-08: Established final-value unsafe blocks now lower through the production backend. Direct and rebound
  expressions plus all-value if and switch bodies compile, link, and run while explicit all-return bodies retain their
  separate function-return flow path. No syntax or ABI changed.
- 2026-12-13: Guaranteed scalar tail calls now compose with deferred function-return cleanup. Argument evaluation
  precedes cleanup, the LLVM `musttail` instruction remains immediately before `ret`, and both ordinary and
  guard-failure returns compile, link, and run. No syntax or ABI changed.
- 2026-12-13: Guaranteed scalar tail calls already compose with abandoned thread and task cleanup. Each live handle is
  destroyed, and therefore synchronized by the runtime, before `musttail`; compile-link-run and IR coverage prove both
  runtime families. No compiler, syntax, or ABI change was required.
- 2026-12-13: A single guaranteed scalar tail return now has compile-link-run and IR coverage for combined cleanup
  classes. Argument evaluation precedes abandoned thread and task destruction, deferred cleanup follows both handle
  destructions, and `musttail` remains immediately before `ret`. No compiler, syntax, or ABI change was required.
- 2026-12-13: Guaranteed scalar tail returns already compose with automatic cleanup of a local record containing an
  owned `DynamicArray<UInt32>`. Argument projection and loading precede one package-qualified generated record cleanup;
  record clearing then precedes adjacent `musttail` and `ret`. No compiler, syntax, or ABI change was required.
- 2026-12-14: Guaranteed scalar tail returns already compose with direct local choice values carrying an owned
  `DynamicArray<UInt32>` payload. Compile-link-run coverage executes both active and empty variants; IR coverage proves
  argument evaluation, tag-gated payload cleanup, CFG merge, adjacent `musttail`, and `ret`. No compiler, syntax, or
  ABI change was required.
- 2026-12-14: Guaranteed scalar tail returns already compose with direct local `Maybe<DynamicArray<UInt32>>` values.
  Compile-link-run coverage executes both present and empty values; IR coverage proves argument evaluation,
  presence-gated payload cleanup, CFG merge, adjacent `musttail`, and `ret`. No compiler, syntax, or ABI change was
  required.
- 2026-12-14: Function-top-level mixed owned aggregates now unwind in reverse lexical order before guaranteed scalar
  tail calls. A regression fixture proves `Maybe`, choice, then record cleanup after argument evaluation and before
  adjacent `musttail` and `ret`; transferred constructor inputs receive no duplicate cleanup. No syntax or ABI changed.
- 2026-12-14: Function-top-level direct `DynamicArray<T>` locals and owned aggregates now share reverse-lexical
  cleanup. Compile-link-run and IR coverage prove later array, record, then earlier array cleanup before adjacent
  `musttail` and `ret`; runtime loop guard/body/iterable cleanup order remains intact. No syntax or ABI changed.
- 2026-12-14: Nested direct arrays interleaved with a cleanup-bearing record already unwind in reverse lexical order.
  Compile-link-run and IR coverage prove later array, record, then earlier array cleanup before both an early return
  and an ordinary while backedge. No compiler, syntax, or ABI change was required.
- 2026-12-14: Nested direct arrays interleaved with choice and `Maybe<T>` owners already preserve reverse lexical
  cleanup. Runtime coverage exercises active and empty payloads on early-return and backedge outcomes; IR coverage pins
  both conditional cleanup gates between their adjacent direct-array owners. No compiler, syntax, or ABI changed.
- 2026-12-14: Fixed non-generic `public foreign "c"` functions now emit production definitions under their declared
  default or explicit external symbols. Compile-link-run coverage proves an exported `main`, a call to a second
  exported scalar function, export-body string collection, and a clear lowering rejection for generic exports.
- 2026-12-14: A separately compiled C++ `extern "C"` caller now links directly against an Orison object containing
  both a default-name scalar export and an explicitly aliased scalar export. The linked host executable runs without
  an Orison entry point or compiler change.
- 2026-12-14: The C export host boundary now covers every signed and unsigned integer width through 128 bits,
  pointer-sized integers, `Float32`, and `Float64`. `Int128` and `UInt128` now lower to LLVM `i128`; all other tested
  scalar mappings already matched the host ABI.
- 2026-12-15: The C export host boundary now covers `Bool`, `Byte`, `Address`, `Pointer<T>`, and `Unit` through a
  separately compiled C++ caller. `Char` exports remain rejected since the protected language documents define no
  width or C ABI representation. No compiler or syntax change was required.
- 2026-12-15: The foreign-export parser now accepts the EBNF-defined `unsafe function` modifier and retains it in the
  AST. Compile-link-run coverage proves exported `raw_read` and `raw_write` against caller-owned `UInt32` storage.
  No syntax or ABI changed.
- 2026-12-15: Fixed C exports already resolve chained local aliases to scalar and pointer ABI representations while
  preserving nominal body typing. IR and separately compiled host coverage prove scalar identity plus aliased raw read
  and write. No compiler, syntax, or ABI change was required.
- 2026-12-15: Fixed C exports already resolve renamed scalar and pointer aliases imported through version-1 package
  interfaces. IR and separately compiled host coverage prove scalar identity plus imported-alias raw read and write.
  No compiler, syntax, or ABI change was required.
- 2026-12-15: A refreshed grammar/tour audit found no unapproved syntax divergence. Fixed C exports already reuse
  ordinary scalar control-flow lowering; IR and separately compiled host coverage execute both final-`if` arms and
  explicit plus default value-pattern `switch` arms. No compiler, syntax, or ABI change was required.
- 2026-12-15: Fixed C exports already reuse guard failure return lowering. IR and separately compiled host coverage
  execute the early fallback return and successful final-value path. No compiler, syntax, or ABI change was required.
- 2026-12-15: Fixed C exports already reuse bounded scalar `while`, `continue`, and `break` lowering. IR and separately
  compiled host coverage execute zero-iteration, exhaustion, continue, and break paths. No compiler, syntax, or ABI
  change was required.
- 2026-12-15: Fixed C exports already reuse scalar `repeat`, `continue`, and `break` lowering. IR and separately
  compiled host coverage execute mandatory first-entry, exhaustion, continue, and break paths. No compiler, syntax,
  or ABI change was required.
- 2026-12-15: Scalar C exports already reuse inline fixed-array `for`, `continue`, and `break` lowering. IR and
  separately compiled host coverage execute selected-element accumulation without exposing aggregate values through
  the C ABI. No compiler, syntax, or ABI change was required.
- 2026-12-15: Scalar C exports already reuse early returns from inline fixed-array `for` bodies. IR and separately
  compiled host coverage execute first- and final-element returns plus the exhausted-loop fallback. No compiler,
  syntax, or ABI change was required.
- 2026-12-15: Scalar C exports already compose with helper-returned fixed-array iteration. IR and separately compiled
  host coverage validate internal aggregate construction, return, call, and iteration while the foreign ABI remains
  scalar-only. No compiler, syntax, or ABI change was required.
- 2026-12-15: The refreshed C-export body audit selected deferred pointer mutation as the next bounded non-aggregate
  boundary. Unsafe scalar exports already evaluate explicit and implicit return values before deferred pointer writes;
  IR and separately compiled host coverage execute both paths. No compiler, syntax, or ABI change was required.
- 2026-12-15: Scalar C exports already compose with local record construction and field projection. IR and separately
  compiled host coverage validate declaration-order construction and both field indexes while the foreign ABI remains
  scalar-only. No compiler, syntax, or ABI change was required.
- 2026-12-15: Scalar C exports already compose with local choice construction and constructor-pattern switching. IR
  and separately compiled host coverage validate payload and payload-free variants while the foreign ABI remains
  scalar-only. No compiler, syntax, or ABI change was required.
- 2026-12-15: Runtime-indexed local fixed arrays in scalar C exports now include the required bounds-failure runtime
  declaration. IR and separately compiled host coverage validate first, middle, and final element selection while the
  foreign ABI remains scalar-only. No syntax or ABI change was required.
- 2026-12-15: Scalar C exports already compose with helper-returned records and local field projection. IR and
  separately compiled host coverage validate the internal aggregate return call and both field indexes while the
  foreign ABI remains scalar-only. No compiler, syntax, or ABI change was required.
- 2026-12-15: Scalar C exports already compose with helper-returned choices and constructor-pattern switching. IR and
  separately compiled host coverage validate the internal choice return call plus payload and payload-free results
  while the foreign ABI remains scalar-only. No compiler, syntax, or ABI change was required.
- 2026-12-15: Scalar C exports already compose with runtime indexing of helper-returned fixed arrays. IR and separately
  compiled host coverage validate the internal aggregate return call, temporary bounds check, and every valid index
  while the foreign ABI remains scalar-only. No compiler, syntax, or ABI change was required.
- 2026-12-15: The broader grammar/tour audit found no unapproved syntax divergence. Large remaining gaps are either
  design-gated or infrastructure-scale. Helper-call `Bool` conditions in `while` and `repeat` are the next bounded
  lowering proof; they require no new syntax, ownership policy, foreign ABI, or interface-value design.
- 2026-12-15: Helper-call `Bool` conditions already lower through production `while` and `repeat` CFGs. Compile-link-run
  coverage proves zero-entry and mandatory-entry behavior; IR coverage pins helper invocation and branching in both
  condition blocks. No compiler, syntax, semantic, or ABI change was required.
- 2026-12-15: Short-circuit `and` and `or` loop conditions already compose RHS helper calls with both `while` and
  `repeat`. Compile-link-run coverage exercises skipped and evaluated RHS paths; IR coverage pins RHS blocks, PHIs,
  and enclosing loop branches. No compiler, syntax, semantic, or ABI change was required.
- 2026-12-15: The tour's `repeat ... while not ready()` shape already lowers through the production pipeline.
  Compile-link-run coverage proves mandatory entry and later readiness; IR coverage pins helper call, Boolean negation,
  and repeat branching in condition order. No compiler, syntax, semantic, or ABI change was required.
- 2026-12-15: The refreshed non-loop audit selected a fixed scalar thread `.join()` used directly as a function's
  final value. Local join bindings, expression emission, the runtime ABI, and generated-source IR coverage already
  exist; checked-in end-to-end runtime coverage was absent. No new syntax, semantic rule, or ABI decision is needed.
- 2026-12-16: Direct final scalar thread joins now have checked-in compile-link-run coverage. IR assertions prove join,
  typed result load, handle destruction, and direct return order; linked execution validates the returned value. No
  compiler, syntax, semantic, or ABI change was required.
- 2026-12-16: Direct final named-record thread joins now have matching compile-link-run coverage. IR assertions prove
  typed aggregate storage, join, load, handle destruction, record return, and caller field projection through the
  unchanged runtime ABI. No compiler, syntax, semantic, or ABI change was required.
- 2026-12-16: Direct final scalar-payload choice joins now cover both variants through compile-link-run tests. IR
  assertions prove tagged storage, join, load, destruction, aggregate return, and caller switching; linked execution
  validates both tags and payloads. No compiler, syntax, semantic, or ABI change was required.
- 2026-12-16: Direct final fixed-array thread joins now have compile-link-run coverage. IR assertions prove typed inline
  result storage, join, load, destruction, aggregate return, and caller indexing through the unchanged runtime ABI. No
  compiler, syntax, semantic, or ABI change was required.
- 2026-12-16: Direct final scalar task awaits now have compile-link-run coverage through an async helper. IR assertions
  prove typed result storage, await, load, destruction, scalar return, and ordinary caller use. This exercises the
  current synchronous async-function lowering and does not introduce a coroutine ABI.
- 2026-12-16: Direct final named-record task awaits now have matching async-helper compile-link-run coverage. IR
  assertions prove nominal result storage, await, load, destruction, aggregate return, and caller field projection
  through the current synchronous async-function lowering. No compiler, syntax, semantic, or ABI change was required.
- 2026-12-16: Direct final scalar-payload choice task awaits now cover both variants through async helpers. IR assertions
  prove tagged storage, await, load, destruction, aggregate return, and caller switching; linked execution validates
  both tags and payloads. No compiler, syntax, semantic, or ABI change was required.
- 2026-12-16: Direct final fixed-array task awaits now have async-helper compile-link-run coverage. IR assertions prove
  typed inline storage, await, load, destruction, aggregate return, and caller indexing, completing the basic scalar,
  record, choice, and fixed-array helper-return matrix without a compiler, syntax, semantic, or ABI change.
- 2026-12-16: Ordinary `Float32` and `Float64` `+`, `-`, `*`, and `/` expressions now preserve compatible source types
  and emit LLVM floating-point opcodes. Mixed concrete widths remain rejected, bare literals adopt the compatible
  operand type, and C++ host coverage validates both scalar ABIs. No syntax or ABI change was introduced.
- 2026-12-16: Compatible `Float32` and `Float64` equality and ordered comparisons now emit `fcmp` with approved
  IEEE-style partial predicates. NaN makes equality and relations false and inequality true. Direct IR and C++ host
  coverage validate all six operators at both widths without syntax or ABI changes.
- 2026-12-16: Unary Float `+` now lowers as typed identity and unary Float `-` emits `fneg`. Semantic, direct IR, and
  C++ host coverage validate `Float32`, `Float64`, aliases, literals, and negative zero without syntax or ABI changes.
- 2026-12-16: Float `+=`, `-=`, `*=`, and `/=` now use the existing compound-assignment syntax and emit `fadd`, `fsub`,
  `fmul`, and `fdiv`. Both widths, aliases, contextual literals, mixed-width diagnostics, and integer-only `%=` are
  covered without syntax or ABI changes.
- 2026-12-16: Explicit Float literal widths and representation-preserving Float alias casts now have direct IR and C++
  host coverage. Cross-width Float and integer/Float conversions remain rejected with source-to-target diagnostics;
  no LLVM conversion policy was introduced without approved language semantics.
- 2026-12-16: Float record fields and fixed arrays now have direct IR and compile-link-run coverage for construction,
  projection, constant and runtime indexing, plain and compound mutation, and bounds checks. Existing aggregate
  lowering preserves both Float widths without syntax, semantic, or ABI changes.
- 2026-12-16: Float choice payloads now have direct IR and compile-link-run coverage through heterogeneous custom
  choices and built-in `Maybe<Float32>` and `Maybe<Float64>`. Construction, empty variants, exhaustive switches, and
  typed payload bindings preserve both Float widths without syntax, semantic, or ABI changes.
- 2026-12-17: Float control-flow values now have direct IR and compile-link-run coverage through ternary expressions,
  final `if` and `switch` merges, and branch-driven mutable assignment. LLVM PHIs and storage preserve `Float32` and
  `Float64` without syntax, semantic, or ABI changes.
- 2026-12-17: Float loop-carried values now have direct IR and compile-link-run coverage through `while`, `repeat`, and
  `recur`. Mutable loop storage and stack-safe recurrence PHIs preserve `Float32` and `Float64` without syntax,
  semantic, or ABI changes.
- 2026-12-17: Direct-final `Float32` task awaits and `Float64` thread joins now have IR and compile-link-run coverage.
  A corrected immutable-binding path retains Float SSA values directly; typed result storage, synchronization, load,
  destruction, and return ordering use the existing concurrency ABI without syntax or semantic changes.
- 2026-12-17: Nested `Float32` tasks and `Float64` threads now have IR and compile-link-run coverage across two
  synchronization boundaries. Each boundary preserves typed capture and result storage, handle destruction, and
  forwarding through the unchanged concurrency ABI.
- 2026-12-17: `Unit` functions now support final `recur` through the existing recurrence-header and shared-backedge
  CFG. Terminal `unit` arms emit `ret void`; a one-million-step linked run and IR checks prove stack-safe iteration
  without a recursive call. No syntax, semantic, or ABI change was introduced.
- 2026-12-17: Guaranteed tail calls already preserve scalar-payload choice returns. Exact IR checks pin an aggregate
  `musttail call` immediately followed by the matching aggregate `ret`; linked execution validates both tags and
  payloads through caller-side switching. No compiler, syntax, semantic, or ABI change was required.
- 2026-12-17: Recurrence-local records already finalize direct owned DynamicArray fields before the shared backedge.
  Recur arguments evaluate first, then the field descriptor is deallocated and zeroed; 10,000 linked iterations and
  direct IR checks prove the existing path. No compiler, syntax, semantic, or ABI change was required.
