# ADR-0004: Concurrency Runtime Lowering Contract

## Status
Accepted

## Context

`task`, `thread`, `await`, and `.join()` are parsed and semantically checked, but the backend does not yet have a
runtime representation for concurrent execution. Lowering these constructs directly to ad hoc LLVM would hide
ownership, result storage, and cleanup costs, which conflicts with Orison's explicit systems model.

## Decision

Concurrency lowering will target a small runtime ABI whose handles are opaque LLVM `ptr` values. Generated code remains
responsible for typed result storage, environment layout, entry thunks, and cleanup policy; the runtime only owns
scheduling/execution handles.

The initial runtime ABI model is:

- `__orison_thread_spawn(ptr entry, ptr environment, ptr result_storage, i64 result_size, ptr cleanup) -> ptr`
- `__orison_thread_join(ptr handle) -> void`
- `__orison_task_spawn(ptr entry, ptr environment, ptr result_storage, i64 result_size, ptr cleanup) -> ptr`
- `__orison_task_await(ptr handle) -> void`
- `__orison_concurrency_handle_destroy(ptr handle) -> void`
- `__orison_concurrency_spawn_failed() -> void`

The compiler will recover the typed result by loading from the explicit result storage after `join` or `await`
completes. This keeps the runtime ABI finite and untyped while preserving compiler-owned type, ownership, and
drop/cleanup decisions.

## Consequences

- `thread` and `task` can share most lowering machinery: environment allocation, result storage allocation, thunk
  emission, handle binding, and cleanup scheduling.
- `.join()` and `await` are synchronization operations first; result materialization remains an ordinary typed load.
- The runtime is implemented in C++ while exporting a stable C ABI; it does not know Orison source types.
- Module prelude emission declares only the concurrency runtime symbols requested by lowering and deduplicates them in
  first-use order.
- Lowering planning records each concurrency expression's operation kind, deterministic thunk symbol, inferred lowered
  result type, and semantic captures before any runtime call or thunk IR is emitted.
- The concurrency plan carries concrete LLVM type strings, field indexes, and target-sized byte counts for capture
  environments plus result storage.
- Semantic analysis retains one concurrency-capture record per source occurrence, including the owning concurrency
  expression's source line. Lowering selects captures by expression kind and exact owner line, then converts those
  occurrences into one environment field per captured binding in first-use order. Cleanup planning uses the same
  owner-specific deduplicated field layout.
- Nested concurrency expressions retain one active capture context per crossed task/thread boundary. A reference from
  an inner body to an outer binding records both the direct inner capture and each required transitive outer capture,
  while bindings declared inside an outer body remain local to that outer thunk.
- Scalar `thread` bindings can now lower their capture environment allocation, result storage allocation, capture
  stores, private entry thunk, and runtime spawn call shape with the planned result byte size. The thunk loads captures
  from the environment, lowers the final scalar body expression, and writes the result into compiler-owned result
  storage.
- Scalar `.join()` expressions can now lower by calling `__orison_thread_join(handle)` and loading the typed value from
  compiler-owned result storage.
- Successfully joined scalar thread handles are destroyed immediately after the typed result is loaded.
- Abandoned scalar thread handles that reach a normal lowered function return without `.join()` are destroyed before the
  return is emitted. The compiler does not materialize a result value for abandoned handles.
- Abandoned scalar thread and task handles also clean before guaranteed tail calls. Runtime destruction synchronizes an
  unfinished handle before freeing it, and lowering emits that destruction before the final LLVM `musttail` instruction.
- Scalar thread spawn results are checked for `null` immediately after the runtime call. A null result branches to
  `__orison_concurrency_spawn_failed()` followed by `unreachable`; only the non-null continuation binds the handle for
  later join or abandoned-handle cleanup.
- Scalar `task` bindings now reuse the thread lowering machinery for capture environment allocation, result storage
  allocation, entry thunk emission, spawn failure checks, and abandoned-handle cleanup.
- Task and thread entry thunks lower straight-line body prefixes through the shared statement-block lowerer before
  storing the final value. The admitted prefixes are local `let`, local `var`, assignment, and call statements.
  Semantic expression summaries provide result types when the final value is a thunk-local binding.
- Nested scalar task/thread bindings lower as body prefixes. Nested entry and cleanup definitions, generated symbols,
  capture environments, result storage, and synchronization calls propagate from the inner lowering session into the
  enclosing module. Semantic expression summaries retain each nested result type for outer planning.
- A binding declared inside an outer concurrency body is captured only by an inner concurrency expression that uses it.
  The binding is computed in the outer thunk and stored into the inner environment; it is not added to the outer
  environment.
- Mixed task/thread nesting lowers in both directions. The module requests both runtime symbol families, generated
  symbol names retain the enclosing thunk identity, and semantic capture validation applies the marker rule for every
  crossed boundary. A `Shareable`-only value still fails when any crossed boundary is a thread.
- Unit-valued mixed nesting uses null result storage and zero result bytes at both producer boundaries. An outer task
  or thread thunk destroys each abandoned inner handle before its own `ret void`; runtime destruction synchronizes the
  inner producer without source-level `await` or `.join()`.
- A terminating guard-failure branch cleans its concurrency bindings without consuming the success-path binding state.
  Normal guard completion therefore retains abandoned inner handles for cleanup before the outer thunk returns.
- Terminating `if` and `switch` branches likewise isolate concurrency cleanup from continuing branches. The merge keeps
  the continuing branch state, so abandoned inner handles remain live until automatic outer-thunk cleanup.
- Continuing `if` and `switch` branches may consume different concurrency handles. Merge blocks represent each
  divergent handle with a pointer PHI, selecting `null` on consumed paths and the live handle on unconsumed paths.
  Automatic cleanup can then safely destroy the merged handle without a path-specific double destroy or leak.
- Short-circuit `and` and `or` expressions apply the same merge model when right-hand evaluation consumes a handle.
  The skipped predecessor contributes the live handle and the evaluated predecessor contributes `null`.
- Nested short-circuit expressions compose that model recursively. An inner live/null handle PHI becomes an incoming
  value for the outer handle PHI, and automatic cleanup destroys only the final merged handle.
- Short-circuit expressions inside either ternary arm compose with the ternary merge. The logical live/null handle PHI
  becomes the selected arm's incoming handle, while the opposite arm contributes its unchanged live handle.
- Boolean literals report source type `Bool`, allowing unannotated local bindings to infer ternary results that combine
  a Boolean literal arm with a short-circuit concurrency expression arm.
- Short-circuit handle merges used as `if` or `switch` conditions seed every continuing statement branch with the
  condition's merged handle. Post-branch automatic cleanup retains that handle without resurrecting its original value.
- Short-circuit handle merges used as `guard` conditions also seed both exits. Terminating failure cleanup and normal
  continuation cleanup each destroy the condition's merged live/null handle on their exclusive runtime path.
- `while` and `repeat` conditions may skip a live handle on an early test and consume it on the terminating test. The
  condition PHI is evaluated on each test, and loop-exit cleanup destroys only the final live/null result.
- Loop exits merge the ordinary condition-false concurrency state with every `break` edge. This is required for
  `repeat`, whose initial body can reach `break` before the condition PHI exists. A `continue` edge returns to the
  condition without creating an exit state, preserving the live handle for the next condition evaluation.
- Nested loops collect `break` snapshots only in the innermost active loop. An inner exit's merged state can feed an
  outer `break`, while inner predecessors never appear directly in the outer exit PHI. Inner and outer `continue`
  edges likewise target their own condition blocks.
- Active handles entering `while` or `repeat` use compiler-owned pointer stack slots for loop-carried state. Each
  syntactic loop's slots are allocated once in the function entry block and initialized when control enters that loop.
  Lowering reloads them at condition and body entry, then stores the current live/null handle before condition
  transitions, `continue`, and fallthrough backedges. A consumed handle therefore remains `null` on later iterations
  instead of restoring its pre-loop SSA value. Nested loop entry reuses its fixed slots rather than extending the stack
  on each enclosing iteration. Generated task and thread entry functions allocate their own slots, independent of
  the spawning function.
- Unannotated task and thread bindings in `while` and `repeat` use the same semantic result lookup as spawn
  planning. The expression kind and source line identify the result. `Unit` lowers to `void`, not a result buffer.
- For scalar container elements, an immutable snapshot of a `for` item retains its element type for task and
  thread capture. Direct capture of the mutable iteration binding remains invalid. Fixed-array unrolling reuses
  entry buffers and the generated entry and cleanup functions by spawn statement within each enclosing function.
  Only the first emission assigns a symbol ordinal and registers definitions. Each iteration writes fresh captures
  and creates a distinct handle. Different statements never share buffers or thunks, even when worker types match.
- Each spawn statement covered by loop-local worker cleanup gets its own entry-block capture and result storage.
  An explicit await or join, or automatic cleanup, completes the worker before its storage is reused. Capture
  stores and spawning still run each iteration. Unit results still use null storage. Statements outside this
  cleanup path retain spawn-site allocation.
- Loop entry records the number of active thread and task bindings. On `break` and `continue`, cleanup starts
  at the innermost loop's boundary. Normal block fallthrough cleans only workers introduced by that block.
  Function returns retain function-wide cleanup. All paths skip already destroyed handles.
- Scalar `await` expressions for lowered task bindings call `__orison_task_await(handle)`, load the typed result from
  compiler-owned result storage, and destroy the handle after the load.
- Float task and thread results use the same compiler-owned typed storage. `Float32` tasks use 4-byte result buffers;
  `Float64` threads use 8-byte result buffers. Synchronization precedes the typed load and handle destruction.
- Nested Float tasks and threads retain that representation at each boundary. The enclosing thunk synchronizes with
  the inner handle, loads and forwards the typed value, then the caller synchronizes with the outer handle.
- Semantic expression inference now preserves the result type of `await` when it appears inside a larger expression,
  not only as a final standalone statement. Nested task lowering therefore supports scalar compositions such as
  `outer_value + await inner`; the generated thunk awaits, loads, destroys the inner handle, and emits the arithmetic
  before storing the outer result.
- Ternary arms lower from the same concurrency-binding snapshot. When only one arm awaits a task, the merge block
  represents that task handle with a pointer PHI selecting `null` for the consumed path and the live handle for the
  other path. Existing null-safe automatic cleanup then destroys only the handle left live at runtime.
- Concurrency plans and bindings retain the semantic result source type alongside its lowered LLVM type. Source-type
  queries use that exact type for `await`, allowing unannotated locals to infer composed comparison, direct-call, and
  ternary results without reconstructing nominal or alias identity from LLVM types.
- `async function` lowering is currently a narrow backend admission rule for scalar task/await bodies; it does not yet
  model a distinct async function ABI, suspension, cancellation, or executor integration.
- A minimal pthread-backed runtime archive now provides the accepted concurrency ABI during host linking. Destroying an
  unjoined or unawaited handle joins before freeing the opaque handle so compiler-owned stack result/environment storage
  cannot outlive a still-running runtime thread.
- Direct runtime ABI smoke coverage now verifies thread join result transfer, task await result transfer, destroy after
  synchronization, and abandoned-handle destroy waiting behavior.
- The runtime now honors the optional spawn cleanup callback by invoking it with the environment pointer after entry
  completion, and also on spawn setup failure before returning `null`.
- Direct runtime ABI smoke coverage uses a test-only thread-create failure seam to deterministically verify cleanup on
  spawn setup failure.
- Lowering now emits deterministic private cleanup thunks for captured task/thread environments and passes those thunks
  through the runtime cleanup slot; the current thunk body is intentionally empty until owned capture drop lowering
  exists.
- Concurrency plans now record cleanup drop candidates for non-scalar captured environment fields so future owned-capture
  cleanup lowering has explicit field metadata without changing the runtime ABI.
- Module-wide cleanup planning now mirrors nested thunk scopes. Each scope owns an independent concurrency ordinal,
  nested cleanup symbols use the generated enclosing thunk identity, and each cleanup contains only the owned capture
  candidates assigned to that boundary. Cleanup call emission remains disabled until semantic authorization and ABI
  declarations are proven for the nested plans.
- Non-empty concurrency cleanup plans require semantic owned-cleanup authorization. Readiness correlation applies one
  type-level authorization and its emitted ABI declaration to every matching boundary-local action while retaining a
  distinct authorization result for each generated cleanup thunk. Declaration-only metadata cannot make readiness
  succeed, and normal cleanup call emission remains disabled without the existing explicit authorization options.
- Source-backed IR coverage now proves nested cleanup-thunk composition under explicit semantic test authorization.
  The outer thunk addresses both fields in its two-field environment, while the inner thunk addresses its sole field
  in a separate one-field environment; all calls target the same authorized concrete cleanup definition. Normal
  cleanup emission remains unchanged.
- The complete explicitly authorized nested-cleanup module passes LLVM parsing and verification. Each task spawn passes
  its exact boundary-local cleanup thunk through the runtime ABI cleanup slot: the outer spawn uses the outer cleanup,
  and the inner spawn uses the cleanup derived from the generated outer thunk identity.
- Paired normal-options coverage proves the same nested module retains both cleanup thunks and their boundary-local
  candidate metadata while readiness remains blocked and no concrete owned-cleanup definition or call is emitted. The
  metadata-only module also passes LLVM verification.
- Target layout now resolves named record LLVM types through the lowering context, allowing aggregate capture
  environments to report concrete byte sizes when their record field layouts are known.
- Scalar task/thread lowering now has smoke coverage for record result storage, including context-sized `%record.*`
  result buffers passed through the runtime ABI.
- Record-valued task lowering now has checked-in compile, link, and execution coverage. The compiler stores the record
  in typed result storage, the runtime remains source-type-agnostic, and `await` restores the record for ordinary field
  access without changing the runtime ABI.
- Record-valued thread lowering now has matching compile, link, and execution coverage. `.join()` restores the typed
  record from compiler-owned result storage, and both fields remain available to ordinary expression lowering.
- Named `%record.Pair` results also cross two nested task or thread boundaries. Each boundary resolves the same nominal
  layout and owns an 8-byte typed result buffer; the enclosing thunk forwards the synchronized aggregate into its own
  result storage.
- Scalar-payload choice results also cross two nested task or thread boundaries. Each boundary owns an 8-byte
  `{ i32, i32 }` result buffer; the enclosing thunk forwards the synchronized tag and payload together before the
  caller reconstructs the selected variant.
- Distinct-layout scalar-payload choices also cross two nested task or thread boundaries. Each boundary owns an 8-byte
  `{ i32, [4 x i8] }` result buffer; the enclosing thunk forwards the tag and erased payload bytes together before the
  caller reconstructs the selected `Bool` or `UInt32` payload.
- The checked-in record task and thread examples now also capture an outer scalar. IR coverage pins the scalar capture
  environment, thunk-side load, record construction, typed result store, synchronization, and typed record load; linked
  execution validates the complete composition.
- Scalar-payload choice results now cross task and thread synchronization through the same compiler-owned result
  storage. Lowering infers unique payload-compatible choice constructors, preserves the nonzero variant tag and scalar
  payload in `{ i32, i32 }`, and passes the existing 8-byte result size to the unchanged runtime ABI.
- Choices with distinct scalar payload layouts now cross the same task and thread boundary as
  `{ i32, [4 x i8] }`. The task copies a captured `UInt32` and the thread copies a captured `Bool` into erased payload
  bytes; result storage preserves both forms through synchronization and switch lowering reconstructs each source type.
- Fixed `Array<UInt32, 2>` results now cross task and thread boundaries as inline `[2 x i32]` values. Compiler-owned
  result storage uses the target-layout size of 8 bytes, while the runtime ABI remains source-type-agnostic.
- Fixed `Array<UInt32, 2>` results also cross two nested task or thread boundaries. Each boundary owns an 8-byte typed
  result buffer; the enclosing thunk synchronizes with the inner handle, loads `[2 x i32]`, and stores that value into
  its own result buffer.
- Nested `Array<Array<UInt32, 2>, 2>` results now cross the same boundaries as inline `[2 x [2 x i32]]` values.
  Recursive construction and target sizing produce 16-byte compiler-owned result storage without runtime ABI changes.
- Fixed `Array<Pair, 2>` results now preserve named `%record.Pair` elements inside `[2 x %record.Pair]`. Recursive
  record and array construction produces 16-byte compiler-owned result storage without runtime ABI changes.
- `Batch` record results containing `[2 x i32]` plus an `i32` scalar now use a 12-byte `%record.Batch` layout. Nested
  construction and field/index reads compose through compiler-owned result storage without runtime ABI changes.
- Choice results carrying `Array<UInt32, 2>` preserve the tag and aggregate payload in `{ i32, [8 x i8] }`. Typed
  payload erasure and reconstruction compose through 12-byte compiler-owned result storage without runtime ABI changes.
- Choice results carrying named `Pair` records preserve `%record.Pair` through the same `{ i32, [8 x i8] }` layout.
  Target-layout resolution and typed record reconstruction compose without runtime ABI changes.
- Fixed-arity choice variants with two `UInt32` payloads cross task and thread boundaries through the same
  `{ i32, [8 x i8] }` layout. Lowering packs the fields into `{ i32, i32 }`, preserves the 12-byte result storage,
  and reconstructs both switch bindings after synchronization without runtime ABI changes.
- Mixed-layout choice variants with `UInt32` and `Bool` payloads also use `{ i32, [8 x i8] }`. Lowering packs the
  fields into `{ i32, i1 }`, preserves target padding through payload erasure, and reconstructs both typed bindings.
- Aggregate-plus-scalar choice variants pack `Array<UInt32, 2>` and `UInt32` into `{ [2 x i32], i32 }`. The choice
  expands to `{ i32, [12 x i8] }`, uses 16-byte result storage, and reconstructs both payload fields after synchronization.
- Named-record-plus-scalar choice variants pack `Pair` and `UInt32` into `{ %record.Pair, i32 }`. The choice retains
  `{ i32, [12 x i8] }` and 16-byte result storage while restoring typed record fields and the scalar marker.
- Concrete `Result<UInt32>` choice values specialize `Success(left: T, right: T)` to `{ i32, i32 }`, retain
  `{ i32, [8 x i8] }` and 12-byte result storage, and emit the concrete `Result_UInt32_` implementation symbol.
- Concrete `Result<Array<UInt32, 2>>` choice values specialize the same fields to
  `{ [2 x i32], [2 x i32] }`, retain `{ i32, [16 x i8] }` and 20-byte result storage, and emit the concrete
  `Result_Array_UInt32__2__` implementation symbol.
- Concrete `Result<Array<Array<UInt32, 2>, 2>>` choice values recursively specialize the same fields to
  `{ [2 x [2 x i32]], [2 x [2 x i32]] }`, retain `{ i32, [32 x i8] }` and 36-byte result storage, and emit the
  concrete `Result_Array_Array_UInt32__2___2__` implementation symbol.
- Concrete `Result<Array<Pair, 2>>` choice values compose named records and fixed arrays as
  `{ [2 x %record.Pair], [2 x %record.Pair] }`, retain `{ i32, [32 x i8] }` and 36-byte result storage, and emit the
  concrete `Result_Array_Pair__2__` implementation symbol.
- Concrete `Result<Batch>` choice values compose records containing fixed arrays as
  `{ %record.Batch, %record.Batch }`, where `%record.Batch` is `{ [2 x i32], i32 }`; they use
  `{ i32, [24 x i8] }`, 28-byte result storage, and the concrete `Result_Batch_` implementation symbol.
- Concrete `Result<Batch>` choice values also compose records containing fixed arrays of named records as
  `{ %record.Batch, %record.Batch }`, where `%record.Batch` is `{ [2 x %record.Pair], i32 }`; they use
  `{ i32, [40 x i8] }`, 44-byte result storage, and preserve the concrete `Result_Batch_` implementation symbol.
- Concrete `Result<Batch>` choice values recursively compose records containing nested fixed arrays of named records
  as `{ %record.Batch, %record.Batch }`, where `%record.Batch` is `{ [2 x [2 x %record.Pair]] }`; they use
  `{ i32, [64 x i8] }`, 68-byte result storage, and preserve the concrete `Result_Batch_` implementation symbol.
- Cleanup thunks now lower cleanup-candidate environment fields to deterministic field addresses, providing the
  insertion point for future owned-capture drop emission while still emitting no drops today.
- Cleanup candidate plans now include deterministic type-specific drop symbol names; cleanup thunks document those
  planned symbols but do not call them until drop semantics are accepted.
- Module prelude emission has an explicit drop-declaration seam for future `__orison_owned_cleanup.<Type>` declarations, but
  planned declarations are disabled by default and current concurrency lowering does not request them.
- LLVM IR emission now collects cleanup-candidate drop declarations as disabled metadata before prelude emission, so
  needed `__orison_owned_cleanup.<Type>` symbols are discoverable end-to-end without changing emitted IR.
- Lowering metadata scans now share a syntax traversal helper so runtime-symbol discovery and disabled drop-declaration
  discovery walk expressions consistently.
- Planned drop declarations now retain the source type and concurrency expression line where the future drop need was
  discovered, while still emitting no drop ABI by default.
- Lowering now separates cleanup-site planned drop actions from deduped drop declaration metadata, so each captured
  environment field keeps its own future drop insertion metadata while module prelude declaration planning remains
  one-entry-per-drop-symbol.
- Each concurrency cleanup thunk now also carries a metadata-only drop cleanup plan containing the per-field planned
  drop actions for that thunk; cleanup thunk IR still only emits field-address setup and comments, not drop calls.
- Drop cleanup plans now model drop-call emission eligibility explicitly. Cleanup thunk calls can only be authorized by
  matching every planned drop action to an enabled planned drop declaration, and the default path remains metadata-only
  until ownership/drop semantics are accepted.
- Drop readiness reporting now includes a compact blocker report derived from the same snapshot as the readiness summary
  and relation reports, listing blocked cleanup count plus semantic-lowering and missing-declaration blockers without
  changing normal lowering behavior. Direct smoke coverage pins blocker report formatting while pipeline smoke verifies
  typed blocker summary state rendered at the consumer edge.
- Drop cleanup authorization reports now split semantic-lowering blockers into unresolved semantic drops versus
  source-drop-lowering-not-accepted blockers. This lets parsed/proven source-derived drop candidates reduce the
  semantic uncertainty in reports while normal lowering still emits no drop declarations or calls.
- Drop readiness source-correlation reporting is pipeline-owned; it combines semantic planned-drop sites with lowering
  cleanup actions. It traces cleanup action source type/capture metadata back to semantic owner/drop-site
  status and emitted-declaration status without changing generated IR.
  The source-correlation formatter lives in a dedicated pipeline report component so compile orchestration does not own
  report matching and rendering policy, and direct smoke coverage pins its matching behavior independently from the
  full compile pipeline. Pipeline smoke coverage verifies typed snapshot state rendered as source-correlation text at
  the consumer edge.
- Direct smoke coverage now pins drop readiness relation report formatting independently from the full compile
  pipeline, including empty, blocked, authorized, and multi-action cleanup states. Pipeline smoke verifies typed
  snapshot state rendered as relation text at the consumer edge.
- Direct smoke coverage now pins drop cleanup authorization report formatting independently from the full compile
  pipeline, including unresolved semantic blockers, source-lowering gates, authorized cleanups, and multi-action blocked
  cleanups. Pipeline smoke verifies cleanup authorization reporting is wired and populated from fixture metadata.
- Direct smoke coverage now pins drop readiness snapshot and summary report formatting independently from the full
  compile pipeline, including empty, blocked, authorized, and mixed readiness states. Pipeline smoke verifies typed
  snapshot and summary state rendered at the consumer edge.
- Driver smoke now treats drop-readiness and drop-cleanup report commands as CLI wiring checks, asserting successful
  command execution plus representative report fragments while dedicated formatter smokes own exact rendering.
- `examples/concurrency_task_main.or` is the checked-in runnable smoke source for the current scalar task runtime path.
- `examples/concurrency_record_task_main.or` is the checked-in runnable smoke source for record-valued task result
  transfer through compiler-owned storage.
- `examples/concurrency_record_thread_main.or` is the checked-in runnable smoke source for record-valued thread result
  transfer through compiler-owned storage.
- `examples/concurrency_choice_task_main.or` and `examples/concurrency_choice_thread_main.or` are the checked-in
  runnable smoke sources for scalar-payload choice result transfer.
- `examples/concurrency_distinct_choice_task_main.or` and
  `examples/concurrency_distinct_choice_thread_main.or` cover erased distinct-layout scalar payload transfer.
- `examples/concurrency_array_task_main.or` and `examples/concurrency_array_thread_main.or` cover inline fixed-array
  result transfer and indexed reads after synchronization.
- `examples/concurrency_nested_array_task_main.or` and `examples/concurrency_nested_array_thread_main.or` cover
  recursive fixed-array result transfer and two-level indexed reads after synchronization.
- `examples/concurrency_record_array_task_main.or` and `examples/concurrency_record_array_thread_main.or` cover fixed
  arrays of named records and indexed field reads after synchronization.
- `examples/concurrency_array_field_record_task_main.or` and
  `examples/concurrency_array_field_record_thread_main.or` cover named records containing fixed arrays plus scalars.
- `examples/concurrency_array_choice_task_main.or` and `examples/concurrency_array_choice_thread_main.or` cover erased
  fixed-array choice payload transfer and typed switch-case reconstruction.
- `examples/concurrency_record_choice_task_main.or` and `examples/concurrency_record_choice_thread_main.or` cover
  erased named-record choice payload transfer and typed switch-case reconstruction.
- `examples/concurrency_multi_payload_choice_task_main.or` and
  `examples/concurrency_multi_payload_choice_thread_main.or` cover erased fixed-arity multi-payload choice transfer.
- `examples/concurrency_mixed_payload_choice_task_main.or` and
  `examples/concurrency_mixed_payload_choice_thread_main.or` cover mixed-layout multi-payload choice transfer.
- `examples/concurrency_aggregate_scalar_choice_task_main.or` and
  `examples/concurrency_aggregate_scalar_choice_thread_main.or` cover aggregate-plus-scalar choice transfer.
- `examples/concurrency_record_scalar_choice_task_main.or` and
  `examples/concurrency_record_scalar_choice_thread_main.or` cover named-record-plus-scalar choice transfer.
- `examples/concurrency_generic_choice_task_main.or` and `examples/concurrency_generic_choice_thread_main.or` cover
  concrete generic multi-payload choice transfer.
- `examples/concurrency_generic_aggregate_choice_task_main.or` and
  `examples/concurrency_generic_aggregate_choice_thread_main.or` cover concrete generic named-record multi-payload
  choice transfer.
- `examples/concurrency_generic_array_choice_task_main.or` and
  `examples/concurrency_generic_array_choice_thread_main.or` cover concrete generic fixed-array multi-payload choice
  transfer.
- `examples/concurrency_generic_nested_array_choice_task_main.or` and
  `examples/concurrency_generic_nested_array_choice_thread_main.or` cover concrete generic nested-array multi-payload
  choice transfer.
- `examples/concurrency_generic_record_array_choice_task_main.or` and
  `examples/concurrency_generic_record_array_choice_thread_main.or` cover concrete generic record-array multi-payload
  choice transfer.
- `examples/concurrency_generic_array_field_record_choice_task_main.or` and
  `examples/concurrency_generic_array_field_record_choice_thread_main.or` cover concrete generic record payloads
  containing fixed arrays.
- `examples/concurrency_generic_record_array_field_record_choice_task_main.or` and
  `examples/concurrency_generic_record_array_field_record_choice_thread_main.or` cover concrete generic record
  payloads containing fixed arrays of named records.
- `examples/concurrency_generic_nested_record_array_field_record_choice_task_main.or` and
  `examples/concurrency_generic_nested_record_array_field_record_choice_thread_main.or` cover concrete generic record
  payloads containing nested fixed arrays of named records.
- `examples/concurrency_thread_main.or` is the checked-in runnable smoke source for the current scalar thread runtime
  path.
- `examples/concurrency_nested_task_main.or` and `examples/concurrency_nested_thread_main.or` are checked-in runnable
  sources for transitive scalar capture, nested generated thunks, and nested synchronization.
- `examples/concurrency_nested_local_capture_task_main.or` and
  `examples/concurrency_nested_local_capture_thread_main.or` prove local-only inner capture ownership.
- `examples/concurrency_mixed_task_in_thread_main.or` and `examples/concurrency_mixed_thread_in_task_main.or` prove
  mixed runtime symbol composition and nested synchronization in both directions.
- `examples/concurrency_nested_array_result_task_main.or` and
  `examples/concurrency_nested_array_result_thread_main.or` prove typed fixed-array transfer through two result buffers.
- `examples/concurrency_nested_record_result_task_main.or` and
  `examples/concurrency_nested_record_result_thread_main.or` prove nominal record transfer through two result buffers.
- `examples/concurrency_nested_choice_result_task_main.or` and
  `examples/concurrency_nested_choice_result_thread_main.or` prove tagged scalar-payload transfer through two result
  buffers.
- `examples/concurrency_nested_distinct_choice_result_task_main.or` and
  `examples/concurrency_nested_distinct_choice_result_thread_main.or` prove erased distinct-layout scalar-payload
  transfer through two result buffers.
- Module emission now validates concurrency runtime prelude declarations plus generated task/thread entry and cleanup
  thunk symbols through the shared lowering module symbol registry before generated LLVM IR is accepted.
- `examples/concurrency_composed_await_ternary_left_main.or` and
  `examples/concurrency_composed_await_ternary_right_main.or` compile, link, and run both task-valued ternary outcomes.
  Their IR checks pin selected-branch synchronization, null/live handle joins, and automatic destruction of the
  unselected task handle. No source syntax or concurrency ABI changed.
- `examples/concurrency_await_if_true_main.or` and `examples/concurrency_await_if_false_main.or` compile, link, and run
  both Boolean task outcomes as direct `if` conditions. Their IR checks pin await, result load, consumed-handle
  destruction, and conditional branch order. No source syntax or concurrency ABI changed.
- `examples/concurrency_await_guard_continue_main.or` and `examples/concurrency_await_guard_return_main.or` compile,
  link, and run direct Boolean task results as `guard` conditions. Their IR checks pin synchronization and consumed-
  handle destruction before continuation or early return. No source syntax or concurrency ABI changed.
- `examples/concurrency_await_switch_match_main.or` and `examples/concurrency_await_switch_default_main.or` compile,
  link, and run direct scalar task results as `switch` subjects. Their IR checks pin synchronization and consumed-
  handle destruction before matched/default dispatch. No source syntax or concurrency ABI changed.
- `examples/concurrency_await_fixed_array_index_main.or` compiles, links, and runs a direct `UInt64` task result as a
  fixed-array index. Prelude discovery now infers unannotated array-literal local types, keeping bounds-failure symbol
  declarations aligned with emitted checks. IR pins synchronization, cleanup, bounds checking, GEP, and element load.
- `examples/concurrency_await_fixed_array_index_out_of_bounds_main.or` proves the paired failure path. The consumed task
  handle is destroyed before the fixed-array bounds branch, and index `2` against length `2` reaches the runtime bounds
  abort with deterministic host exit code `134`.
- `examples/concurrency_await_fixed_array_assignment_index_main.or` compiles, links, and runs a direct `UInt64` task
  result as a fixed-array assignment index. IR pins single synchronization and result evaluation, consumed-handle
  destruction, bounds checking, indexed addressing, and the final element store.
- `examples/concurrency_await_fixed_array_assignment_index_out_of_bounds_main.or` proves the paired assignment failure
  path. The consumed task handle is destroyed before bounds dispatch, the element store remains confined to the
  in-bounds block, and runtime execution exits with code `134` through the bounds abort.
- `examples/concurrency_await_dynamic_array_index_main.or` compiles, links, and runs a direct `UInt64` task result as a
  `DynamicArray<UInt32>` read index. IR pins task cleanup, descriptor-length bounds checking, data addressing, element
  loading, and automatic DynamicArray deallocation before return.
- `examples/concurrency_await_dynamic_array_index_out_of_bounds_main.or` proves the paired failure path. Task cleanup
  precedes descriptor inspection and bounds dispatch; index `2` against runtime length `2` aborts before the isolated
  in-bounds element-address and load block, producing host exit code `134`.
- `examples/concurrency_await_dynamic_array_assignment_index_main.or` compiles, links, and runs a direct `UInt64` task
  result as a `DynamicArray<UInt32>` assignment index. IR pins task cleanup, descriptor-length bounds checking, one
  indexed store, readback, and automatic DynamicArray deallocation before return.
- `examples/concurrency_await_dynamic_array_assignment_index_out_of_bounds_main.or` proves the paired assignment
  failure path. Task cleanup precedes descriptor-length bounds dispatch, index `2` against runtime length `2` aborts,
  and the target element store remains isolated in the unexecuted in-bounds block.
- `examples/concurrency_await_dynamic_array_record_field_index_main.or` composes a scalar task result with an owned
  `DynamicArray<UInt32>` record field. The generated path projects the field, consumes the task, checks the descriptor
  length, loads the selected element, and automatically cleans the aggregate-owned descriptor before return.
- `examples/concurrency_await_dynamic_array_record_field_index_out_of_bounds_main.or` proves the paired failure path.
  Field projection and task cleanup precede descriptor-length bounds dispatch; index `2` against runtime length `2`
  aborts before the isolated data projection, element address, and load block.
- `examples/concurrency_await_dynamic_array_nested_record_field_index_main.or` composes a scalar task result with an
  owned `DynamicArray<UInt32>` reached through two record projections. The generated path consumes the task, loads the
  selected scalar, and invokes recursive outer-to-inner aggregate cleanup before return.
- `examples/concurrency_await_dynamic_array_nested_record_field_index_out_of_bounds_main.or` proves the paired nested
  failure path. Both record projections and task cleanup precede descriptor-length bounds dispatch; index `2` aborts
  before data projection, element addressing, or loading.
- `examples/concurrency_await_dynamic_array_record_field_assignment_index_main.or` uses a scalar task result as the
  assignment index of an owned `DynamicArray<UInt32>` record field. IR preserves task cleanup, descriptor bounds,
  indexed storage, readback, and aggregate-owned descriptor cleanup.
- `examples/concurrency_await_dynamic_array_record_field_assignment_index_out_of_bounds_main.or` proves the paired
  assignment failure path. Field projection and task cleanup precede descriptor-length bounds dispatch, while the
  target element store remains isolated in the unexecuted in-bounds block.
- `examples/concurrency_await_dynamic_array_nested_record_field_assignment_index_main.or` uses a scalar task result as
  the assignment index of an owned `DynamicArray<UInt32>` reached through two record projections. IR preserves task
  cleanup, descriptor bounds, indexed storage, readback, and recursive outer-to-inner aggregate cleanup.
- `examples/concurrency_await_dynamic_array_nested_record_field_assignment_index_out_of_bounds_main.or` proves the
  paired nested assignment failure path. Both record projections and task cleanup precede descriptor-length bounds
  dispatch, while the target element store remains isolated in the unexecuted in-bounds block.
- `examples/concurrency_await_dynamic_array_push_value_main.or` uses a scalar task result as a
  `DynamicArray<UInt32>.push()` argument. Task synchronization and handle cleanup precede append growth, element
  storage, descriptor update, readback, and automatic array cleanup.
- `examples/concurrency_await_dynamic_array_record_field_push_value_main.or` uses a scalar task result as the appended
  value of a `DynamicArray<UInt32>` record field. Receiver projection precedes synchronization; task cleanup precedes
  growth, field-descriptor writeback, readback, and enclosing-record cleanup.
- `examples/concurrency_await_dynamic_array_nested_record_field_push_value_main.or` extends awaited append through two
  record projections. The nested descriptor receives growth writeback and readback while cleanup remains rooted at the
  outer record and delegates through the inner record.
- Aggregate-field awaited append retains existing safety gates. Immutable record roots fail before task/append IR, and
  a field transferred through an accepted choice constructor reports use-after-move before append IR.
- `examples/concurrency_await_dynamic_array_indexed_record_field_push_value_main.or` composes awaited append through a
  fixed-array record element. Indexed projection precedes synchronization; task cleanup precedes descriptor growth,
  writeback, readback, and recursive cleanup of every array element.
- `examples/concurrency_await_dynamic_array_runtime_indexed_record_field_push_value_main.or` selects that record
  element through a runtime `UInt64`. Fixed-array bounds checks guard append and readback projections, while task
  synchronization, descriptor writeback, and enclosing cleanup retain their prior ordering.
- `examples/concurrency_await_dynamic_array_runtime_indexed_record_field_push_value_out_of_bounds_main.or` proves the
  paired receiver failure path. Selection index `2` against length `2` reaches the fixed-array bounds abort before task
  synchronization, DynamicArray growth, descriptor writeback, or readback.
- `examples/concurrency_await_dynamic_array_nested_runtime_indexed_record_field_push_value_main.or` composes awaited
  append through `holder.groups[row].buckets[column].values`. Independent row and column bounds checks precede task
  synchronization; writeback, readback, and `Holder`-to-`Group`-to-`Bucket` cleanup complete successfully.
- `examples/concurrency_await_dynamic_array_nested_runtime_indexed_record_field_push_value_outer_out_of_bounds_main.or`
  proves the outer failure path. Row index `2` against length `2` aborts before `Group` projection, column bounds,
  synchronization, DynamicArray growth, descriptor writeback, or readback.
- `examples/concurrency_await_dynamic_array_nested_runtime_indexed_record_field_push_value_inner_out_of_bounds_main.or`
  proves the inner failure path. Valid row projection reaches column index `2`, which aborts before `Bucket` projection,
  synchronization, DynamicArray growth, descriptor writeback, or readback.
- `examples/concurrency_await_dynamic_array_owned_record_push_value_main.or` moves an awaited `Payload` task result
  into `DynamicArray<Payload>`. Typed result storage, handle cleanup, aggregate append, field readback, initialized-
  element cleanup, and descriptor deallocation all compile, link, and run.
- `examples/concurrency_await_dynamic_array_nested_owned_record_push_value_main.or` moves an awaited `Payload`
  containing an owned `DynamicArray<UInt32>` into `DynamicArray<Payload>`. The task constructs the inner descriptor,
  transfers it through 24-byte typed result storage, and supports scalar readback through both checked descriptors.
  Recursive inner cleanup remains delegated to the outer initialized-element cleanup walk, and both descriptor
  allocations are released during linked execution.
- `examples/concurrency_await_dynamic_array_nested_owned_record_push_value_inner_out_of_bounds_main.or` proves the
  inner descriptor failure path. Outer index `0` reaches the record field; inner index `1` against length `1` aborts
  before inner data projection, element addressing, or scalar loading.
- `examples/concurrency_await_dynamic_array_nested_owned_record_push_value_outer_out_of_bounds_main.or` proves the
  outer descriptor failure path. Outer index `1` against length `1` aborts before record-element addressing, field
  projection, or inner descriptor loading.
- `examples/concurrency_await_dynamic_array_nested_owned_record_push_value_runtime_indexed_main.or` proves runtime-
  selected nested readback. Distinct `UInt64` bindings drive the outer and inner descriptor checks and element
  addresses, scalar readback returns `47`, and recursive cleanup remains unchanged.
- `examples/concurrency_await_dynamic_array_nested_owned_record_push_value_runtime_indexed_inner_out_of_bounds_main.or`
  proves the runtime-selected inner failure path. Outer value `0` reaches the record field; inner value `1` exits with
  code `134` before inner data projection, element addressing, or scalar loading.
- `examples/concurrency_await_dynamic_array_nested_owned_record_push_value_runtime_indexed_outer_out_of_bounds_main.or`
  proves the runtime-selected outer failure path. Outer value `1` exits with code `134` before record-element
  addressing, field projection, or inner descriptor loading.
- `examples/concurrency_await_dynamic_array_nested_owned_record_runtime_indexed_assignment_main.or` proves runtime-
  selected scalar assignment through both descriptors. Both index values drive assignment bounds and element
  addresses, `53` is stored and read back through repeated checks, and recursive cleanup remains intact.
- `examples/concurrency_await_dynamic_array_nested_owned_record_runtime_indexed_assignment_inner_out_of_bounds_main.or`
  proves the inner assignment failure path. Outer value `0` reaches the inner descriptor; inner value `1` exits with
  code `134` before scalar element addressing or storage.
- `examples/concurrency_await_dynamic_array_nested_owned_record_runtime_indexed_assignment_outer_out_of_bounds_main.or`
  proves the outer assignment failure path. Outer value `1` exits with code `134` before record projection, inner
  descriptor inspection, or scalar storage.
- `examples/concurrency_await_dynamic_array_nested_owned_record_awaited_inner_assignment_index_main.or` composes a
  direct awaited `UInt64` with nested DynamicArray assignment. A valid outer projection precedes index synchronization
  and handle cleanup; inner bounds, scalar storage, readback, and recursive cleanup then complete successfully.
- `examples/concurrency_await_dynamic_array_nested_owned_record_awaited_inner_assignment_index_out_of_bounds_main.or`
  proves the paired failure path. Index synchronization and handle cleanup precede the inner bounds abort; scalar
  addressing and storage remain in the unexecuted in-bounds block.
- `examples/concurrency_await_dynamic_array_nested_owned_record_awaited_outer_assignment_index_main.or` composes a
  direct awaited `UInt64` as the outer assignment index. Synchronization and handle cleanup precede outer descriptor
  bounds, record projection, inner bounds, scalar storage, readback, and recursive cleanup.
- `examples/concurrency_await_dynamic_array_nested_owned_record_awaited_outer_assignment_index_out_of_bounds_main.or`
  proves the paired failure path. Synchronization and handle cleanup precede the outer bounds abort; record projection,
  inner descriptor bounds, and scalar storage remain in the unexecuted in-bounds continuation.
- `examples/concurrency_await_dynamic_array_nested_owned_record_awaited_assignment_indices_main.or` composes direct
  awaited `UInt64` values as both assignment indices. Outer synchronization and cleanup precede outer bounds and
  projection; inner synchronization and cleanup then precede inner bounds, storage, readback, and recursive cleanup.
- `examples/concurrency_await_dynamic_array_nested_owned_record_awaited_assignment_indices_inner_out_of_bounds_main.or`
  proves the paired inner failure. Both handles are consumed in left-to-right order before the inner bounds abort, and
  scalar addressing plus storage remain in the unexecuted inner in-bounds block.
- `examples/concurrency_await_dynamic_array_nested_owned_record_awaited_assignment_indices_outer_out_of_bounds_main.or`
  proves the paired outer failure. The outer handle is consumed before the first bounds abort; record projection, inner
  synchronization and handle cleanup, inner bounds, and scalar storage remain in the unexecuted continuation.
- `examples/concurrency_await_dynamic_array_nested_owned_record_awaited_read_indices_main.or` composes direct awaited
  `UInt64` values as both indices of a nested scalar read. Left-to-right synchronization and cleanup precede each
  descriptor check; scalar loading and recursive owned-element cleanup complete successfully.
- `examples/concurrency_await_dynamic_array_nested_owned_record_awaited_read_indices_inner_out_of_bounds_main.or`
  proves the paired inner read failure. Both handles are consumed in source order before the inner bounds abort, and
  inner data projection, scalar addressing, and loading remain in the unexecuted in-bounds block.
- `examples/concurrency_await_dynamic_array_nested_owned_record_awaited_read_indices_outer_out_of_bounds_main.or`
  proves the paired outer read failure. The outer handle is consumed before the first bounds abort; record projection,
  inner synchronization and cleanup, inner descriptor access, and scalar loading remain in the unexecuted continuation.
- `tests/fixtures/tail_call_combined_cleanup_run.or` proves guaranteed scalar tail returns compose with abandoned
  thread and task handles plus deferred cleanup. Tail-call arguments are evaluated first, both handles are destroyed
  in lexical order, deferred cleanup runs next, and `musttail` remains immediately before `ret`.
- Thread and task body lowering admits `for` prefixes through the shared value-block lowerer. Checked-in thread
  coverage iterates a fixed array, mutates a worker-local accumulator, publishes the final scalar result, and verifies
  parent-side join, result load, and handle destruction through linked execution.
- Thread and task body lowering admits `defer` prefixes through the same value-block lowerer. String-constant
  collection traverses complete statements inside expression-owned blocks, and checked-in thread coverage pins
  deferred cleanup before result publication and linked execution.
- Thread and task body lowering admits `while` and `repeat` prefixes through the existing loop emitters. Checked-in
  thread coverage executes both CFG forms, mutates worker-local scalars, publishes their combined result, and verifies
  parent-side synchronization and handle cleanup through linked execution.
- Thread and task body lowering admits `unsafe` prefixes through the existing scoped nonvalue-block emitter. Checked-in
  thread coverage takes a worker-local address, performs a raw write, publishes the updated scalar, and verifies
  parent-side synchronization and handle cleanup through linked execution.
- Inferred `Pointer<T>` bindings initialized by `address_of(...)` lower inside concurrency unsafe blocks without an
  intermediate pointer-to-integer round trip. The binding remains scoped to the generated worker thunk.
- Thread and task body lowering admits non-final `if` and `switch` prefixes through the existing scoped nonvalue
  control-flow emitters. Checked-in thread coverage executes both Boolean branches plus matched and default switch arms
  before result publication, then verifies parent-side synchronization and handle cleanup through linked execution.
- Thread and task body lowering admits non-final `guard` prefixes through the existing nonvalue guard emitter. A
  guard failure return stores through the thunk result pointer, performs ordinary automatic cleanup, and terminates
  the thunk; the success edge continues to the body final expression. Checked-in thread coverage executes both edges.
- Semantic analysis binds returns inside thread and task bodies to the nearest concurrency body result type rather
  than the enclosing function return type. Nested concurrency expressions retain independent return contexts, and
  result mismatches use task- or thread-specific diagnostics.
- Normal task and thread completion applies return-expression ownership transfer, then finalizes remaining local
  owners and abandoned nested handles before publishing the result. This matches early-return cleanup behavior.
- Runtime-prelude discovery includes declarations and operations found only inside task or thread body expressions.
  Task-local DynamicArray construction and append no longer require an unrelated outer operation to request runtime
  allocation, growth, and deallocation declarations.
- A task may return a direct `DynamicArray<T>` when the concrete type has an explicit concurrency marker
  implementation. The thunk transfers the descriptor through typed result storage without cleanup; `await` loads the
  descriptor and destroys the handle, and the receiving local performs the sole descriptor deallocation at scope exit.
- Early task returns apply the same direct DynamicArray transfer. Return cleanup excludes the transferred descriptor,
  finalizes other task-local owners before result publication, and leaves the awaiting scope responsible for the
  transferred descriptor's sole deallocation.
- An OS thread may return a direct `DynamicArray<T>` when the concrete type has an explicit `Transferable` marker
  implementation. The thread thunk transfers the descriptor through typed result storage without cleanup; `.join()`
  loads the descriptor before handle destruction, and the receiving local performs the sole deallocation.
- Early thread returns retain the same transfer rule. Return cleanup excludes the transferred descriptor, finalizes
  other thread-local owners before result publication, and leaves the joined receiving scope responsible for the
  transferred descriptor's sole deallocation.
- An abandoned task or thread whose direct result is `DynamicArray<T>` with scalar or non-owning `T` is synchronized
  automatically before generated code loads and deallocates its result descriptor, then destroys the handle.
- An abandoned `DynamicArray<T>` with owned `T` uses the proven cleanup definition for `T` on every initialized
  element before descriptor deallocation. Lowering fails if that cleanup definition is unavailable.
- Scalar abandoned results retain handle-only cleanup and do not add unused synchronization declarations.
- Awaited and joined `DynamicArray<DynamicArray<UInt32>>` results transfer both descriptor levels into parent-owned
  locals. Parent-side checked nested mutation and readback compose with reverse lexical cleanup: each outer cleanup
  invokes the compiler-owned inner descriptor cleanup before deallocating its own storage.
- Early task and thread returns apply the same nested transfer rule. Each thunk recursively finalizes a separate nested
  scratch owner before publishing the returned outer descriptor, while the parent retains sole cleanup responsibility
  for the transferred inner and outer storage.
- Multi-element nested task and thread results exercise growth at both descriptor levels. Parent cleanup walks the
  runtime outer length and invokes the compiler-owned inner descriptor cleanup for every initialized element before
  outer deallocation; compile-link-run coverage verifies both transfer paths and reverse lexical cleanup order.
- Abandoned multi-element nested task and thread results use the same runtime-length walk after automatic
  synchronization. Each initialized inner descriptor is finalized before outer deallocation and handle destruction;
  compile-link-run coverage exercises both producer forms without explicit `await` or `.join()` in source.
- Three-level nested DynamicArray results compose compiler-owned cleanup definitions recursively. Consumed task and
  thread results transfer into parent-owned locals, while abandoned results synchronize automatically; every outer
  cleanup invokes the middle descriptor cleanup, which invokes the leaf descriptor cleanup before deallocation.
- Early task and thread returns preserve the same three-level transfer rule. Each thunk recursively finalizes a
  separate three-level scratch owner before publishing the returned outer descriptor; the transferred descriptor is
  excluded from thunk cleanup and becomes the receiving scope's sole cleanup responsibility.
- Choice results with an owned `DynamicArray<UInt32>` payload cross task and thread boundaries as a 32-byte tagged
  descriptor value. Producer thunks transfer the payload without cleanup; a consuming switch moves the active payload
  into its case binding and performs the sole bounds-checked use and descriptor deallocation.
- Abandoned choice results with owned payloads synchronize before the compiler-owned cleanup definition receives the
  typed result storage address. The cleanup definition inspects the runtime tag and finalizes only the active payload;
  handle destruction follows cleanup for both task and thread results.
- Concrete record and choice types used as concurrency results are cleanup-definition roots when they transitively own
  dynamic storage. This ensures abandoned aggregate results have a proven package-qualified cleanup definition even
  when the result storage is their only ownership site.
- Nested owned-record results recursively generate cleanup definitions for each owning record dependency. Abandonment
  synchronizes the producer, invokes the outer cleanup on result storage, and reaches inner descriptor deallocation
  through package-qualified cleanup calls before handle destruction.
- Records containing owned choices compose the same abandonment path with inline tag-sensitive field cleanup. Active
  variants finalize their dynamic payload; inactive variants bypass payload cleanup, and both paths clear the field
  before handle destruction.
- Choices containing owned records generate cleanup definitions for both aggregate layers. Active variants invoke the
  record cleanup, which finalizes its dynamic fields; inactive variants bypass the record call, and both paths clear
  the choice before handle destruction.
- Records with multiple owned fields finalize every field in declaration order through one generated aggregate cleanup
  definition. Abandoned task and thread results synchronize first, finalize all sibling descriptors, and destroy the
  handle only after aggregate cleanup returns.
- Multi-payload choice variants apply one active-tag guard around declaration-order cleanup for every owned payload
  field. Payload-free variants bypass the cleanup block, while abandoned task and thread handles still synchronize and
  invoke the same complete-choice cleanup definition before destruction.
- Choices with distinct owned variant layouts retain one erased payload buffer and independent tag-gated cleanup
  blocks. Each owned tag finalizes only its declared payload fields, payload-free tags bypass every variant block, and
  the complete choice is cleared before the synchronized handle is destroyed.
- Early task and thread returns transfer complete owned choice results into compiler-owned result storage. Producer
  cleanup excludes the returned choice and its moved payload, finalizes unrelated local owners before publication, and
  leaves abandoned-result cleanup as the sole payload finalizer before handle destruction.
- Early task and thread returns apply the same transfer rule to records with multiple owned fields. Producer cleanup
  excludes every transferred field, finalizes unrelated local owners before publication, and leaves the generated
  record cleanup to finalize all fields once after parent synchronization and before handle destruction.
- Unit-valued task and thread bodies use the same opaque runtime ABI with a null result-storage pointer and zero result
  size. Their entry thunks omit result stores; `await` and `.join()` still synchronize and destroy the handle without
  attempting an LLVM `void` load. Concurrency safety validation treats `Unit` as intrinsically transferable.
- Abandoned Unit-valued task and thread handles use handle-only cleanup. Generated code does not issue an explicit
  `await` or `.join()`; runtime handle destruction synchronizes completion before releasing the handle.
- Unit-valued producers compose zero-byte result storage with captured scalar environments and producer-owned local
  cleanup. Runtime environment cleanup callbacks remain present, while each entry thunk finalizes its local dynamic
  storage before returning without a result store.
- Unit-valued guard returns apply the same producer cleanup on failure and normal completion. Both paths finalize local
  dynamic storage before `ret void`, and neither path writes to result storage.

## Task scheduling (2026-12-31)

The host runtime now keeps native threads on dedicated pthreads and schedules tasks
on a shared FIFO queue. The pool grows on demand to four workers. This is an
internal limit, not a language guarantee. If growth fails, existing workers
continue processing tasks. Failure to start the first worker fails the spawn.

A worker awaiting or destroying a queued task executes that task directly.
This exception to FIFO avoids starvation for nested task waits. Completion
is published only after entry and environment cleanup return. The caller
retains result storage until synchronization. Workers join at process exit.

The worker count is bounded, not the queue or nested call stack. Blocking
foreign calls and native thread joins can still occupy all workers.

## Coroutine planning

Plan suspension before choosing frame offsets or emitting resume functions.
Each explicit await records its statement index, source line, awaited task
and result type, other outstanding tasks, and scalars needed after resumption.
An await result becomes available only after its own suspension point.
Task captures count as uses at spawn, not at completion.

For straight-line immutable bindings, last use determines scalar liveness.
Outstanding handles remain separate even without further explicit uses:
scope exit still synchronizes them. Do not apply this linear analysis across
branches, loops or composed awaits. Those require control-flow and temporary
liveness analysis. The plan is internal and does not yet drive emission.

## Coroutine frame layout

Use one stable layout per planned function. Field zero is an i32 resume
state (zero for entry, then one-based suspension order). Each suspension
selects live field indices. A binding keeps the same slot for each storage
role across states. The target layout determines offsets, size and alignment.

Reserve the handle, result and nonempty capture environment for each task
live across a suspension. Producers need stable result and environment
addresses from spawn through synchronization. Future emission must use
those addresses from the start, not copy stack storage at suspension.
Scalar bindings used only to initialize a capture need no separate spill.
An empty suspension plan reserves no fields. Scope exit can require
suspension even when the source contains no explicit await.

## Runtime continuation handoff

The internal runtime entry `__orison_task_register_continuation(handle, resume, frame)`
returns an i32. Registration and completion use the same pool lock.

- `0`: Already complete. The caller consumes the result and destroys the
  handle. No callback runs.
- `1`: Registered. The caller must return without accessing the published
  frame or handle. The callback owns both and must release the completed
  handle. Another worker may resume before registration returns.
- `-1`: Invalid handle kind, null handle or callback, or duplicate registration.
  No new ownership transfer occurs. This is not the ready path.

Publish all live state before registration. After entry and producer cleanup,
the pool requeues the completed handle once and invokes `void resume(void*)`
outside the lock. Do not concurrently await or destroy a transferred handle.
Returning from a suspended resume step is not logical completion of its
enclosing async function.

## Sequential awaits at process entry

For parameterless async main returning Int32 with supported straight-line
tasks, optional explicit awaits and a final scalar expression, the
process entry wrapper owns the frame until final completion. The wrapper
uses the planned offsets from spawn onward. Only the process entry thread
may wait for completion. This bridge is not a calling convention for workers.

Use each task's checked scalar type for its result, spills and captures.
The Int32 requirement applies only to the process exit code. Signed and
unsigned values can share an LLVM storage type but retain their source
signedness on reload.

Record and fixed-array task results must be trivially finalizable. They
may nest in either order, with only scalars at the leaves. Trivial finalization alone
would also admit borrowed views and pointers. Keep named LLVM record types
in result slots, spills and capture environments. Resolve their size and
alignment through the module's lowering context. Field reads keep the
root record live, not a pointer into the producer's storage.

Use the full LLVM array type in frame slots and captures.
An indexed read keeps both the base and index live across suspension.
Use the checked awaited binding type during module prelude discovery so
runtime indexing also finds the bounds check for array fields of records.

Choice task results use the existing choice layout for result slots, spills
and captures. Require trivial finalization and a supported ABI for every
reachable choice. Traverse all variant payloads alongside record fields
and fixed-array elements, even when variants share byte storage. Preserve
each nested tag. A payload-free choice occupies an i32 tag, but a named
choice value has no integer signedness. Only the tag is an integer.

Immutable local aggregates use the same frame checks as task results.
The semantic cleanup-candidate flag alone cannot distinguish a plain
record from one with owned fields. Track uses in constructor arguments
and array literals. On resumption discard stack addresses from the prior
invocation and read live bindings from the frame by value.

Standalone Unit awaits and implicit Unit cleanup use the same continuation
registration as scalar tasks. Retain the handle and any capture environment,
but pass a null result pointer and zero result bytes. On resumption, destroy
the completed handle without a result load or a new local binding.

One resume function dispatches state zero to entry and positive states to
successive awaits. Each spawn stores its handle in a stable slot. Before
registration, spill the live scalars and publish the resume index. A ready
task branches directly to the next block without recursive calls. A pending
task returns control to the pool. Both paths reload the same values, consume
the result and destroy that handle exactly once. Other handles stay live.

The single-await design used state 2 for completion. That value now denotes
the second await. A separate i32 after the planned frame signals completion
under the pool lock. The wrapper never reads the changing resume index.

## Scope-exit synchronization

Append one internal suspension point per unconsumed task in launch order.
Evaluate the return expression once before the first cleanup registration.
For a final Int32 await, expose the synchronized task to expression lowering
as ready. The usual await emitter loads the result and releases the handle
without a second wait. This applies to implicit and explicit returns,
including nested additions, subtractions and multiplications of named
Int32 task results, integer literals and Int32 locals. Visit operands
left to right, regardless of launch order. Keep referenced locals live
through the last suspension. Release each intermediate handle before
registering the next await; its result stays in a dedicated frame slot.
After the last resume, lower the original expression once, preserving
its grouping. Do not move waits across conditional or effectful operands.

Immutable local initializers also support integer and floating-point
arithmetic. Require the annotation, if present, and all nonliteral operands
to agree on one source type. Integer and floating-point literals must match
that family. Use the task result width and signedness for lowering and
retain the source type across suspension. The exit code remains Int32.
Group operand suspensions by statement index. Only introduce the binding
after the last operand resumes, then lower the initializer once using
ordinary let lowering. Emit any remaining local bindings before the exit
expression, even when no further task needs synchronization.

An immutable initializer may compare two numeric expressions under the
same operand rules. Use the common numeric type for the comparison and
Bool for the binding, whether annotated or inferred. Only the last
suspension of the statement introduces that binding. Later spills,
reloads and captures use i1, not the awaited operand's storage type.

For Bool operands, resume named tasks in source order before evaluating
`not`, `==` or `!=` in an immutable initializer. Bool literals and earlier
immutable Bool bindings need no suspension. Exclude `and` and `or` from
this eager path: the left operand can skip the right operand.

For an immutable Bool local on the left and a named Bool task await on
the right, branch before registering the continuation. The selected
path reads the result, destroys the handle and clears its frame slot.
The skipped path contributes false for `and` or true for `or` without
reading the result. Merge before reloading live locals. At scope exit,
synchronize remaining handles in launch order and bypass cleared slots.

Keep the exit code in a separate i32 next to the completion word, not in
the last producer's result slot: that producer may still be writing.

Each cleanup uses the same ready and queued paths as an explicit await.
Destroy the completed handle without loading its unused result.
Signal completion only after the last handle is released. No source
statement or AST node is inserted.

## Follow-up work

- Define a nonblocking completion ABI for nested async functions and a
  cancellation policy. Extend implicit waits to owned results only with
  a plan for finalizing the discarded value.
