# ADR-0006: Dynamic Sequence Lowering Model

## Status
Accepted

## Context

The current lowering path supports fixed-size `Array<T, N>` iteration, partial `View<T>` pointer-style ABI handling,
and no `DynamicArray<T>` lowered function-signature support. Before implementing dynamic `for ... in` lowering, the
compiler needs an internal model that separates source-level sequence ownership and access mode from the eventual LLVM
representation.

## Decision

- Array CLI DynamicArray coverage is grouped by targeted CTest modes for examples, core computed arrays, returned
  cleanup, forwarding, and final-control cleanup. Direct execution still runs the full coverage matrix.
- Lowering classifies `DynamicArray<T>` and `View<T>`-shaped source types as dynamic sequences before emitters decide
  whether a use site is currently supported.
- `DynamicArray<T>` is the owned contiguous dynamic sequence form. Its target ABI model is a descriptor containing a
  data pointer, a length, and a capacity, represented internally as `{ ptr, i64, i64 }`.
- `View<T>`, `shared.View<T>`, and `exclusive.View<T>` are non-owning contiguous sequence views. Their target ABI model
  is a descriptor containing a data pointer and a length.
- View-shaped function parameters and returns lower to the descriptor ABI as `{ ptr, i64 }`.
- Dynamic-array descriptor layout is pinned for sizing and future ABI work, but dynamic-array function signatures
  remain rejected until allocation, ownership, and drop invariants are implemented.
- Dynamic-array lowering requires a unique owning descriptor, an allocator/runtime allocation path, a proven
  `0 <= length <= capacity` descriptor invariant, and an element drop walk for initialized elements before lowered
  signatures can be enabled.
- Dynamic-array runtime ABI entry points are finite and internal: conceptual descriptor-returning allocation and growth
  map to concrete LLVM C ABI calls using `sret({ ptr, i64, i64 })`, grow receives the prior descriptor through
  `byval({ ptr, i64, i64 })`, and deallocation remains `__orison_dynamic_array_deallocate(ptr, i64, i64)`. The `i64`
  parameters are element size/capacity-style scalar values chosen by lowering, not source-level variadic or spread
  arguments.
- Shared/exclusive access is tracked as source-type metadata, not by inventing different LLVM pointer spellings.
- The current fixed-array-only `for` lowering diagnostic remains valid until loop lowering consumes this model and
  emits descriptor-aware indexing and bounds.
- Dynamic-array `for` lowering consumes an internal descriptor-ownership plan before emission. Named bindings with
  bound descriptor storage are the only lowerable owned iterable shape today; computed owned iterables, including
  ternaries and helper-returned descriptors, remain blocked until lowering can prove a single cleanup owner.
- The descriptor-ownership plan now records cleanup-owner proof separately from descriptor readability. Lowered local
  descriptors and bound parameter descriptors count as proven cleanup owners; predicted semantic origins and
  audit-only parameter descriptors remain metadata-only and do not prove computed owned iterable safety.
- Dynamic-array `for` rejection diagnostics surface the descriptor-ownership plan report, so computed owned iterable
  failures explain both the need for a proven single descriptor owner and the current cleanup-owner proof status.
- Computed owned dynamic-array iterable planning now has a metadata-only ternary ownership-transfer model. Each arm is
  modeled as consuming its branch owner and then uses the existing ownership-transfer merge rule; differing owners
  remain blocked, while same-owner ternaries can distinguish proven cleanup owners from metadata-only predicted owners.
- Dynamic-array `for` rejection diagnostics include the computed ownership-transfer report for computed owned iterables,
  so ternary failures distinguish branch owner mismatches from missing cleanup-owner proof.
- Rejection coverage now pins same-owner computed ternaries separately from owner-mismatch ternaries: `flag ? items :
  items` can satisfy the ownership join but remains blocked until cleanup-owner proof is available.
- Local same-owner computed ternary coverage now pins the positive metadata-only proof state: lowered local descriptors
  can prove the cleanup owner, but computed owned `for` lowering still remains disabled until descriptor handoff and
  cleanup sequencing are implemented.
- Computed owned dynamic-array descriptor handoff now has a metadata-only internal plan. It reuses the computed
  ownership-transfer proof, records the single source owner, handoff owner, and descriptor storage when available, and
  keeps lowering explicitly disabled until cleanup sequencing is implemented.
- Dynamic-array `for` rejection diagnostics now include the computed descriptor-handoff report, so proven same-owner
  computed iterables can show the future handoff owner and descriptor storage while still reporting lowering disabled.
- Computed owned dynamic-array cleanup sequencing now has a metadata-only internal plan. It records loop-entry cleanup
  ownership, loop-exit ownership resumption, and descriptor storage for proven handoffs, while keeping cleanup sequence
  emission disabled.
- Dynamic-array `for` rejection diagnostics now include the computed cleanup-sequence report, so computed owned
  iterable failures show whether loop cleanup ownership is blocked, unproven, or planned-but-disabled.
- Computed owned dynamic-array descriptor rendering now has a disabled internal plan for proven handoffs. It records
  the descriptor load plus data and length projections needed by a future loop emitter while keeping render emission
  disabled.
- Dynamic-array `for` rejection diagnostics now include the computed descriptor-render report, so computed owned
  iterable failures show whether descriptor load/projection rendering is blocked, unproven, or planned-but-disabled.
- Computed owned dynamic-array loop-control rendering now has a disabled internal plan for proven descriptor renders.
  It records the entry branch, condition/body/continue/exit blocks, index phi, bounds check, and conditional branch
  while keeping render emission disabled.
- Dynamic-array `for` rejection diagnostics now include the computed loop-control render report, so computed owned
  iterable failures show whether loop branch/bounds control is blocked, unproven, or planned-but-disabled.
- Computed owned dynamic-array element-address rendering now has a disabled internal plan for proven loop-control
  renders. It records the element LLVM type, descriptor data pointer, loop index, and `getelementptr` element address
  while keeping render emission disabled.
- Dynamic-array `for` rejection diagnostics now include the computed element-address render report, so computed owned
  iterable failures show whether element address rendering is blocked, unproven, unlowerable, or planned-but-disabled.
- Computed owned dynamic-array element-load rendering now has a disabled internal plan for proven element addresses.
  It records the element address, item value name, and scalar `load` needed by a future loop item binding while keeping
  render emission disabled.
- Dynamic-array `for` rejection diagnostics now include the computed element-load render report, so computed owned
  iterable failures show whether loop item loading is blocked, unproven, unlowerable, or planned-but-disabled.
- Computed owned dynamic-array loop-continue rendering now has a disabled internal plan for proven element loads. It
  records the continue block, next-index increment, and condition backedge needed by a future computed owned loop while
  keeping render emission disabled.
- Dynamic-array `for` rejection diagnostics now include the computed loop-continue render report, so computed owned
  iterable failures show whether loop continuation is blocked, unproven, unlowerable, or planned-but-disabled.
- Computed owned dynamic-array loop rendering now has a composed disabled internal sequence plan. It aggregates the
  descriptor render, loop-control render, body block label, element address, element load, and loop continuation
  snippets in order while keeping render emission disabled.
- Dynamic-array `for` rejection diagnostics now include the computed loop render sequence report, so computed owned
  iterable failures expose the full disabled render-sequence readiness state.
- Computed owned dynamic-array loop exit cleanup now has a disabled internal plan. It records the planned exit block
  and function cleanup ownership resumption after the computed loop while keeping cleanup sequence emission disabled.
- Dynamic-array `for` rejection diagnostics now include the computed loop-exit cleanup report, so computed owned
  iterable failures expose exit-block and cleanup-resumption readiness without enabling cleanup emission.
- Computed owned dynamic-array loop lowering now has a disabled production emission gate. The gate consumes ownership,
  composed loop rendering, and loop-exit cleanup readiness, then still records production emission as disabled.
- Dynamic-array `for` rejection diagnostics now include the computed production-emission gate report, so computed owned
  iterable failures show whether the production gate is blocked, ready-but-disabled, or still missing prerequisites.
- The disabled production-emission gate now exposes the aggregated computed loop render and exit-cleanup snippets for
  ready gates as an internal handoff seam while still keeping those snippets out of module IR.
- LLVM emission now has a production audit metadata collector that discovers ready computed owned dynamic-array `for`
  gates from parsed function bodies and records their aggregated snippets on the emission result without emitting
  module IR.
- Computed dynamic-array `for` production-sequence metadata now preserves per-gate provenance: enclosing function,
  source line, cleanup owner, source type, element type, and the aggregated snippets.
- Computed dynamic-array `for` production-sequence metadata now has a report formatter so pipeline and driver audit
  surfaces can consume provenance without inspecting raw metadata vectors.
- Pipeline lowering-emission reports now carry computed dynamic-array `for` production-sequence reports, including
  intentionally rejected lowering attempts and the existing dynamic-array audit bundle.
- A debug/audit module-IR comment emission surface can project ready computed dynamic-array `for`
  production-sequence snippets into metadata IR text for audit consumers. The snippets remain comments, not
  executable control flow, until function CFG insertion and ownership cleanup emission are proven together.
- A test-only computed dynamic-array `for` lowering option can now insert the proven local same-owner loop sequence at
  the entry-block statement position and lower the source loop body between the planned body and continuation blocks.
  The path remains internal and disabled by default while nested insertion and broader cleanup proof are still pending.
- The test-only computed dynamic-array `for` lowering path now records the actual incoming block for loop-control phi
  construction, so insertion after a lowered branch merge no longer assumes `%entry`.
- Executable test-only computed dynamic-array `for` lowering now allocates a unique internal suffix from the function
  block-index stream for emitted labels and SSA names, preventing collisions when the same owner participates in
  multiple computed loops. Metadata-only audit plans retain their stable unsuffixed names.
- Computed dynamic-array `for` production-emission gates now expose explicit loop cleanup-ownership and function
  cleanup-resumption readiness flags. The executable test-only insertion path requires both flags in addition to
  ownership, render, exit-cleanup, and production-sequence readiness.
- Computed dynamic-array loop-exit cleanup now renders a named disabled cleanup-resumption operation that records the
  transfer from loop cleanup ownership back to the function cleanup owner. This replaces the generic placeholder
  resumption comment while still keeping production cleanup emission disabled.
- Computed dynamic-array cleanup sequencing now also names the matching disabled loop-entry cleanup-acquisition
  operation, and production emission gates require that acquisition artifact before reporting loop cleanup ownership
  ready.
- Computed dynamic-array `for` cleanup-transition metadata now reports the loop-entry cleanup acquisition and loop-exit
  function cleanup resumption as a paired audit surface, so consumers can verify both sides of the ownership transition
  without correlating separate sequence and exit-cleanup reports.
- Test-only computed dynamic-array `for` lowering now checks that the paired cleanup acquisition/resumption owners match
  before inserting the loop, and emits the disabled cleanup-acquisition marker immediately before descriptor rendering.
- Pipeline emission reports now derive an inserted cleanup-transition audit line from the actual lowered IR markers,
  keeping executable test-only insertion observability separate from metadata-only cleanup-transition readiness.
- Runtime-index aggregate computed DynamicArray production-gate reports now suppress the blocked proof marker once the
  internal production cleanup authorization is present, so authorized metadata does not also report stale blocked state.
- Runtime-index aggregate computed DynamicArray cleanup now has a metadata-only authorization helper that grants
  production cleanup authorization when audit proof, single-owner proof, and descriptor-storage consistency are all
  present. Executable lowering remains blocked until runtime-index descriptor address emission is implemented.
- LLVM identifier generation now sanitizes source-derived owner fragments before using them in SSA names and computed
  loop labels, preserving raw owner paths for diagnostics while avoiding invalid IR spelling for runtime-index owners.
- Computed dynamic-array cleanup acquisition and resumption markers now render through a shared internal cleanup state
  handoff model. The lowered IR still contains disabled audit markers only; no cleanup calls, deallocation, or element
  drops are emitted by this seam.
- Pipeline emission reports now verify inserted cleanup state handoff sequences. Valid acquire/resume pairs report as
  paired with cleanup calls disabled, while malformed inserted handoff sequences report blocked verifier lines.
- Computed dynamic-array cleanup-call emission now has an internal verifier-driven gate. The gate requires verified
  inserted cleanup state handoffs and remains blocked while those handoffs declare cleanup calls disabled.
- Verified computed dynamic-array cleanup-call gates now also surface a disabled cleanup-call plan. The plan records
  the post-resumption cleanup operation seam and remains blocked on descriptor cleanup operands before any real
  cleanup call, deallocation, or element drop can be emitted.
- The disabled computed dynamic-array cleanup-call plan initially derives available descriptor cleanup operands from
  inserted IR, proving data pointer and scalar element-size operands for lowered computed loops before capacity
  projection is added.
- Computed dynamic-array descriptor rendering now also projects capacity for proven computed loops. Cleanup-call plans
  can prove data pointer, scalar element size, and capacity operands while cleanup-call emission remains disabled.
- Computed dynamic-array cleanup-call rendering now formats the exact disabled
  `__orison_dynamic_array_deallocate(ptr, i64, i64)` call from proven operands. The rendered call remains report-only
  and is not inserted into module IR.
- Computed dynamic-array cleanup-call insertion now has an explicit gate. The gate requires verified inserted cleanup
  state, proven cleanup operands, and cleanup-call authorization before any rendered cleanup call can enter module IR.
- A test-only computed dynamic-array cleanup-call authorization option can mark inserted cleanup handoffs as enabled.
  This lets the insertion gate report ready while production cleanup-call insertion remains disabled.
- Computed local same-owner dynamic-array cleanup-call insertion now has a conservative last-use production gate. The
  gate requires cleanup emission, a lowered-local descriptor cleanup owner, verified inserted acquire/resume handoff,
  proven cleanup operands, and no later sibling statement that references the same owner before emitting the
  `__orison_dynamic_array_deallocate(ptr, i64, i64)` call and descriptor finalization. Multi-use owner blocks keep
  earlier loops on the disabled computed cleanup-call path and only enable cleanup insertion for the final proven use.
- Nested statement blocks now preserve their outer continuation when proving computed local same-owner last use. A
  computed loop inside an `if` remains cleanup-call disabled when the same owner is referenced after the `if`, while
  the later final loop can still emit deallocation and descriptor finalization.
- The same continuation proof covers switch-case bodies, and computed local cleanup insertion is conservatively blocked
  while lowering inside an active loop body to avoid deallocating an owner that a later iteration can still observe.
- Computed local cleanup insertion remains enabled after a loop has exited when the owner has no later references,
  preserving safe final-use deallocation/finalization for post-loop computed `DynamicArray<T>` iteration.
- Computed dynamic-array `for` descriptor-render metadata is now collected and reported separately from the broader
  production sequence so descriptor load/projection readiness can be audited independently before full loop emission is
  enabled.
- Computed dynamic-array `for` loop-control-render metadata is now collected and reported separately from the broader
  production sequence so branch, phi, bounds-check, and loop block readiness can be audited independently before full
  loop emission is enabled.
- Computed dynamic-array `for` element-address-render metadata is now collected and reported separately from the
  broader production sequence so element type, data pointer, index, and `getelementptr` readiness can be audited
  independently before full loop emission is enabled.
- Computed dynamic-array `for` element-load-render metadata is now collected and reported separately from the broader
  production sequence so element address, item value, and scalar `load` readiness can be audited independently before
  full loop emission is enabled.
- Computed dynamic-array `for` loop-continue-render metadata is now collected and reported separately from the broader
  production sequence so continue-block, next-index, and condition-backedge readiness can be audited independently
  before full loop emission is enabled.
- Computed dynamic-array `for` loop-render-sequence metadata is now collected and reported separately from the broader
  production sequence so the composed descriptor, control, body, element, and continuation snippet bundle can be
  audited independently before exit cleanup and production emission are enabled.
- Computed dynamic-array `for` loop-exit-cleanup metadata is now collected and reported separately from the broader
  production sequence so exit-block and cleanup-resumption readiness can be audited independently before production
  emission is enabled.
- Computed dynamic-array `for` production-emission-gate metadata is now collected and reported separately from the
  broader production sequence so ownership, loop-render, exit-cleanup, and disabled-emission readiness can be audited
  independently before production emission is enabled.
- Emitted dynamic-array cleanup audit report lines now carry function symbol context, and emitted consumed descriptor
  finalization plans record the same function symbol. Cleanup symbols remain function-local; audit output is
  disambiguated by context rather than by changing generated IR names.
- Dynamic-array cleanup emission capability proofs now retain the cleanup operation names they summarize. This keeps a
  capability line explainable for functions with multiple descriptor cleanups while preserving the existing aggregate
  proof gate.
- Dynamic-array cleanup emission capability proofs now also retain the descriptor owner names they summarize, so the
  aggregate proof can be correlated with both cleanup operations and source owners without changing the gate decision.
- Dynamic-array cleanup emission capability proofs now also format compact owner/operation pairs. The separate owner
  and operation lists remain available, but audit consumers no longer need positional correlation for the common case.
- Dynamic-array cleanup emission capability proofs now also retain owned-element drop pairs when element cleanup is
  required. Each pair identifies the cleanup owner, element capture, and authorized drop ABI symbol summarized by the
  aggregate capability gate.
- Computed DynamicArray `for` production readiness is now reported as a combined audit line, joining the production
  gate, sequence metadata, inserted cleanup transition, state verification, owner matching, and cleanup-emission
  authorization predicates into one driver-visible status.
- DynamicArray receiver `.push` lowering now rejects owned element appends unless semantic Drop lowering authorizes the
  element Drop ABI. Receiver bodies use type-level Drop proof so `this.push(value)` can lower for any proven
  `DynamicArray<T>` specialization while missing-Drop owned appends fail before LLVM IR validation.
- DynamicArray receiver indexed replacement now accepts exclusive receiver descriptor mutation through `this[index] =
  value`. Owned element replacement emits the old-element Drop call under the same receiver type-level Drop proof used
  by receiver append.
- Computed DynamicArray aggregate-owner metadata now names runtime indexed projections with the same owner suffix used
  by assignment lowering. Same-owner runtime-index ternaries can pass the metadata ownership join, but cleanup proof
  remains blocked until descriptor storage and cleanup plans can prove the dynamic path.
- Runtime-index aggregate DynamicArray descriptor storage now has an audit-only cleanup-plan status. It can make
  descriptor storage visible to internal handoff metadata while still blocking cleanup-owner proof and production
  cleanup emission.
- Runtime-index aggregate DynamicArray descriptor storage can also be synthesized directly from a parsed runtime-index
  projection when no cleanup plan has been seeded yet. The synthesized storage is audit-only and keeps cleanup-owner
  proof blocked.
- Scalar `DynamicArray<T>` parameter `.push(value)` lowers through the same descriptor load, grow, element store, and
  descriptor write-back path used for local dynamic arrays.
- Scalar `DynamicArray<T>` parameter indexed assignment lowers through the same descriptor load, bounds check, element
  address, and scalar store path used for local dynamic arrays. Owned-element parameter replacement still requires
  proven element cleanup authorization before production lowering.
- Owned-element `DynamicArray<T>` parameter indexed assignment reuses the same authorized old-element cleanup and
  store-ordering path as local replacement. Production CLI coverage verifies `DynamicArray<Payload>` parameters lower
  and run without source-visible cleanup syntax.
- Owned-element parameter replacement remains valid inside branch control flow when the owner is still live after the
  branch merge. Production CLI coverage verifies branch-local replacement cleanup/store ordering and final parameter
  cleanup after the merge.
- Owned-element parameter replacement remains valid inside switch control flow under the same rule. Production CLI
  coverage verifies case-local replacement cleanup/store ordering and final parameter cleanup after the switch merge.
- Owned-element parameter replacement remains valid inside finite loop control flow when the owner remains live after
  loop exit. Production CLI coverage verifies loop-local replacement cleanup/store ordering and final parameter cleanup
  after the loop exit block.
- Owned-element parameter replacement also remains valid inside finite `repeat` loop control flow under the same
  ownership rule. Production CLI coverage verifies repeat-body replacement cleanup/store ordering and final parameter
  cleanup after the repeat exit block.
- Loop-body owned transfers are preserved after loop exit for parameter cleanup safety. Production CLI coverage now
  rejects reading an owned `DynamicArray<T>` parameter after it is moved into a helper inside a finite `while` or
  `repeat` loop body.
- Loop-control paths preserve the same owned-parameter replacement and move-safety rules. Production CLI coverage now
  verifies owned-element replacement before terminal `break` and `continue`, and rejects post-loop reads after moving
  an owned `DynamicArray<T>` parameter before either loop-control transfer.
- Repeat loop-control paths preserve the same owned-parameter replacement and move-safety rules. Production CLI
  coverage verifies owned-element replacement before terminal `break` and `continue` in a `repeat` body, and rejects
  post-repeat reads after moving an owned `DynamicArray<T>` parameter before either loop-control transfer.
- Nested loop-control paths preserve owned-parameter replacement and move-safety state across inner loop exits.
  Production CLI coverage verifies owned-element replacement inside nested loop bodies and rejects post-outer-loop
  reads after inner loop-control paths move an owned `DynamicArray<T>` parameter.
- DynamicArray receiver `for item in this` lowering is now pinned for shared receiver methods. Concrete scalar and
  owned-element receiver specializations reuse the named descriptor iteration path with `%this.addr` storage, while the
  receiver descriptor remains non-cleanup-owned by the method body.
- Shared DynamicArray receiver index reads now reject owned element value copies. Receiver methods should project a
  non-owning scalar/member value, such as `this[0].value`, until the language has an explicit safe ownership-preserving
  borrow or clone model for owned elements.
- Direct no-option pipeline LLVM/object emission now delegates to the shared production option builder, aligning
  library emission defaults with CLI emission defaults for promoted runtime-index cleanup gates.
- Production pipeline defaults now also enable DynamicArray construction/index/append/cleanup and computed `for` gates.
  Source Drop lowering remains explicitly controlled while its cleanup-shape migration matures.
- Source Drop lowering remains outside shared production defaults after audit. Enabling it changes selected final
  aggregate cleanup IR from inline field cleanup to aggregate Drop calls, so promotion needs an explicit cleanup-shape
  migration rather than a silent default flip.
- A Source Drop production-default trial also exposed a runtime double-free in
  `dynamic_array_owned_constructor_fixed_array_record_field_move_run.or` when aggregate Drop cleanup replaced inline
  field cleanup. Source Drop remains opt-in until moved-field finalization and aggregate Drop delegation are proven
  together.
- Constructor-owned aggregate arguments now release moved cleanup ownership through the shared moved-cleanup expression
  helper, suppressing stale fixed-array local source Drop cleanup after those values move into records.
- Returned fixed-array aggregate cleanup now has explicit source Drop opt-in run coverage for `make_outer` returning
  `Outer(items)` after moving a local fixed array into the returned record.
- Nested returned aggregate cleanup now has explicit source Drop opt-in run coverage for `make_outer` returning
  `Outer(inner)` after moving a local nested record into the returned record.
- A source Drop production-default trial exposed a double free in
  `dynamic_array_owned_constructor_member_path_move_run.or`: `Outer(holder.items)` currently leaves `holder.items`
  live while final scope cleanup also drops `outer.items`. Source Drop stays opt-in until moved member-path
  constructor ownership transfer zeroes or otherwise disarms the moved source.
- Moved member-path constructor ownership transfer now disarms moved aggregate descendants through the shared moved
  cleanup release helper. The source Drop opt-in regression for
  `dynamic_array_owned_constructor_member_path_move_run.or` links and runs `Outer(holder.items)` without double
  dropping the moved DynamicArray descriptors.
- Source Drop lowering now joins shared production defaults after the moved member-path constructor transfer fix and
  the follow-up production-default trial. Default pipeline and CLI coverage now exercise generated source Drop
  functions for audited DynamicArray aggregate cleanup paths.
- Production pipeline defaults now explicitly enable DynamicArray descriptor cleanup planning. Cleanup emission no
  longer relies on fixture-named semantic cleanup derivation when building the default production option set.
- Abstract generic descriptors such as `DynamicArray<T>` remain readiness metadata until a concrete instantiation can
  prove element layout and cleanup. Descriptor cleanup collection records no cleanup plan for the abstract descriptor
  instead of failing emission before concrete generic calls are lowered.
- Concrete generic `DynamicArray<Payload>` parameter specializations can seed bound parameter cleanup from generated
  and direct source Drop definition symbols, even when the original generic parameter descriptor remains abstract
  metadata. Function emission resolves abstract descriptor parameter types from the specialization suffix before
  seeding cleanup proof, and bound-parameter cleanup planning accepts the same concrete Drop-symbol proof when no
  concrete parameter summary exists.
- Returned DynamicArray lifetime metadata records the exact cleanup owner that proved caller-owned cleanup. Function
  return cleanup release now relies on that typed cleanup-owner proof instead of a release-site owner filter.
- Computed DynamicArray ownership planning can unwrap source-proven descriptor-forwarding helper calls. The proof is
  limited to helpers whose final value expression returns the matching DynamicArray parameter directly or through
  another proven helper call.
- Returned DynamicArray descriptors moved through local alias chains before return are covered by the existing caller
  cleanup handoff and computed-loop final-use cleanup path.
- Returned choice values that carry a DynamicArray payload can be switched by the caller, bind the payload, and reuse
  the same computed-loop final-use cleanup path for the payload descriptor.
- Returned choice payload computed cleanup consumes the bound payload owner; later same-scope reuse is rejected as a
  use after move.
- Shared DynamicArray receiver element paths such as `this[0].value` now lower through descriptor bounds checking,
  element-address projection, and ordinary record field loads. This keeps owned element copies rejected while allowing
  scalar field reads from the borrowed receiver element.
- Named DynamicArray element paths such as `items[0].field` now use the same bounded element-address projection.
  Direct index reads of owned elements are rejected for every named DynamicArray owner until explicit safe borrow or
  clone semantics exist.
- Nested DynamicArray element paths such as `items[0].child.value` are covered by the same aggregate cursor path after
  the bounded element address is established.
- DynamicArray element paths can also continue through fixed-array indexing after the element, such as
  `items[0].bytes[1]`, using the same aggregate cursor after the bounded element address is established.
- DynamicArray element paths reject owned projections such as `items[0].child` while allowing scalar terminal
  projections such as `items[0].child.value`.
- Source-backed `DynamicArray<T>` runtime-index constructor moves now use a production-named verified function-IR
  rewrite gate on the ordinary driver path. The gate reuses the proven runtime-index cleanup plan, inserts the cleanup
  CFG into the owning function, skips the moved computed index, drops remaining live elements, and deallocates the
  descriptor without requiring broad source-Drop emission.
- Descriptor-backed runtime-index cleanup uses the function final block as the cleanup predecessor. This keeps
  post-move sibling reads, such as `items[1].value`, ahead of deallocation while fixed-array source-slot cleanup keeps
  the constructor-argument predecessor path.
- Runtime-index move tracking rejects later reuse of the same computed index even after a valid sibling read. The
  checked `sibling_then_reuse` fixture keeps `items[1].value` accepted after moving `items[index]`, then rejects
  `items[index].value`.
- Runtime-index cleanup planning now stores the source index-expression key separately from the lowered LLVM index
  operand. This lets computed index expressions such as `index + zero` drive skip-aware cleanup with the actual
  lowered `%tmp` value while diagnostics preserve the source key.
- Runtime-index source-key rendering is now shared lowering infrastructure with focused smoke coverage, so move
  tracking, reuse diagnostics, and cleanup operand retargeting use one internal key format.
- DynamicArray runtime-index constructor moves now cover nested scalar sibling reads after a computed whole-element
  move, such as moving `items[index + zero]` and reading `items[1].item.value`, while preserving ordinary
  owned-projection rejection and same-index reuse diagnostics.
- Nested owned member transfer from a runtime-indexed DynamicArray element remains rejected when the moved member type
  differs from the runtime cleanup element type. This pins the safety boundary for `items[index + zero].item` until
  member-granular runtime cleanup proof exists; lowering smoke coverage now asserts the blocked `type-match false`
  proof gate directly.
- Runtime-index partial-owner metadata now carries moved member paths and exposes a report-only member-cleanup plan.
  The plan identifies the exact future proof gap without changing constructor-move acceptance or cleanup emission.
- Runtime-index member cleanup now has a report-only proof artifact. It proves the moved member scope for paths such as
  `items[index + zero].item`, records whole-element cleanup as blocked, and keeps production acceptance disabled.
- Runtime-index cleanup proof gates now consume the member cleanup proof and report member-proof readiness separately
  from whole-element type matching. Member proof does not yet satisfy cleanup prerequisites or enable emission.
- Runtime-index member cleanup now has a report-only emission sketch for future member-granular cleanup. The sketch
  names skip, sibling-member drop, moved-member preservation, and descriptor deallocation operations without emitting
  IR or enabling constructor acceptance.
- Runtime-index member cleanup emission now has a typed gate. The gate consumes the report-only sketch and keeps
  production blocked on explicit member Drop metadata and member cleanup IR insertion support.
- Runtime-index member cleanup now derives report-only sibling cleanup target metadata. Member-path gates can now
  report member Drop metadata ready while production remains blocked on member cleanup IR insertion.
- Runtime-index member cleanup now has a report-only IR insertion plan. It names the future owner cleanup anchor and
  member cleanup blocks without mutating LLVM IR or enabling constructor acceptance.
- Runtime-index member cleanup now has a report-only IR composition plan. It verifies the named anchor, entry, skip,
  sibling-drop, preserve, and exit topology before any production member-cleanup CFG mutation is allowed.
- Runtime-index member cleanup now has a report-only CFG slice renderer. The rendered slice names the verified blocks
  and branch shape as audit text while keeping module mutation and production emission disabled.
- Runtime-index member cleanup now has a disabled module-mutation gate. It consumes the report-only CFG slice and
  reports missing slice, disabled module mutation, and disabled production member cleanup as explicit blockers.
- Runtime-index member cleanup now has a non-mutating aggregate production-readiness report. The report summarizes
  member proof, target metadata, CFG slice, module mutation, and production-member-cleanup readiness in one audit line.
- Runtime-index member cleanup production-readiness blockers now have stable diagnostic detail lines. Audit consumers
  can inspect proof, Drop metadata, CFG slice, module mutation, and production-member-cleanup blockers separately.
- Source-derived record Drop emission now includes nested source Drop dependencies in definition order, so runtime-index
  cleanup fixtures with nested owned record fields do not emit calls to undeclared Drop symbols.
- CLI cleanup-audit smoke coverage now pins those owned-element drop pairs for the authorized `DynamicArray<Payload>`
  fixture, so the end-to-end audit surface proves the element-drop context reaches users.
- CLI cleanup-audit smoke coverage also pins the blocked owned-element path: missing semantic/source drop proof reports
  `[element cleanup missing]` and omits owned-element drop pairs rather than implying an authorized drop target.
- Blocked dynamic-array cleanup capability reports now include `missing-element-drop-pairs`, which names the cleanup
  owner, element capture, and drop ABI symbol that still needs semantic/source drop proof while keeping authorized
  `element-drop-pairs` reserved for proven cleanup.
- Dynamic-array cleanup production-readiness reports now propagate `missing-element-drop-pairs` from cleanup
  capability reports, so readiness blockers can name the same owner/capture/drop proof that prevents cleanup readiness.
- Dynamic-array cleanup production-readiness planning now consumes structured missing element-drop pairs from
  `CompilePipelineResult` rather than parsing formatted cleanup capability report text.
- Exclusive `DynamicArray<T>` receiver methods now use an internal pointer receiver ABI for scalar or non-owning
  element types. Generic receiver specialization preserves the exclusive receiver marker, member-call lowering passes
  the caller descriptor storage pointer, and `this.push(value)` mutates the caller-owned descriptor.
- `DynamicArray<T>` receiver methods now specialize and lower for owned record element types when source Drop proof is
  available. Generic-call source inference recognizes non-generic record constructors such as `Payload(...)`, shared
  and exclusive receiver methods pass descriptor storage by pointer, and the full receiver contract fixture covers
  owned append, owned first-element read, iteration, and initialized-element cleanup. Ordinary DynamicArray parameters
  continue to pass descriptor values.
- Shared `DynamicArray<T>` receiver calls through addressable record fields and fixed-array projections pass the
  projected descriptor storage pointer directly. Runtime fixed-array indices retain their bounds check, projected
  receivers do not acquire temporary cleanup ownership, and enclosing aggregate cleanup remains the sole owner.
- Shared `DynamicArray<T>` receiver calls through checked DynamicArray element projections also pass the projected
  descriptor field address directly. Lowered receiver-access metadata distinguishes the borrow from exclusive transfer,
  repeated shared calls remain valid, consumed paths still diagnose use after move, and enclosing cleanup remains the
  sole owner.
- Nested checked DynamicArray element projections compose through the same addressable receiver walker. Each descriptor
  index emits its own bounds check, repeated shared calls remain non-consuming, and recursive enclosing cleanup remains
  the sole owner of every nested descriptor.
- Choice payload DynamicArray bindings compose with shared receiver borrowing after the payload moves into the matched
  arm. Repeated calls borrow projected descriptor fields, checked indices retain their traps, and arm-local payload
  cleanup remains the sole owner without a second choice cleanup.
- Multi-payload and multi-variant choice arms retain the same shared receiver rule. Scalar sibling payloads remain
  readable, alternate payload field order preserves direct descriptor-field addressing, and each selected arm emits
  one cleanup walk without a duplicate whole-choice cleanup call.
- Direct shared receiver calls on a choice payload descriptor borrow the arm-local descriptor binding itself. Repeated
  calls use the same address without projection or bounds machinery, and automatic arm cleanup remains the sole owner.
- Direct payload borrowing also composes with owned record elements. Shared calls do not alter ownership state; each
  arm still walks initialized elements, invokes recursive record cleanup, and then deallocates its descriptor.
- Cleanup-bearing choice elements retain the same rule. Repeated direct payload borrows leave each element tag intact,
  so arm cleanup dispatches only the active nested payload before outer descriptor deallocation.
- Generic functions taking `DynamicArray<T>` now keep owned-record descriptor ABI specializations available for emission.
  The actual specialization still lowers only when source-backed Drop proof authorizes the concrete parameter element
  cleanup owner, preserving the missing-Drop diagnostic boundary.
- Generic method specialization now observes inferred source types for unannotated generic record constructor locals.
  `DynamicArray<T>` receiver methods with their own method-level generic parameters are pinned as specialized methods
  over the concrete receiver descriptor ABI.
- Generic function specialization now infers generic record constructor argument types directly, allowing constructor
  arguments such as `Box(13 as UInt32)` to bind the callee generic parameter without a named temporary.
- Generic function specialization also infers ternary argument source types when both arms resolve to the same concrete
  generic record type; mismatched or unresolved arms remain unbound.
- Mismatched ternary generic-constructor argument arms are pinned as an unresolved specialization boundary rather than
  being coerced to a common generic type.
- The mismatched ternary boundary reports conflicting arm source types at the generic call argument site rather than
  falling through to a blank return-type mismatch.
- Generic call-resolution diagnostics now retain lowered generic parameter names so emit-time failures can report
  ordinary repeated generic-parameter conflicts without needing source syntax declarations.
- Ambiguous generic specialization diagnostics now enumerate matching lowered candidate symbols for both function and
  method calls.
- Duplicate source extension methods are rejected during semantic analysis before lowering; duplicate specialization
  lookup remains covered as an internal lowerer invariant for constructed state.
- Dynamic-array cleanup production-readiness planning now consumes structured sequence-verification and
  cleanup-capability booleans from `CompilePipelineResult` rather than scanning formatted report strings.
- Computed dynamic-array inserted cleanup handoffs are now analyzed once into structured verified pairs before the
  downstream transition, state-verification, cleanup-call gate, plan, render, insertion, and consumed-descriptor
  reports are formatted.
- Executable computed dynamic-array `for` lowering now records structured cleanup-call operand metadata for the planned
  cleanup resumption. Pipeline cleanup-call reports prefer that metadata over IR instruction scraping when proving
  data pointer, element size, and capacity operands.
- A test-only suppression seam covers the fallback path: when structured computed cleanup-call operand metadata is
  absent, cleanup-call plan/render/insertion-gate reports can still degrade through the existing IR-derived operands.
- Structured computed cleanup-call metadata now records whether the deallocation call and descriptor finalization were
  emitted. Pipeline inserted cleanup-call and consumed-descriptor reports prefer those proof flags before falling back
  to IR text matching.
- Executable computed cleanup handoffs are now retained as structured metadata. Pipeline inserted cleanup-transition
  and state-verification reports prefer recorded handoff operations before falling back to inserted IR comments.
- Computed cleanup-call report formatting now shares one analyzed operand set per verified inserted cleanup pair.
  Pipeline results expose structured-vs-IR-fallback operand provenance counts so the normal path can prove it avoids
  operand scraping while the suppression seam still covers fallback behavior.
- Inserted cleanup-call and consumed cleanup-descriptor reports now expose structured-vs-IR-fallback proof counts. The
  normal executable computed-loop path proves emitted cleanup and descriptor finalization through metadata, while the
  deliberate suppressed-metadata seam remains covered by IR fallback tests.
- Inserted cleanup handoff verification now exposes structured-vs-IR-comment provenance counts. A test-only handoff
  metadata suppression seam keeps the IR-comment fallback intentional and covered while the normal path proves handoffs
  from structured metadata.
- Computed cleanup report population now consumes a typed internal cleanup-proof model. The model bundles inserted
  handoff verification and verified cleanup-call operands before downstream cleanup gate, plan, render, inserted-call,
  and consumed-descriptor reports are formatted.
- The computed cleanup-proof model is now extracted into a reusable private pipeline component. Report formatting
  consumes the component output, and later production-oriented pipeline stages can consume the same typed proof bundle
  without depending on anonymous report state.
- Computed dynamic-array `for` audit collectors use production audit names for collected result metadata and helper
  functions. Fixture construction requests now use intent-named fields, while the older `test_only_dynamic_array_*`
  allocation/grow/deallocation snippet fields remain fixture-only renderers driven by explicit test-only options.
- Dynamic-array cleanup derivation, fixture parameter descriptors, and fixture bound-parameter cleanup emission use
  fixture-named internal option fields. Production descriptor cleanup planning, parameter descriptors, and cleanup
  emission keep separate production enablement fields.

## Consequences

- Dynamic sequence support can be added without changing the source grammar.
- Emitters have a single query for dynamic sequence element type, ownership, and mutation capability.
- View parameter indexing extracts the descriptor data pointer before element addressing. Length-aware bounds and
  dynamic iteration remain future work.
- Literal LLVM struct layout support sizes descriptor-shaped ABI values directly.
- Dynamic-array drop handling remains metadata-only under ADR-0005 until ownership/drop semantics authorize production
  cleanup calls.
- Dynamic-array runtime declarations are modeled but not emitted into modules until source-level construction,
  ownership, and cleanup lowering consume them.
- Module prelude emission supports dynamic-array runtime declarations only through an explicit internal operation list;
  the default list is empty, so ordinary modules do not gain these declarations until lowering requests them.
- LLVM IR emission records dynamic-array runtime operation requests separately from prelude emission. The collection
  pass currently returns an empty set until construction/lowering support has a proven reason to request allocation,
  growth, or deallocation declarations.
- Dynamic-array construction planning is metadata-only until construction lowering is enabled: it derives the finite
  `allocate` request operands from `DynamicArray<T>` source type metadata, the lowered element type, target-layout
  element size, and explicit initial capacity.
- A test-only LLVM emission seam can feed construction requests into that planner and surface the resulting operation
  request report. This may request the runtime declaration for audit coverage, but it still emits no allocation call
  instruction and does not expose new source syntax.
- A disabled allocation-call renderer can produce the exact LLVM `call` instruction text from a construction plan under
  test-only control. The rendered snippets are retained outside module IR until source-level construction lowering and
  ownership/drop authorization exist.
- A disabled descriptor-binding renderer models the future local descriptor `alloca` and `store` for an allocation
  result. Like the call renderer, it is retained outside module IR until construction lowering is authorized.
- Disabled descriptor-field projection helpers pin the `{ ptr, i64, i64 }` field order for data pointer, length, and
  capacity extraction. The snippets remain outside module IR until bounds checks and element access lowering consume
  the descriptor model.
- Disabled bounds-check renderers pin unsigned `i64` comparisons for future indexing, append-without-grow, and
  `length <= capacity` descriptor invariant checks. These snippets remain outside module IR until dynamic-array
  element access and growth lowering are authorized.
- A disabled element-address renderer pins future dynamic-array indexing as `getelementptr <element>, ptr <data>, i64
  <index>` after descriptor projection and bounds checks. The snippet remains outside module IR until element access
  lowering is authorized.
- A disabled element-load renderer pins the final future safe-indexing read as `load <element>, ptr <element.addr>`.
  The snippet remains outside module IR until element access lowering is authorized.
- A disabled element-store renderer pins future mutable indexing writes as `store <element> <value>, ptr
  <element.addr>`. The snippet remains outside module IR until mutable element access lowering is authorized.
- A disabled descriptor length-update renderer pins future append initialization as `add i64 <length>, 1` followed by
  `insertvalue { ptr, i64, i64 } <descriptor>, i64 <next.length>, 1`. The snippet remains outside module IR until
  dynamic-array mutation lowering is authorized.
- A disabled descriptor write-back renderer pins committing an updated dynamic-array descriptor back to its local slot
  as `store { ptr, i64, i64 } <updated>, ptr <descriptor.addr>`. The snippet remains outside module IR until
  dynamic-array mutation lowering is authorized.
- A disabled append sequence renderer composes append capacity checking, element addressing at current length, element
  store, descriptor length update, and descriptor write-back in order. The snippet remains outside module IR until
  dynamic-array mutation lowering is authorized.
- A disabled grow-call renderer pins the finite runtime call shape for capacity-failure handling as a C-compatible
  `sret` result plus `byval` prior descriptor. A disabled grow sequence currently doubles capacity, calls grow with the
  element size and next capacity, loads the returned descriptor, and writes it back to the local slot. The snippet
  remains outside module IR until dynamic-array growth semantics are authorized.
- A disabled append-with-grow sequence renderer pins the future branch shape for append mutation: check capacity,
  branch to grow only when needed, join on an active descriptor value, then perform the append store and descriptor
  update. The snippet remains outside module IR until dynamic-array control-flow and growth semantics are authorized.
- A disabled deallocation-call renderer pins the finite cleanup runtime call shape as
  `__orison_dynamic_array_deallocate(ptr, i64, i64)`. A disabled cleanup sequence currently extracts data, length, and
  capacity, then deallocates the backing storage with element size and capacity. Element drop walking remains future
  ownership/drop work.
- A disabled initialized-element drop-walk renderer pins a future cleanup loop over initialized indexes
  `0 <= index < length`. It computes each element address and emits only a planned-drop placeholder comment before
  deallocation; it does not emit drop calls or drop declarations until ownership/drop semantics authorize them.
- Dynamic-array element cleanup now feeds the existing drop-readiness metadata path for disabled test-only drop walks:
  owned element types add a metadata-only cleanup plan and planned element-drop action, while scalar and non-owning
  element types remain cleanup-neutral. This records future cleanup obligations without emitting drop calls or enabling
  `DynamicArray<T>` lowered source signatures.
- Dynamic-array element cleanup plans require positive semantic drop authorization in addition to emitted drop
  declaration metadata before readiness can be reported as authorized. Allowlist-only declaration metadata is
  insufficient for these owned-container element cleanup obligations.
- Pipeline-level drop cleanup authorization, readiness blocker, relation, and source-correlation reports can now carry
  disabled dynamic-array element cleanup blockers through the same report fields used by concurrency cleanup plans.
  This remains an internal test seam and does not add a public source syntax or production cleanup emission path.
- Pipeline smoke coverage also pins the positive metadata-only path: when a dynamic-array element cleanup has positive
  semantic drop authorization and emitted drop declaration metadata, readiness reports mark the cleanup authorized while
  generated IR still contains no dynamic-array element drop calls.
- Semantic analysis now records source-derived ownership facts for real `DynamicArray<T>` bindings: the owned container
  itself gets a planned drop site, and owned element types add an element planned drop site such as
  `items.element`. Scalar and non-owning element types do not add element drop sites.
- Disabled dynamic-array cleanup metadata can now carry the source owner name into its planned element-drop action, so
  readiness reports can correlate a real semantic site such as `items.element` with the internal cleanup plan while
  `DynamicArray<T>` signature lowering remains disabled.
- Semantic analysis now also records metadata-only dynamic-array descriptor origins for owned source bindings. These
  origins capture the source owner, full `DynamicArray<T>` type, element type, and declaration line so future lowering
  can connect a real binding descriptor to cleanup planning without relying on synthetic construction requests.
- Lowering now has a separate disabled descriptor-cleanup plan derived from semantic descriptor origins. This preserves
  the distinction between source-owned descriptor cleanup and allocation/construction planning while feeding the same
  metadata-only element-drop readiness path under test control.
- Descriptor-cleanup plans also record the expected local descriptor storage name, such as `%items.addr`, so future
  cleanup lowering can attach to the real addressable descriptor. This is still metadata-only and does not emit the
  local descriptor allocation or cleanup IR.
- A disabled descriptor-load cleanup renderer now composes a load from the expected descriptor storage, descriptor
  field projections, initialized-element drop walk placeholder, and deallocation call shape. The rendered snippet stays
  outside module IR until real descriptor storage and cleanup emission are authorized.
- Descriptor-origin cleanup readiness now separates container deallocation from element drops. Scalar element
  descriptors such as `DynamicArray<UInt32>` can report an authorized deallocation-only cleanup obligation with zero
  planned element-drop actions, while owned element descriptors still require semantic drop authorization.
- Descriptor-origin cleanup plans now label descriptor storage as predicted owner-local storage, such as `%items.addr`,
  rather than claiming a proven lowered binding. This keeps the metadata honest until real `DynamicArray<T>` descriptor
  ABI/storage lowering is enabled.
- A test-only dynamic-array parameter descriptor seam can lower `DynamicArray<T>` parameters as `{ ptr, i64, i64 }`,
  spill them to `%name.addr`, and mark matching semantic descriptor-origin cleanup plans as bound. The default
  production path still rejects `DynamicArray<T>` lowered function signatures.
- A second test-only seam can emit bound scalar/non-owning dynamic-array parameter cleanup at normal function returns:
  it loads the descriptor from `%name.addr` and calls `__orison_dynamic_array_deallocate` before `ret`. Owned element
  cleanup emission remains disabled until element drop authorization and sequencing are complete.
- The same test-only cleanup seam can now emit owned-element drop walking for bound `DynamicArray<T>` parameters when
  semantic drop lowering authorization is present. The generated loop calls the authorized element drop ABI for each
  initialized element before descriptor deallocation; without authorization, owned-element cleanup emission remains
  suppressed.
- Pipeline test-only semantic drop authorizations take precedence over automatically derived blocked authorizations so
  internal lowering seams can model the positive authorized path without requiring production source drop syntax first.
- Bound dynamic-array parameter cleanup is now pinned across normal returns, explicit `Unit` returns, and guard-failure
  returns under the test-only cleanup emission seam. This keeps all covered function-exit paths routed through the same
  descriptor cleanup hook before any production dynamic-array signature support is enabled.
- Branch-local return coverage now pins `defer` replay before bound dynamic-array descriptor cleanup in non-final `if`
  arms and `switch` cases. The descriptor deallocation remains test-only, but ordering now matches the existing
  function-exit cleanup model.
- Loop-control coverage now pins that `break` and `continue` replay branch-local `defer` blocks without cleaning bound
  dynamic-array parameters. Descriptor cleanup remains tied to the later function-exit path while the parameter remains
  live after loop control transfers.
- Authorized owned-element cleanup coverage now pins early-return paths for bound `DynamicArray<Payload>` parameters:
  guard failures and non-final `if` arm returns emit the element drop walk before descriptor deallocation on each
  function-exit branch, with branch-local `defer` replay still ordered before container cleanup.
- Authorized owned-element cleanup coverage now also pins explicit `Unit` returns and `switch` case returns for bound
  `DynamicArray<Payload>` parameters. Each covered return emits the element drop walk before descriptor deallocation,
  and branch-local `switch` defers still replay before owned-container cleanup.
- Bound dynamic-array parameter cleanup planning is now isolated from function emission in a dedicated lowering module.
  Function returns delegate to that planner after concurrency and `defer` cleanup, preserving the existing test-only
  sequencing while giving production enablement a single audited attachment point.
- Branch joins for owned dynamic-array transfer now require every continuing branch/case to agree on the consumed
  binding set before cleanup planning observes the post-branch state. Matching moves across all continuing paths are
  accepted; move/no-move mismatches are rejected rather than choosing an unsafe unconditional cleanup policy.
- Consumed owned binding tracking has been extracted into a reusable lowering ownership-transfer state. Dynamic arrays
  remain the first integrated cleanup consumer, but the branch-join and post-move diagnostic machinery no longer depends
  on a dynamic-array-specific function-state field.
- The reusable ownership-transfer state now also derives stable owned aggregate member keys for record fields and choice
  payloads. Record-field reads consume those keys for use-after-move diagnostics before aggregate IR is emitted; source
  syntax that produces aggregate-field moves remains separate future work.
- Direct record-field call arguments now produce those member keys when the callee parameter expects the field's owned
  source type. This gives `box.payload` transfers a source-backed producer while keeping choice-payload production and
  index-containing aggregate-field transfer as follow-up work.
- Record-field transfer production and diagnostics now cover nested member-only paths such as `box.inner.payload`.
  Paths that include indexing remain excluded until element-level ownership transfer has dedicated safety rules.
- Choice constructor-pattern payload binding now produces owned payload transfer keys for named choice subjects, such as
  `maybe.Some.value`, without changing switch pattern syntax, planning, or exhaustiveness behavior.
- Whole-binding expression reads now check consumed owned descendant keys. Reusing a choice after an owned payload
  destructure is rejected with the precise consumed payload key, while preserving the existing branch-join set model.
- Driver-level source coverage now pins that post-destructure failure for a named choice payload carrying a lowerable
  record: `Loaded(payload)` consumption rejects later `holder` reuse with `holder.Loaded.payload`.
- Contextual function-signature coverage now pins module-local choice parameters with aggregate payload ABI, so
  `Holder` can be passed as a parameter using the same `{ i32, %record.Payload }` representation as locals and returns.
  Positive driver coverage passes `Holder` to `classify(holder)` where the callee switches over `Loaded(payload)`.
- Final `switch` ownership joins normalize owned choice-payload destructure keys across continuing cases for the
  switched subject. This keeps post-switch reuse conservative without rejecting valid variant-specific payload matches.
- Direct control-flow smoke coverage now verifies that post-switch reads of the original choice subject are still
  rejected with the precise consumed payload key.
- Non-value `switch` ownership joins now normalize consumed descendants of the named switched subject, including owned
  choice-payload destructure keys, and driver coverage pins post-switch source reuse as the same precise diagnostic.
- Ownership-transfer smoke coverage pins the normalization below the CLI path by merging a consumed
  `holder.Loaded.payload` case with an otherwise empty continuing case.
- Final and non-value `switch` joins now share the ownership-transfer descendant normalization helper instead of
  carrying parallel switch-specific implementations.
- Ownership-join mismatch diagnostics now say `owned transfers must match` instead of naming only `DynamicArray`,
  matching the broader aggregate-descendant transfer model.
- Driver aggregate-field coverage now pins that generalized `if branch ownership mismatch` diagnostic for a
  non-`DynamicArray` record-field transfer mismatch across continuing branches.
- Driver aggregate-field coverage now also pins the generalized `switch case ownership mismatch` diagnostic for a
  non-`DynamicArray` record-field transfer mismatch across continuing cases.
- Direct control-flow smoke coverage now pins the same aggregate-descendant `if` and `switch` ownership mismatch
  diagnostics below the CLI layer.
- Direct control-flow smoke coverage now also pins balanced aggregate-descendant `if` and `switch` ownership joins
  below the CLI layer.
- Direct control-flow smoke coverage now pins post-merge whole-owner reuse rejection after balanced
  aggregate-descendant `if` and `switch` transfers.
- Driver aggregate-field coverage now pins the same post-merge whole-owner reuse rejection after balanced
  aggregate-descendant `if` and `switch` transfers through the CLI lowering path.
- Driver aggregate-field coverage now pins nested aggregate-descendant post-merge reuse rejection for
  `nested.box.payload` after balanced `if` and `switch` transfers.
- Driver aggregate-field coverage now pins nested aggregate-descendant `if` and `switch` ownership mismatch
  diagnostics for `nested.box.payload`.
- Driver aggregate-field coverage now pins scalar-terminal nested member call success for `nested.box.count`, proving
  scalar field arguments do not trigger ownership-transfer diagnostics.
- Driver aggregate-field coverage now pins scalar-terminal nested member failure paths for `nested.box.count` and
  `nested.box.count.payload`, proving invalid scalar paths stay out of ownership-transfer diagnostics at the CLI
  lowering boundary.
- Semantic analysis now rejects scalar member paths such as `total.status` and `nested.box.count.payload` with
  source-level `type 'UInt32' has no member 'status'` and `type 'UInt32' has no member 'payload'` diagnostics before
  lowering.
- Semantic and CLI coverage now reject known record receivers with unknown fields, such as `header.missing`, while
  unresolved placeholder receiver types continue to avoid cascade diagnostics.
- Semantic and CLI coverage now pin the same unknown-field diagnostic for concrete generic record receivers such as
  `Box<UInt32>` through `box.missing`.
- Semantic and CLI coverage now reject unknown fields on pointer-backed declared-record receivers such as
  `Pointer<Registers>` through `regs.missing`, while preserving valid pointer aggregate field access.
- Semantic type inference now resolves pointer-backed record fields before validating chained member access, so
  `regs.status.missing` reports `type 'UInt32' has no member 'missing'` before lowering.
- Semantic and CLI coverage now pin the same pointer-backed field inference for concrete generic records, so
  `Pointer<Box<UInt32>>.value.missing` resolves `value` to `UInt32` before reporting the missing member.
- Semantic and CLI coverage now reject unknown fields in null-safe member chains, so `user?.profile?.missing` reports
  `type 'Profile' has no member 'missing'` before lowering.
- Semantic and CLI coverage now reject scalar continuations in null-safe member chains, so
  `user?.profile?.rating?.missing` reports `type 'UInt32' has no member 'missing'` before lowering.
- Semantic and CLI coverage now reject null-safe access on non-`Maybe` receivers, so `profile?.rating` reports
  `null-safe access requires Maybe base: Profile` before lowering.
- Semantic and CLI coverage now pin concrete generic payload inference in null-safe chains, so
  `box?.value?.missing` through `Maybe<Box<UInt32>>` reports `type 'UInt32' has no member 'missing'` before lowering.
- Semantic and CLI coverage now unwrap concrete generic `Maybe` payloads for null-safe member-call lookup, so
  `box?.missing()` reports `type 'Box<UInt32>' has no method 'missing'` and `box?.value?.missing()` reports
  `type 'UInt32' has no method 'missing'` before lowering.
- Semantic and CLI coverage now pin argument checking for concrete generic null-safe member calls, so
  `box?.scale(true)` through `Maybe<Box<UInt32>>` reports
  `method argument 'delta' type 'Bool' does not match declared type 'UInt32'` before lowering.
- Semantic and CLI coverage now pin arity checking for concrete generic null-safe member calls, so `box?.scale()` and
  `box?.scale(1 as UInt32, 2 as UInt32)` report expected-versus-actual method argument counts before lowering.
- Semantic and CLI coverage now pin positive lowering for concrete generic null-safe member calls, so
  `box?.scale(5 as UInt32)` through `Maybe<Box<UInt32>>` emits the monomorphized `method.Box_UInt32_.scale` call and
  merges the result as `Maybe<UInt32>`.
- Semantic and CLI coverage now pin aggregate-return lowering for concrete generic null-safe member calls, so
  `box?.bump(5 as UInt32)` and `box?.pair(7 as UInt32)` wrap `Box<UInt32>` and `Array<Box<UInt32>, 2>` method results
  in `Maybe` merge IR.
- Semantic and CLI coverage now pin approved chained field access after concrete generic null-safe aggregate-return
  calls, so `box?.bump(5 as UInt32)?.value` lowers to `Maybe<UInt32>` without introducing any null-safe index syntax.
- Semantic and CLI coverage now reject ordinary indexing on concrete generic null-safe aggregate-return values before
  lowering, so `box?.pair(7 as UInt32)[0 as UInt64]` reports that `Maybe<Array<Box<UInt32>, 2>>` is not an indexable
  base.
- Source-type query coverage now pins the same concrete generic null-safe aggregate-return chain metadata:
  `box?.bump(5 as UInt32)` recovers `Maybe<Box<UInt32>>`, `box?.bump(5 as UInt32)?.value` recovers `Maybe<UInt32>`,
  `box?.pair(7 as UInt32)` recovers `Maybe<Array<Box<UInt32>, 2>>`, and direct indexing that `Maybe` result has no
  element source type.
- Null-safe plan and expression-emitter coverage now pin `box?.bump(5 as UInt32)?.value` below the CLI layer,
  including the `Box<UInt32>` field segment and monomorphized `method.Box_UInt32_.bump` call feeding a
  `Maybe<UInt32>` merge.
- Runnable CLI coverage now consumes `box?.bump(5 as UInt32)?.value` through explicit `switch` handling for both
  present and empty `Maybe<Box<UInt32>>` inputs, pinning the generic null-safe aggregate-return path through linked
  execution.
- `examples/local_null_safe_generic_aggregate.or` now exposes the same path as a checked-in canonical pipeline demo
  across LLVM emission, object emission, direct `run`, and retained `--build` execution.
- Semantic and CLI coverage now reject ordinary field access after a concrete generic null-safe aggregate-return call,
  so `box?.bump(5 as UInt32).value` reports that `Maybe<Box<UInt32>>` has no `value` member before lowering.
- Semantic and CLI coverage now reject ordinary method calls after a concrete generic null-safe aggregate-return call,
  so `box?.bump(5 as UInt32).scale(1 as UInt32)` reports that `Maybe<Box<UInt32>>` has no `scale` method before
  lowering.
- Semantic and CLI coverage now pin declared choice receiver diagnostics beyond `Maybe<T>`, so `Result<UInt32>.value`
  and `Result<UInt32>.scale(1 as UInt32)` report missing member/method diagnostics before lowering.
- `examples/local_result_choice_switch.or` now pins generic `Result<UInt32>` construction and explicit switch payload
  consumption as a checked-in frontend example while backend generic choice local lowering remains pending.
- Generic concrete choice instantiations with the existing finite single-payload ABI now lower for function returns,
  local constructors, and explicit switch payload consumption. `local_result_choice_switch.or` now emits and runs
  through the backend while `Maybe<T>` remains on its dedicated null-safe `{ i1, payload }` ABI path.
- Concrete generic choices whose single-payload variants use distinct finite scalar/fixed LLVM payload types now lower
  through an explicit `{ i32, [N x i8] }` tagged payload-buffer ABI. The checked-in
  `local_result_distinct_choice_switch.or` example pins `Result<UInt32, Bool>` construction and switch payload recovery
  through linked execution.
- Distinct concrete generic choice payload buffering now sizes record payload variants with full lowering context
  record layouts. `local_result_distinct_record_choice_switch.or` pins `Result<Payload, Flag>` construction and switch
  payload recovery through linked execution.
- Distinct concrete generic choice payload buffering now also covers fixed-array payload variants whose elements are
  records. `local_result_array_payload_choice_switch.or` pins `Result<Array<Payload, 2>, Payload>` construction and
  array payload recovery through linked execution.
- Concrete choice variants with multiple fixed payload fields now lower by aggregating each variant payload before
  inserting it into the outer tagged choice payload slot. Distinct variant payload shapes still use the same finite
  `{ i32, [N x i8] }` buffer ABI, and `local_result_multi_payload_choice_switch.or` pins constructor emission plus
  multi-binding switch recovery through linked execution.
- Expected-choice semantic validation now treats declared function calls returning the expected choice type as ordinary
  calls rather than choice constructors. `local_result_multi_payload_choice_function_flow.or` pins multi-payload choice
  values across function returns, parameter passing, call arguments, and downstream switch recovery.
- Final ternary and `switch` branch production now has checked-in backend coverage for the same multi-payload choice
  ABI. `local_result_multi_payload_choice_branch_flow.or` pins branch phi values, call passing, and downstream
  payload-pattern recovery for `Result<UInt32>`.
- Mutable local reassignment now has checked-in backend coverage for multi-payload choice values across `if` and
  `switch` branches. `local_result_multi_payload_choice_reassignment.or` pins stores back into a `Result<UInt32>`
  local before downstream payload-pattern recovery.
- Record fields containing multi-payload choice values now have checked-in backend coverage through construction,
  mutable field assignment, and field-access `switch` recovery. `local_result_multi_payload_choice_record_field.or`
  pins `Holder.result: Result<UInt32>` across record constructors, field stores, calls, and payload binding recovery.
- Fixed arrays containing multi-payload choice values now have checked-in backend coverage through array literals,
  indexed assignment, calls, and indexed-read payload recovery. `local_result_multi_payload_choice_array_element.or`
  pins `Array<Result<UInt32>, 2>` values using the finite tagged payload-buffer ABI.
- Nested record-field fixed arrays containing multi-payload choice values now have checked-in backend coverage through
  record construction, nested indexed assignment, calls, and indexed-read payload recovery.
  `local_result_multi_payload_choice_record_array.or` pins `Holder.results: Array<Result<UInt32>, 2>`.
- Fixed arrays of records containing multi-payload choice fields now have checked-in backend coverage through array
  literals, indexed record-field assignment, calls, and indexed field-read payload recovery.
  `local_result_multi_payload_choice_array_record.or` pins `Array<Holder, 2>` with `Holder.result: Result<UInt32>`.
- Nested fixed arrays of records containing multi-payload choice fields now have checked-in backend coverage through
  nested array literals, multi-level indexed record-field assignment, calls, and indexed field-read payload recovery.
  `local_result_multi_payload_choice_nested_array_record.or` pins `Array<Array<Holder, 2>, 2>`.
- Scalar/non-owning `DynamicArray<T>` choice payloads now lower through the finite descriptor ABI
  `{ ptr, i64, i64 }` at return, parameter, annotated `let`, and annotated `var` boundaries. The
  `choice_dynamic_array_payload*.or` fixtures pin accepted `Buffered.Ready(values: DynamicArray<UInt32>)` ABI use, and
  constructor payload moves now suppress source descriptor cleanup after insertion into the choice value.
- Owned-element `DynamicArray<T>` choice payloads now lower through the same descriptor ABI for exact descriptor
  payload variants, and addressable choice owners emit tag-guarded nested descriptor cleanup. The
  `choice_dynamic_array_owned_payload.or` fixture pins `Buffered.Ready(values: DynamicArray<Payload>)` with
  source-backed element drops followed by descriptor deallocation.
- Distinct byte-buffer choice payload storage now reloads owned-element `DynamicArray<T>` descriptors from the finite
  `{ i32, [N x i8] }` payload slot before tag-guarded nested cleanup. The
  `choice_dynamic_array_distinct_payload.or` fixture pins `Buffered.Ready(values: DynamicArray<Payload>)` alongside a
  distinct scalar variant and verifies source-backed element drops followed by descriptor deallocation.
- Switch cases that bind an owned-element `DynamicArray<T>` choice payload now seed a scoped descriptor cleanup plan for
  returning case bodies. Branch binding scopes restore temporary cleanup plans between cases, and consumed choice
  payloads suppress parent nested cleanup so pattern extraction does not double-clean the moved descriptor.
- Local DynamicArray cleanup planning now skips descriptors already finalized by computed cleanup handoff metadata,
  preserving the single-deallocation invariant for computed `for` loops and final function cleanup.
- Value-producing switch cases that bind owned-element `DynamicArray<T>` choice payloads now have fixture coverage for
  passing the bound descriptor onward to a callee. The case-local and parent choice cleanup plans remain suppressed
  after the transfer, preserving single ownership across the branch merge.
- Final switch cases that return a bound owned-element `DynamicArray<T>` choice payload now mark the branch-local
  payload binding consumed before scoped case cleanup. The `return_switch_payload` fixture pins descriptor phi return
  without cleaning the returned payload alias or parent choice payload.
- The `choice_dynamic_array_return_payload_run.or` fixture now links and runs the same owned-element payload return
  transfer. It constructs a non-empty `DualBuffered.Primary`, returns the descriptor through `switch`, observes
  `.length()`, and lets the returned local own final element/drop cleanup.
- The same fixture now covers both `DualBuffered.Primary` and `DualBuffered.Secondary` return paths plus mutable
  reassignment of a returned `DynamicArray<Payload>` owner. Reassignment emits source-backed element drops and
  descriptor deallocation for the overwritten descriptor before storing the replacement descriptor.
- Aggregate assignment targets now carry deterministic cleanup-owner labels for member/index paths. The
  `dynamic_array_field_reassignment_run.or` fixture pins scalar `DynamicArray<UInt32>` record-field overwrite cleanup:
  the overwritten descriptor is deallocated before the replacement descriptor is stored.
- Semantic Drop-site collection now derives direct record-field `DynamicArray<T>` element owners such as
  `holder.values.element`. The `dynamic_array_owned_field_reassignment_run.or` fixture pins source-backed element drops
  plus descriptor deallocation before an owned `DynamicArray<Payload>` field replacement is stored.
- Local record bindings now seed direct `DynamicArray<T>` field descriptor cleanup plans for function-exit cleanup. The
  `dynamic_array_owned_field_scope_cleanup_run.or` fixture pins source-backed element drops and descriptor deallocation
  when a `Holder.values: DynamicArray<Payload>` field reaches final scope exit without explicit reassignment.
- Local record-field cleanup seeding now recurses through nested record fields. The
  `dynamic_array_owned_nested_field_scope_cleanup_run.or` fixture pins final-scope element drops and descriptor
  deallocation for `Outer.inner.values: DynamicArray<Payload>`.
- Local record-field cleanup seeding now also unrolls fixed arrays of records. The
  `dynamic_array_owned_indexed_field_scope_cleanup_run.or` fixture pins final-scope element drops and descriptor
  deallocation for `Outer.items[0].values` and `Outer.items[1].values`.
- Fixed-array record fields can now contain direct `DynamicArray<T>` descriptor elements. The
  `dynamic_array_owned_direct_indexed_scope_cleanup_run.or` fixture pins source-backed element drops and descriptor
  deallocation for each `Holder.values` element.
- Fixed-array record-field reassignment now cleans direct `DynamicArray<T>` descriptor elements before storing the
  replacement array. The `dynamic_array_owned_direct_indexed_field_reassignment_run.or` fixture pins per-element
  source-backed drops and descriptor deallocation before the replacement `Holder.values` store.
- Fixed-array indexed element reassignment now has direct owned-descriptor coverage. The
  `dynamic_array_owned_direct_indexed_element_reassignment_run.or` fixture pins old `Holder.values[0]` descriptor
  cleanup before storing the replacement element descriptor.
- Fixed-array indexed record-element field reassignment now uses the same literal-index owner labels. The
  `dynamic_array_owned_indexed_record_element_field_reassignment_run.or` fixture pins old
  `Holder.items[0].values` descriptor cleanup before storing the replacement field descriptor.
- Fixed-array indexed nested record-field reassignment now preserves literal-index owner labels through deeper member
  paths. The `dynamic_array_owned_indexed_nested_record_field_reassignment_run.or` fixture pins old
  `Holder.items[0].inner.values` descriptor cleanup before storing the replacement field descriptor.
- Fixed-array indexed nested record sibling-field reassignment now pins the same path for a second owned descriptor.
  The `dynamic_array_owned_indexed_nested_record_sibling_field_reassignment_run.or` fixture covers
  `Holder.items[0].inner.spare` cleanup before storing the replacement field descriptor.
- Computed fixed-array indexed nested record sibling-field reassignment now normalizes fixed-array element owner labels
  for Drop authorization while keeping source type and ABI symbol checks exact. The
  `dynamic_array_owned_computed_index_nested_record_sibling_field_reassignment_run.or` fixture pins
  `Holder.items[index].inner.spare` cleanup before storing the replacement field descriptor.
- DynamicArray-indexed record-field reassignment now projects the selected owned element through descriptor load,
  bounds check, and element address lowering before field cleanup. Semantic Drop-site collection records nested
  descriptor fields below owned DynamicArray element records, and the
  `dynamic_array_owned_dynamic_index_record_field_reassignment_run.or` fixture pins
  `items[index].values` cleanup before replacement storage.
- Nested DynamicArray-indexed record-field reassignment now recurses through descriptor fields below owned DynamicArray
  element records nested inside other owned DynamicArray element records. The
  `dynamic_array_owned_nested_dynamic_index_record_field_reassignment_run.or` fixture pins
  `groups[group_index].items[item_index].values` cleanup before replacement storage.
- Nested DynamicArray-indexed sibling-field reassignment now covers a second owned descriptor field under the same
  nested dynamic owner path. The
  `dynamic_array_owned_nested_dynamic_index_sibling_field_reassignment_run.or` fixture pins
  `groups[group_index].items[item_index].spare` cleanup before replacement storage.
- Nested DynamicArray-indexed whole-record reassignment now pins cleanup of every owned descriptor field inside the
  replaced element before storing the replacement record. The
  `dynamic_array_owned_nested_dynamic_index_multi_field_record_reassignment_run.or` fixture also runs end to end now
  that record-constructor returns consume local `DynamicArray<T>` field arguments instead of cleaning moved descriptors
  in the callee.
- Returned record constructors now also consume nested owned record arguments that contain DynamicArray descriptors.
  The `dynamic_array_owned_returned_nested_record_field_move_run.or` fixture pins `Outer(inner)` without stale
  `inner.values` or `inner.spare` cleanup in the callee, while retaining cleanup under the receiving `outer.inner`
  owner.
- Returned record constructors now also consume fixed-array descendants below owned record arguments. The
  `dynamic_array_owned_returned_fixed_array_record_field_move_run.or` fixture pins `Outer(items)` without stale
  `items.elementN.values` or `items.elementN.spare` cleanup in the callee, while retaining cleanup under the receiving
  `outer.items.elementN` owner.
- Record constructors now consume fixed-array descendants below owned record arguments on the general expression path.
  The `dynamic_array_owned_constructor_fixed_array_record_field_move_run.or` fixture pins both local initialization and
  assignment with `Outer(items)` without later cleanup under moved source owners, while preserving replacement and final
  cleanup under `outer.items.elementN`.
- Return lowering now relies on the same general record-constructor expression transfer path. The returned nested and
  fixed-array record fixtures continue to pin callee cleanup suppression without a return-specific constructor helper.
- Record constructor argument cleanup transfer now accepts member-only owned aggregate paths. The
  `dynamic_array_owned_constructor_member_path_move_run.or` fixture pins `Outer(holder.items)` without stale cleanup
  under `holder.items.elementN`, while retaining replacement and final cleanup under `outer.items.elementN`.
- Constructor member-path move diagnostics now reject reusing `holder.items` after `Outer(holder.items)`. The
  `dynamic_array_owned_constructor_member_path_reuse_rejected.or` fixture pins the user-written
  `use after move: holder.items` diagnostic while cleanup metadata keeps descendant descriptor ownership.
- Record constructor argument cleanup transfer now has explicit nested member-path coverage. The
  `dynamic_array_owned_constructor_nested_member_path_move_run.or` fixture pins `Outer(nested.holder.items)` cleanup
  handoff, and the paired rejected fixture pins `use after move: nested.holder.items`.
- Record constructor indexed ownership moves now support fixed-array decimal literal element transfers. The
  `dynamic_array_owned_constructor_indexed_member_path_move_run.or` fixture pins `Outer(holder.items[0])` cleanup
  handoff to `outer.item` while preserving sibling cleanup under `holder.items.element1`.
- Record constructor literal-index partial ownership now has same-element and sibling proof coverage. Reusing
  `holder.items[0]` after transfer reports `use after move: holder.items.element0`, while moving `holder.items[1]`
  after `holder.items[0]` remains valid.
- Record constructor computed indexed ownership moves are accepted when runtime-index partial ownership and cleanup
  lowering are available. The `dynamic_array_owned_constructor_computed_index_member_path_move_run.or` fixture pins
  `Outer(holder.items[index])` through production execution.
- Single-payload choice constructor indexed ownership moves now support fixed-array decimal literal element transfers.
  The `choice_constructor_indexed_member_path_move_run.or` fixture pins `Some(holder.items[0])` cleanup handoff to
  `selected.Some.item` while preserving sibling cleanup under `holder.items.element1`.
- Single-payload choice constructor literal-index partial ownership now mirrors record constructor coverage: same-element
  reuse reports `use after move: holder.items.element0`, and sibling transfer cleanup moves under `sibling.Some.item`.
- Single-payload choice constructor computed indexed ownership moves are accepted when runtime-index partial ownership
  and cleanup lowering are available. The `choice_constructor_computed_index_member_path_move_run.or` fixture pins
  `Some(holder.items[index])` through production execution.
- Choice constructor payload cleanup transfer now accepts member-only owned aggregate paths for directly lowered
  dynamic-array payloads. The `choice_constructor_member_path_move_run.or` fixture pins `Some(holder.values)` cleanup
  handoff to `selected.Some.values`, and the paired rejected fixture pins `use after move: holder.values`.
- Choice payload cleanup emission now recurses through fixed arrays and records. The
  `choice_constructor_nested_member_path_move_run.or` fixture pins `Some(holder.items)` cleanup handoff for
  `Array<RecordWithDynamicArray, N>` payloads under `selected.Some.items.elementN.field`.
- Multi-payload choice constructor cleanup now has explicit tuple-payload extraction coverage. The
  `choice_constructor_multi_payload_nested_member_path_move_run.or` fixture pins
  `Ready(holder.items, 7 as UInt32)` cleanup handoff under `selected.Ready.items.elementN.field` while preserving the
  scalar payload slot.
- Multi-payload choice constructor reuse diagnostics now cover moved nested payloads. The
  `choice_constructor_multi_payload_nested_member_path_reuse_rejected.or` fixture pins a second
  `Ready(holder.items, 11 as UInt32)` with `use after move: holder.items`.
- Multi-payload choice constructor indexed ownership moves now support fixed-array decimal literal element transfers in
  the first payload slot. The `choice_constructor_multi_payload_indexed_member_path_move_run.or` fixture pins
  `Ready(holder.items[0], 7 as UInt32)` cleanup handoff to `selected.Ready.item` while preserving sibling cleanup under
  `holder.items.element1`.
- Multi-payload choice constructor literal-index partial ownership now has same-element and sibling proof coverage. The
  `choice_constructor_multi_payload_indexed_member_path_reuse_rejected.or` fixture pins
  `use after move: holder.items.element0`, while sibling run fixtures pin moving `holder.items[1]` after
  `holder.items[0]` in both payload positions.
- Multi-payload choice constructor computed indexed ownership moves are accepted when runtime-index partial ownership
  and cleanup lowering are available. The `choice_constructor_multi_payload_computed_index_member_path_move_run.or`
  fixture pins `Ready(holder.items[index], 7 as UInt32)` through production execution.
- Multi-payload choice constructor cleanup now has symmetric payload-index coverage. The
  `choice_constructor_multi_payload_second_nested_member_path_move_run.or`,
  `choice_constructor_multi_payload_second_nested_member_path_reuse_rejected.or`, and
  `choice_constructor_multi_payload_second_indexed_member_path_move_run.or` fixtures pin
  `Ready(7 as UInt32, holder.items)` transfer, reuse, and `Ready(7 as UInt32, holder.items[0])` indexed transfer
  behavior.
- Multi-payload choice constructor second-slot computed indexed ownership moves are accepted when runtime-index partial
  ownership and cleanup lowering are available. The
  `choice_constructor_multi_payload_second_computed_index_member_path_move_run.or` fixture pins
  `Ready(7 as UInt32, holder.items[index])` through production execution.
- Multi-variant choice constructor cleanup now has explicit tag-gated nested payload coverage. The
  `choice_constructor_multi_variant_nested_member_path_move_run.or` fixture pins `Secondary(holder.items)` cleanup
  handoff while retaining inactive `Primary(...)` cleanup blocks behind their own tag checks.
- Multi-variant choice constructor reuse diagnostics now remain constructor-agnostic after a nested payload move. The
  `choice_constructor_multi_variant_nested_member_path_reuse_rejected.or` fixture pins `Secondary(holder.items)`
  followed by `Primary(holder.items)` with `use after move: holder.items`.
- Multi-variant single-payload choice constructor indexed ownership moves now share the fixed-array decimal literal
  element transfer path. The `choice_constructor_multi_variant_indexed_member_path_move_run.or` fixture pins
  `Secondary(holder.items[0])` cleanup handoff under the active variant while preserving sibling cleanup under
  `holder.items.element1`.
- Multi-variant choice constructor literal-index partial ownership now mirrors the single-variant path. Reusing
  `holder.items[0]` after `Secondary(holder.items[0])` reports `use after move: holder.items.element0`, while moving
  `holder.items[1]` into `Primary(...)` remains valid.
- Computed-index constructor ownership moves are accepted across record, single-payload choice, multi-payload choice,
  and multi-variant choice constructors once runtime-index partial-owner metadata and cleanup lowering can skip the
  moved element while still cleaning every remaining element. The
  `choice_constructor_multi_variant_computed_index_owned_member_path_move_run.or` fixture pins owned multi-variant
  coverage.
- Runtime-index partial-owner metadata now exists behind that rejection boundary. The model records owner, index
  expression, element source type, moved source type, cleanup strategy, and disabled constructor-move status, and the
  multi-variant computed-index fixture pins the rendered diagnostic metadata without enabling the move.
- Runtime-index cleanup-skip planning now derives from the partial-owner metadata and records the owner, index
  expression, element source type, moved source type, skip operation, and disabled production-cleanup status. The same
  computed-index fixture pins the rendered plan while constructor moves remain rejected.
- Runtime-index cleanup proof gates now validate owner, index expression, matching element/moved types, and supported
  skip operation. The gate can report complete prerequisites while lowering remains disabled, preserving the rejection
  boundary until runtime-index cleanup emission exists.
- Runtime-index cleanup emission sketches now derive from complete proof gates and render the intended report-only
  sequence: load owner length, iterate cleanup indexes, skip the moved runtime index, drop live elements, then
  deallocate the owner. Production emission remains disabled.
- Runtime-index cleanup capabilities now consume the complete proof gate plus emission sketch and expose one disabled
  production toggle. They can report ready prerequisites while keeping computed-index constructor moves rejected.
- Runtime-index cleanup audit reports now render partial-owner metadata, cleanup-skip plans, proof gates, emission
  sketches, and disabled capabilities from `OwnershipTransferState`, giving future pipeline/driver integration a
  structured report hook outside the rejection diagnostic.
- Runtime-index cleanup audit metadata now flows through function emission, LLVM emission, pipeline results, and the
  `--runtime-indexed-cleanup-audit` driver command. The command exits successfully for the computed-index rejection
  fixture and prints the structured report without relying on the ordinary lowering diagnostic text.
- Runtime-index cleanup capability metadata now also flows as typed pipeline state: capability count, prerequisite
  readiness, production-enable status, and the underlying capability records are available without parsing report text.
- Runtime-index cleanup emission planning is now typed separately from the report sketch. The plan records five named
  operations, prerequisite readiness, and disabled production status for future IR emission.
- Runtime-index cleanup emission plans now carry five comment-only IR preview lines. The preview is exposed as typed
  metadata and is not appended to module IR while production emission remains disabled.
- Runtime-index cleanup production emission now has an explicit disabled-by-default pipeline/lowering gate. Pipeline
  state reports whether the gate was requested, so complete preview metadata still proves emission is blocked by policy.
- Runtime-index cleanup emission plans now expose the first gated IR slice for length loading. The slice appears only
  when the explicit production gate is requested and prerequisites are ready, while the computed-index constructor move
  rejection boundary remains in place.
- Runtime-index cleanup gated IR metadata now extends through the cleanup-loop block skeleton: entry branch, condition
  block, cleanup index PHI, and length bounds comparison are visible behind the explicit gate.
- Runtime-index cleanup gated IR metadata now includes the moved-index skip decision: cleanup index comparison,
  branch-to-skip/drop labels, and typed pipeline readiness are exposed without accepting computed-index moves.
- Runtime-index cleanup gated IR metadata now includes live-element drop intent: element address calculation and
  source Drop call planning are visible behind the explicit gate while normal compilation stays rejected.
- Runtime-index cleanup gated IR metadata now includes the cleanup tail: convergence to the continue block, next-index
  increment, loop backedge, exit block, and descriptor deallocation intent remain behind the explicit gate.
- Runtime-index cleanup emission now carries a structured IR plan with named blocks, SSA values, callees, readiness
  flags, and pipeline counts. Rendered gated lines remain a verification artifact rather than the only bridge to future
  emitter integration.
- Runtime-index cleanup now has an emitter-facing renderer that consumes the structured IR plan and reproduces the
  gated verification artifact. Future production integration can replace artifact comparison with real module emission.
- Runtime-index cleanup IR rendering now flows through pipeline state from the structured plan. The pipeline still
  compares the rendered output with the gated artifact field, keeping the artifact as a regression guard while
  production-facing consumers read the structured renderer output.
- Runtime-index cleanup rendered IR now has a guarded module-IR artifact state that remains separate from module
  `ir_text`. The artifact is populated only when structured plans are complete and still match the gated verification
  artifact.
- Runtime-index cleanup module-IR artifact insertion now has an explicit pipeline gate. The gate can prove insertion
  readiness from artifact availability and render parity, but rendered lines still remain separate from module `ir_text`
  until actual module insertion is implemented.
- Runtime-index cleanup insertion now exposes a non-mutating module-IR preview. The preview records the append-point
  line index and projected module line count while leaving module `ir_text` unchanged.
- Runtime-index cleanup insertion now produces a separate candidate module-IR string when the preview is enabled. The
  candidate contains the rendered cleanup lines, while the emitted module `ir_text` remains unchanged.
- Runtime-index cleanup candidate IR now has a verifier that checks the rendered cleanup anchor appears exactly once in
  the candidate and remains absent from emitted module `ir_text`.
- Runtime-index cleanup module insertion now has an aggregate production-readiness signal. It can report a verified
  candidate as ready while keeping production readiness blocked until module mutation is explicitly implemented.
- The `--runtime-indexed-cleanup-audit` driver report now includes the aggregate module-IR production-readiness line,
  exposing insertion gate, preview, candidate, verification, and module-mutation status.
- Driver smoke coverage now pins the runtime-index cleanup emission-plan audit line, including lowerable slices,
  structured-plan completion, and the gated IR line count.
- Runtime-index cleanup module mutation now has an explicit disabled-by-default pipeline gate. When enabled after
  candidate verification, it copies the verified candidate into module `ir_text` and marks production readiness ready.
- Runtime-index computed constructor moves originally used an explicit disabled-by-default acceptance gate. Ordinary
  production emission now accepts the proven constructor-move slices covered by the driver smoke suite.
- The former gated executable smoke fixture for accepted multi-variant computed-index constructor moves has been
  retired from the driver. Ordinary production `run` now covers the accepted runtime-indexed constructor-move path, and
  production failure assertions cover the matching post-move reuse diagnostic.
- Runtime-index partial-owner reuse now reports `use after move: holder.items[index]` when the accepted move path later
  reads the same owner/index pair.
- Runtime-index partial-owner sibling access now has production run coverage proving `holder.items[1]` remains readable
  after moving `holder.items[index]` when `index` is `0`.
- Runtime-index gated constructor-move smoke coverage now spans record constructors, single-payload choice
  constructors, and multi-variant choice constructors, including accepted moves, sibling reads, and same-index reuse
  rejection.
- Runtime-index module-IR production readiness now includes an explicit function-integration gate. Candidate module
  mutation can still be verified, but production readiness remains blocked until the cleanup slice is inserted into the
  owning function control flow rather than appended as an artifact.
- Runtime-index cleanup emission plans now carry typed owner-function insertion targets. The module emitter stamps the
  owning function symbol plus insertion, predecessor, and continuation block names while function integration remains
  blocked until CFG placement is implemented.
- Runtime-index cleanup function integration now has a non-mutating CFG rewrite candidate model. The pipeline records
  the owning function, predecessor, inserted branch, replaced terminator, continuation block, and cleanup slice line
  count while keeping function IR unchanged.
- Runtime-index cleanup CFG rewrite candidates now have function-local verification. The verifier checks the target
  function body for the predecessor block, confirms the cleanup insertion block is absent, and keeps verification
  blocked until the continuation block exists in function IR.
- Runtime-index cleanup CFG rewrite candidates now render non-mutating candidate CFG lines. The candidate includes the
  proposed branch plus cleanup slice and can verify insertion and continuation labels before emitted function IR is
  rewritten.
- Choice payload cleanup still handles concrete record and fixed-array paths only; generic payload shapes need the same
  recursive descriptor collection once their runtime layout is materialized in the lowering context.
- Fixed-array record-field reassignment now also descends through record elements. The
  `dynamic_array_owned_indexed_record_field_reassignment_run.or` fixture pins old `Holder.items[N].values` descriptor
  cleanup before storing the replacement `Holder.items` array.
- Fixed-array record-field reassignment now also covers multiple owned descriptors per record element. The
  `dynamic_array_owned_multi_field_indexed_record_reassignment_run.or` fixture pins old
  `Holder.items[N].values` and `Holder.items[N].spare` cleanup before replacement storage.
- Nested record-field reassignment now covers multiple owned descriptor descendants. The
  `dynamic_array_owned_multi_field_nested_record_reassignment_run.or` fixture pins old
  `Outer.inner.values` and `Outer.inner.spare` cleanup before storing the replacement `Outer.inner`.
- Fixed-array record-field reassignment now also covers nested records with multiple owned descriptor descendants. The
  `dynamic_array_owned_indexed_nested_multi_field_reassignment_run.or` fixture pins old
  `Holder.items[N].inner.values` and `Holder.items[N].inner.spare` cleanup before replacement storage.
- The same reassignment cleanup recursion is now pinned for multi-dimensional fixed arrays. The
  `dynamic_array_owned_multidimensional_record_field_reassignment_run.or` fixture covers
  `Holder.grid[row][column].values` cleanup before replacement storage.
- Computed multi-dimensional fixed-array indexed record-field reassignment now uses the normalized fixed-array element
  owner labels across both computed indexes. The
  `dynamic_array_owned_computed_multidimensional_record_field_reassignment_run.or` fixture pins
  `Holder.grid[row][col].values` cleanup before storing the replacement field descriptor.
- Mixed literal/computed multi-dimensional fixed-array indexed record-field reassignment now has explicit coverage for
  both partial owner-label forms. The
  `dynamic_array_owned_literal_computed_multidimensional_record_field_reassignment_run.or` and
  `dynamic_array_owned_computed_literal_multidimensional_record_field_reassignment_run.or` fixtures pin
  `Holder.grid[0][col].values` and `Holder.grid[row][0].values` cleanup before replacement storage.
- Unsupported choice payload ABI diagnostics now flow through a shared lowering diagnostic helper used by both function
  and statement emitters. Assignment/reassignment diagnostics do not have a separate fixture yet; unsupported choice
  ABI values are rejected at return, parameter, or local-binding boundaries before mutable storage can exist.
- Choice-constructor expression lowering now records a structured `unsupported choice ABI` failure when a matched choice
  layout lacks a usable payload ABI. This keeps future callers from collapsing descriptor-backed payload failures into
  generic expression rejections while the finite payload-buffer ABI remains incomplete for descriptor-backed payloads.
- Aggregate path expression lowering now records a structured `unsupported aggregate path` failure for member/index
  layout failures. Direct expression smoke coverage pins `address_of(device.missing)` as an `unknown field` aggregate
  path failure instead of a generic unsupported-expression detail.
- Aggregate assignment target diagnostics now use the same aggregate-path error renderer as expression lowering.
  Statement smoke coverage pins scalar member assignment as `expected record` and scalar index assignment as
  `expected array`, preserving the concrete path failure at assignment sites.
- CLI aggregate assignment diagnostics now explicitly pin the semantic/lowering boundary for scalar member/index
  assignment targets. Those source forms remain semantic errors, so the lowerer-only aggregate assignment path failures
  are intentionally covered in statement-emitter smoke rather than as user-facing CLI diagnostics.
- CLI and pipeline return-expression failure tests now pin structured expression details for unsupported operators. The
  driver, compile-pipeline, and drop-report smoke paths require `unsupported operator: <`, preventing regressions that
  keep only the generic return-expression prefix.
- CLI and pipeline return-expression failure tests now also pin unary operator details for unsupported unsigned
  negation. The driver, compile-pipeline, and drop-report smoke paths require `unsupported operator: -` so the
  structured lowerer reason survives the same user-visible failure boundaries as comparison operators.
- CLI and pipeline return-expression failure tests now pin structured cast details for negative unsigned literal casts.
  The driver, compile-pipeline, and drop-report smoke paths require
  `unsupported cast: negative value to UInt32`, preventing the cast-specific reason from being flattened at
  user-visible failure boundaries.
- CLI and pipeline final control-flow failure tests now pin structured arm/case details. The driver, compile-pipeline,
  and drop-report smoke paths require `if then arm lowering failed: unsupported operator: <` and
  `switch case lowering failed: unsupported operator: <`, preventing nested branch expression failures from being
  flattened at user-visible failure boundaries.
- Direct control-flow smoke coverage now pins nested aggregate-descendant mismatch, balanced join, and post-merge reuse
  diagnostics for `nested.box.payload` below the CLI layer.
- Direct control-flow aggregate ownership smoke coverage now uses shared helpers for seeded aggregate states and
  post-merge reuse diagnostics, reducing fixture drift risk.
- Driver aggregate-field ownership smoke coverage now uses shared source-line helpers for `box.payload` and
  `nested.box.payload` mismatch/reuse fixtures, reducing CLI fixture drift risk.
- Ownership-transfer smoke coverage now pins nested record-member transfer rejection for missing fields, scalar
  terminal fields, and paths that attempt to continue through a scalar field.
- Call-emitter smoke coverage now pins the same nested record-member call-argument transfer boundaries, including
  scalar terminal success without ownership consumption.
- Non-generic and concrete generic choices now accept any lowerable finite payload aggregate shape, including record,
  fixed-array, and fixed-arity multi-field variant payloads.
- Direct planner smoke coverage now pins deterministic owner-name ordering for multiple bound dynamic-array parameters,
  suppression of unauthorized owned-element cleanup, and positive owned-element cleanup authorization before descriptor
  deallocation.
- Semantic descriptor-origin cleanup now produces explicit dynamic-array cleanup obligation records before those records
  are converted into the generic drop-readiness model. This keeps production-facing cleanup obligations inspectable
  while actual `DynamicArray<T>` signature lowering remains disabled by default.
- Dynamic-array cleanup obligations now preserve the semantic descriptor-origin line and propagate it to planned
  element-drop actions. Pipeline reports can correlate blocked dynamic-array element cleanup back to the source owner
  and declaration line without enabling production cleanup emission.
- Dynamic-array cleanup obligations now also produce production-disabled sequencing plans. The sequence explicitly
  orders descriptor load, optional initialized-element drop walking, and descriptor deallocation while remaining
  metadata-only until allocation, construction, and ownership invariants are production-enabled.
- Dynamic-array cleanup sequence plans now have a disabled verifier that checks descriptor load first, optional
  initialized-element drop ordering, and descriptor deallocation last. Verification reports remain metadata-only and do
  not enable production cleanup emission.
- The test-only bound dynamic-array parameter cleanup renderer now consumes the sequence verifier before emitting any
  cleanup IR. Malformed sequence metadata blocks rendering before partial cleanup output or temporary allocation can
  occur.
- Lowering and pipeline results now expose a metadata-only dynamic-array cleanup emission-gate report derived from the
  sequence verifier, so allowed or blocked cleanup rendering is visible without converting verifier failures into
  source diagnostics or enabling production cleanup emission.
- Bound dynamic-array parameter cleanup rendering now requires a single internal cleanup-emission capability object.
  The capability proves test-only enablement, bound descriptor storage, verified sequence metadata, element cleanup
  authorization or non-requirement, and descriptor deallocation authorization before any cleanup IR is written.
- Lowering and pipeline results now expose a metadata-only cleanup-emission capability report that lists each invariant
  as present or missing. This keeps blocked cleanup emission explainable while preserving the production-disabled
  boundary.
- Function cleanup emission and LLVM/pipeline capability reporting now use the same cleanup-emission capability proof
  helper, preventing the renderer gate and report from drifting as dynamic-array cleanup moves toward production
  readiness.
- Pipeline smoke coverage now pins the blocked capability-report path for requested owned-element dynamic-array cleanup
  without semantic drop authorization: the report identifies missing element cleanup and no owned-element drop call is
  emitted.
- The driver now exposes report-only `--semantic-dynamic-array-descriptor-origins <file>` output so source-derived
  dynamic-array descriptor origins can be inspected before the lowering cleanup-plan reports consume them.
- The driver now exposes report-only `--dynamic-array-descriptor-cleanup-plan <file>`,
  `--dynamic-array-cleanup-obligations <file>`, and `--dynamic-array-cleanup-sequence-plan <file>` surfaces so the
  metadata chain leading into cleanup verification is inspectable from the CLI.
- The driver now exposes report-only `--dynamic-array-cleanup-sequence-verification <file>` and
  `--dynamic-array-cleanup-emission-gate <file>` surfaces that print the raw sequence verifier and verifier-derived
  emission gate for the same internal metadata seams used by cleanup capability reporting.
- The driver now exposes a report-only `--dynamic-array-cleanup-capability <file>` surface that runs the same internal
  metadata seams and prints the cleanup-emission capability report without exposing new source syntax or production
  cleanup behavior.
- The driver now exposes report-only `--dynamic-array-cleanup-audit <file>` output that concatenates semantic
  descriptor origins, descriptor cleanup plans, cleanup obligations, sequence plans, verification, emission gate, and
  capability proof in that order for single-command inspection.
- `tests/fixtures/dynamic_array_cleanup_audit.or` is the checked-in positive audit fixture for this report chain. It
  keeps the CLI demo stable while production `DynamicArray<T>` cleanup remains disabled by default.
- The pipeline now exposes a single dynamic-array cleanup production-readiness predicate/report. It can see the
  metadata chain and cleanup capability proof, but remains blocked until production signature lowering, construction
  lowering, and cleanup emission gates are explicitly enabled.
- Those production-readiness blockers are explicit pipeline options, all defaulting to disabled. Tests can flip them
  independently to audit readiness transitions without changing the default production behavior.
- The production signature blocker now maps to a default-disabled lowering option that enables dynamic-array parameter
  descriptors as `{ ptr, i64, i64 }`. The older test-only descriptor seam remains as a compatibility alias for existing
  smoke fixtures, and construction/cleanup production gates remain separate.
- The production construction blocker now maps to a default-disabled lowering option that renders finite allocation
  calls from internal construction plans. Until source construction placement is implemented, these calls remain
  observable artifacts outside module IR; runtime declarations and construction reports are still emitted from the
  requested operations.
- Production construction discovery can now derive plans from existing source syntax: an annotated local
  `DynamicArray<T>` binding initialized with `DynamicArray()`. The plan records the source owner and an initial
  capacity of zero; allocation calls still remain outside module IR until dynamic-array local storage placement is
  implemented.
- Production-gated local descriptor placement now lowers that default construction form into function IR as an
  allocation call followed by local descriptor storage. Dynamic-array indexing, growth, append, and local cleanup remain
  separate disabled work.
- `examples/local_dynamic_array_computed_for.or` now pins computed same-owner `DynamicArray<UInt32>` `for` iteration
  with final-use deallocation and descriptor finalization through the normal CLI run/build path.
- The same example is now checked through CLI LLVM/object emission, including the computed loop labels, enabled
  cleanup handoff markers, deallocation call, and descriptor finalization store.
- `examples/local_dynamic_array_nested_computed_for.or` now extends that executable path to nested same-owner
  computed iteration with append/grow, computed loop labels, final-use deallocation, and descriptor finalization.
- `examples/local_dynamic_array_owned_nested_computed_for.or` now extends nested computed iteration to owned element
  payloads, requiring source-backed element Drop walks before final-use deallocation and descriptor finalization.
- `tests/fixtures/dynamic_array_returned_owned_computed_for_cleanup_run.or` now pins returned owned-element
  descriptors consumed by a nested same-owner computed `for`, with returned-owner cleanup handoff, source-backed
  element drops, deallocation, descriptor finalization, and executable coverage.
- `tests/fixtures/dynamic_array_branch_returned_owned_computed_for_cleanup_run.or` now pins branch-returned
  owned-element descriptors joined by an `if` result and consumed by nested same-owner computed iteration, including
  PHI return, final-use Drop walks, deallocation, descriptor finalization, and executable coverage.
- `tests/fixtures/dynamic_array_switch_returned_owned_computed_for_cleanup_run.or` now pins switch-returned
  owned-element descriptors joined by a multi-case `switch` result and consumed by nested same-owner computed
  iteration, including PHI return, final-use Drop walks, deallocation, descriptor finalization, and executable
  coverage.
- `tests/fixtures/dynamic_array_branch_returned_owned_computed_owner_mismatch_rejected.or` now pins the matching
  negative boundary where two branch-returned descriptors are bound to different locals and a computed iterable
  ternary cannot prove a single cleanup owner.
- `tests/fixtures/dynamic_array_switch_returned_owned_computed_owner_mismatch_rejected.or` now pins the same negative
  boundary for switch-returned descriptors bound to different locals before a computed iterable ternary.
- Computed same-owner final-use cleanup now consumes the local cleanup plan after deallocation and descriptor
  finalization, suppressing the later function-exit local cleanup plan for the same owner.
- `DynamicArray<T>.push(value)` now marks owned element bindings and owned record-member element paths consumed after
  the successful store into array storage, so subsequent reads reuse the existing `use after move` diagnostics.
- Local `DynamicArray<T>` indexed assignment now lowers for scalar/non-owning elements by reloading the descriptor,
  checking `index < length`, and storing into the computed element address.
- Local `DynamicArray<T>` indexed assignment now lowers owned-element replacement when `items.element` has authorized
  source Drop lowering. The lowerer emits the old-element drop at the checked element address before the replacement
  store and consumes named/member RHS owners after the store.
- Production-gated local cleanup now records constructed local descriptors as real lowered storage and emits descriptor
  load plus backing-storage deallocation before function returns. Dynamic-array indexing, growth, append, and
  unauthorized owned-element cleanup remain separate disabled work.
- Production-gated local index reads now lower `items[index]` for constructed local `DynamicArray<T>` descriptors by
  loading the descriptor, projecting length/data, emitting an unsigned `index < length` bounds predicate, computing the
  element address, and loading the scalar element. Bounds-failure branching/trapping remains separate disabled work.
- Local dynamic-array index reads now consume that bounds predicate as control flow: in-bounds execution continues to
  the data projection, address calculation, and scalar load, while out-of-bounds execution calls the finite
  `__orison_dynamic_array_bounds_failed()` runtime trap before `unreachable`.
- Production-gated no-growth append now lowers `items.push(value)` for mutable local `DynamicArray<T>` descriptors by
  checking `length < capacity`, trapping through `__orison_dynamic_array_capacity_failed()` on capacity failure,
  storing the element at the current length, incrementing length, and writing the descriptor back. Growth remains a
  separate disabled step.
- The C++ runtime now implements the finite internal dynamic-array ABI. Allocation returns `{data, 0, capacity}`,
  zero-capacity allocation returns `{null, 0, 0}`, grow copies exactly initialized bytes and preserves length, and
  deallocation releases the backing storage. LLVM emission uses C-compatible `sret`/`byval` call shapes for descriptor
  values, making emitted dynamic-array runtime calls linkable without adding source syntax.
- Production-gated append now grows instead of trapping on full capacity. The append branch grows zero-capacity
  descriptors to capacity `1`, doubles nonzero capacity, joins on the active descriptor, stores the element, increments
  length, and writes the descriptor back. The capacity-failure trap remains available for future impossible-capacity
  diagnostics but is no longer requested by ordinary append lowering.
- Source-level append followed by index read is now pinned end-to-end: `items.push(value)` writes the updated
  descriptor back, a later `items[index]` reloads that descriptor from local storage, and pipeline smoke verifies the
  generated object links/runs against the runtime and returns the appended scalar value.
- The production cleanup-emission blocker now maps to a default-disabled lowering option that can prove and emit bound
  dynamic-array parameter cleanup without relying on the older test-only cleanup flag. The test-only flag remains as a
  compatibility alias for existing focused fixtures.
- Dynamic-array cleanup report surfaces opt into the explicit source-derived Drop lowering gate, allowing proven
  `implements Drop for T` fixtures to demonstrate authorized owned-element cleanup capability while default compilation
  continues to leave source Drop lowering disabled until requested by a compiler/pipeline option.
- Production-gated `DynamicArray<T>.length()` now resolves semantically to `IntSize` and lowers by reloading the local
  descriptor and projecting its length field. This is an internal descriptor read, not a runtime call; scalar lowering
  now maps `IntSize`/`UIntSize` to pointer-width `i64` in the current target model, and pipeline smoke verifies append
  followed by `length()` links/runs against the runtime and returns the initialized element count.
- Production-gated `for item in items` now lowers for named local `DynamicArray<T>` descriptors. The loop loads the
  descriptor once, projects data and length, emits a runtime `index < length` loop, loads each initialized element into
  the loop binding, and reuses the existing `break`/`continue` targets. Dynamic-array parameter, view, and computed
  iterable lowering remain separate work.
- Local owned-element dynamic-array cleanup is now pinned with source-level coverage: with an authorized `Drop`
  implementation for the element type, local descriptor cleanup emits an initialized-element drop walk before backing
  storage deallocation. Without element cleanup authorization, owned-element local cleanup remains blocked rather than
  silently deallocating initialized owned elements.
- Computed same-owner final-use cleanup now reuses source-backed element Drop authorization for owned local
  `DynamicArray<Payload>` iterables. The lowered path emits the initialized-element drop walk after the loop exit
  handoff and before descriptor deallocation/finalization, while keeping the consumed local cleanup plan suppression.
- `examples/local_dynamic_array_owned_computed_for.or` is now the checked-in owned computed-loop cleanup demo, covered
  by the array CLI smoke across run, LLVM IR emission, object emission, and retained executable build paths.
- Missing authorized element Drop now blocks computed same-owner final-use cleanup for owned `DynamicArray<T>` elements
  before descriptor deallocation can be emitted.
- `tests/fixtures/dynamic_array_owned_computed_cleanup_missing_drop.or` is the checked-in CLI diagnostic fixture for
  the missing authorized element Drop boundary.
- `tests/fixtures/dynamic_array_owned_nested_computed_cleanup_missing_drop.or` pins that same diagnostic boundary for
  nested same-owner computed iterables.
- `tests/fixtures/dynamic_array_returned_owned_computed_cleanup_missing_drop.or` pins the same diagnostic boundary for
  returned descriptors consumed by nested same-owner computed iterables.
- Production-gated dynamic-array parameter descriptor lowering is now limited to scalar or non-owning element types.
  `DynamicArray<UInt32>` parameters lower to `{ ptr, i64, i64 }` and can emit descriptor cleanup under the production
  signature/cleanup gates, while owned-element parameters such as `DynamicArray<Payload>` remain rejected unless the
  explicit test-only descriptor seam is used for internal cleanup-readiness coverage.
- Production-gated scalar/non-owning dynamic-array parameter reads are now pinned: descriptor parameters are spilled to
  `%name.addr`, `.length()` reloads and projects the length field, and `items[index]` emits the same finite
  bounds-check/data-projection/element-load sequence used by local descriptors before descriptor cleanup. Runtime
  prelude collection now detects parameter-only dynamic-array index reads so `__orison_dynamic_array_bounds_failed()`
  is declared even when no source construction plan exists.
- Production-gated scalar/non-owning dynamic-array parameter iteration is now pinned through the same descriptor spill
  path: `for item in items` over a `DynamicArray<UInt32>` parameter reloads `%items.addr`, projects data/length, emits
  the runtime `index < length` loop, loads each scalar element into the loop binding, and delays descriptor cleanup
  until the function-exit cleanup hook.
- View read-only descriptor parity is now pinned for parameter descriptors. `View<T>`/`shared.View<T>`/`exclusive.View<T>`
  lower as `{ ptr, i64 }`; `.length()` projects the length field, `items[index]` emits a finite bounds check and traps
  through `__orison_dynamic_array_bounds_failed()` on failure, and `for item in items` reuses the descriptor-loop
  lowering without ownership cleanup or capacity handling.
- Access-qualified View descriptor parity is covered explicitly in smoke tests: `shared.View<T>` and
  `exclusive.View<T>` use the same read-only descriptor ABI for length, checked index reads, and descriptor-loop
  iteration. Mutation is restricted to explicit indexed assignment through `exclusive.View<T>`.
- `exclusive.View<T>` parameter descriptors now lower checked indexed element assignment. The mutation path projects
  the `{ ptr, i64 }` descriptor data and length fields, emits the same runtime bounds failure branch as checked reads,
  computes the element address, and stores the scalar value without ownership cleanup or capacity handling.
- View descriptor-loop lowering is now available on the default compile path for named `View<T>`, `shared.View<T>`,
  and `exclusive.View<T>` iterables.
- Computed View descriptor-loop lowering is now available for lowerable `View<T>` expressions such as helper-returned
  `shared.View<T>`. The loop consumes the computed `{ ptr, i64 }` descriptor value directly, while owned
  `DynamicArray<T>` iteration remains restricted to named descriptor storage.
- Method-returned View descriptor-loop lowering uses the same computed descriptor path for lowerable receiver calls
  such as `seed.forward_view(values) -> shared.View<T>`, with no separate ownership or cleanup path.
- Member-derived receiver calls that return `shared.View<T>`, including record-field and indexed-array receiver paths,
  use that same computed descriptor path.
- Computed owned `DynamicArray<T>` iterables remain rejected unless the iterable is a named descriptor-backed owner.
  Ternary-selected owned descriptors such as `flag ? left : right` have no single proven descriptor storage owner yet.
- Computed same-owner `DynamicArray<T>` iterables over scalar/non-owning bound parameters now lower on the normal path.
  Parameter binding records a proof-only cleanup-owner plan from the callee descriptor spill, so computed-loop planning
  can prove `flag ? items : items` without adding a second descriptor cleanup. Function-exit parameter cleanup remains
  the only production deallocation; computed-loop cleanup-call insertion remains gated behind the explicit test-only
  authorization/insertion seam.
- Computed same-owner `DynamicArray<T>` ownership planning now recursively accepts nested ternary leaves when every
  reachable leaf is a name that resolves to the same descriptor owner and every leaf has cleanup-owner proof. This keeps
  `flag ? items : other_flag ? items : items` on the proven single-owner path while non-name computed leaves and
  mismatched owners remain blocked.
- Shared descriptor-loop lowering now emits neutral `sequence_for` temporary names in generated LLVM IR. The remaining
  DynamicArray-specific option names are intentionally gate-oriented rather than loop-shape-oriented.
- Local `DynamicArray<T>` lowering is now available on the default compile path for constructed local descriptors:
  default construction, append with growth, checked scalar index reads, length reads, descriptor `for` loops, and local
  descriptor cleanup are enabled together.
- Scalar/non-owning `DynamicArray<T>` parameter lowering is now available on the default compile path: descriptor
  signatures, parameter cleanup, `.length()`, checked index reads, and descriptor `for` loops move together. Owned
  element parameters such as `DynamicArray<Payload>` now lower on the default compile path when source-derived semantic
  Drop proof authorizes the `owner.element` cleanup site; unproven owned parameters remain rejected.
- `examples/dynamic_array_parameter_reads.or` is the checked-in scalar parameter descriptor demo. It is covered by
  examples and canonical pipeline smoke tests, while `tests/fixtures/dynamic_array_owned_parameter_missing_drop.or`
  pins the production rejection boundary for owned-element parameters without source-backed Drop proof.
- Owned-element `DynamicArray<T>` parameter rejection now reports the specific parameter name and element type that
  needs ownership/drop proof, rather than falling through to the generic unsupported-parameter diagnostic.
- Production dynamic-array parameter descriptor lowering can now consume positive semantic drop authorization for an
  owned element site named `owner.element`. Scalar/non-owning parameters still lower directly; owned-element parameters
  use the same authorization to seed bound cleanup-owner plans for callee-side element drop walks and descriptor
  deallocation.
- Authorized owned-element `DynamicArray<T>` parameters now share the existing descriptor `.length()` lowering path
  with scalar/non-owning parameters: the callee reads field 1 from the bound `{ ptr, i64, i64 }` descriptor before
  cleanup emission.
- Authorized owned-element `DynamicArray<T>` parameters now share the existing checked index-read lowering path with
  scalar/non-owning parameters. Aggregate elements load through the descriptor data pointer, recover fields through
  normal aggregate extraction, and still emit source-backed element cleanup before descriptor deallocation.
- Authorized owned-element `DynamicArray<T>` parameters now share the existing descriptor `for` iteration lowering path
  with scalar/non-owning parameters. Loop items load through the descriptor data pointer, bind as aggregate values for
  field reads, and preserve callee-side element cleanup ordering.
- Owned-element `DynamicArray<T>` parameter iteration without authorized `owner.element` Drop proof remains rejected on
  the CLI path; `tests/fixtures/dynamic_array_owned_parameter_iteration_missing_drop.or` pins that boundary.
- Owned-element `DynamicArray<T>` parameter branch transfer now has checked-in CLI coverage. When every continuing
  branch transfers the same owned descriptor, `tests/fixtures/dynamic_array_owned_parameter_branch_join_run.or` links
  and runs with a single callee-side cleanup; when final scalar control-flow transfers in one branch and another
  branch leaves the descriptor live, `tests/fixtures/dynamic_array_owned_parameter_branch_cleanup_run.or` now links
  and runs with sibling branch cleanup before merge.
- Owned-element `DynamicArray<T>` parameter forwarding now has checked-in CLI coverage. Straight forwarding through
  another owned-parameter function links and runs, while reusing the forwarded parameter in the forwarding callee
  reports `use after move: items`.
- Statement-level owned-parameter branch mismatch is also pinned through CLI coverage: transferring the descriptor in
  one branch and reading it after the branch reports the same continuing-branch ownership mismatch.
- Owned-element `DynamicArray<T>` parameter post-move diagnostics now have checked-in CLI coverage. Reusing the moved
  descriptor in a second owned call, `.length()` read, or `.push(...)` mutation all report `use after move: items`.
- Dynamic-array cleanup report paths now use production-facing descriptor cleanup planning and cleanup-emission gates.
  They no longer need the parameter-descriptor signature bypass to inspect missing element cleanup proof.
- Dynamic-array cleanup report paths no longer require the parameter descriptor signature bypass. Report emission can
  stop after metadata collection, and parameter-origin descriptor cleanup plans can be marked `audit` to prove report
  storage inspectability without claiming a lowered function ABI.
- Dynamic-array cleanup report commands now call a dedicated pipeline metadata collection path, backed by
  `LlvmIrEmitter::emit_metadata`, instead of passing a metadata-only flag through normal LLVM emission options.
- Computed owned `DynamicArray<T>` cleanup-call insertion now has a final test-only seam: the rendered runtime
  deallocation call is inserted only when computed lowering, cleanup-call authorization, and explicit insertion are all
  enabled together. Default and production-disabled paths continue to stop at audit-ready state without mutating module
  IR.
- The test-only computed cleanup-call insertion seam now also registers the dynamic-array deallocation runtime request
  before module prelude emission. The inserted call therefore receives the normal
  `__orison_dynamic_array_deallocate` declaration and is object-emission checked by pipeline smoke.
- Test-only computed cleanup insertion now clears the proven owner descriptor storage after deallocation, allowing the
  existing function-exit descriptor cleanup hook to remain active without double-freeing the same backing allocation.
  Pipeline smoke links and runs a non-empty same-owner computed `DynamicArray<UInt32>` loop through this path.
- Inserted computed cleanup now has an explicit consumed-descriptor audit report. The report is emitted only when the
  inserted deallocation call is present and followed by the owner descriptor finalization store, moving the proof model
  toward an explicit consumed-owner state instead of relying on an incidental IR pattern.
- Consumed computed cleanup descriptor proof now has a lowering-model report before IR inspection. The metadata report
  records the source owner, descriptor storage, and cleanup-resumption operation when the computed cleanup insertion
  gates are all enabled; the inserted-IR report remains a separate verification that the runtime deallocation call and
  descriptor finalization store were actually emitted.
- Dynamic-array descriptor finalization is now rendered through a named lowering helper instead of hand-built inline
  IR in the computed-loop lowerer. This keeps the current descriptor clear shape unchanged while giving future
  consumed-owner lowerers a reusable finalization emitter.
- Consumed descriptor finalization now has a small generic lowering plan. Computed DynamicArray cleanup metadata
  carries that plan rather than duplicating owner/storage/operation fields directly, preserving the current report text
  while making the consumed-owner proof reusable by future descriptor-owning lowerers.
- Computed DynamicArray cleanup insertion now also uses the generic consumed descriptor finalization plan before
  emitting the owner descriptor clear. Planning and emitted IR now share the same owner/storage/operation readiness
  gate, while the generated finalization IR remains unchanged.
- The generic consumed descriptor finalization plan is now surfaced as its own pipeline and CLI audit report before the
  DynamicArray-specific consumed-cleanup wrapper report. This gives future descriptor-owning lowerers a reusable audit
  line without depending on DynamicArray wording.
- Cleanup insertion tests now treat the generic consumed descriptor finalization report as the primary proof and keep
  the DynamicArray-specific consumed-cleanup reports as compatibility context. The generic report must be present
  before the DynamicArray wrapper reports in the checked proof chain.
- The DynamicArray consumed-cleanup model wrapper no longer repeats the generic finalization readiness flags. It now
  records the DynamicArray context and references the generic finalization proof, leaving owner-consumed/finalization
  readiness wording in the reusable generic report.
- Named local `DynamicArray<T>` cleanup emission now also uses the generic consumed descriptor finalization plan before
  clearing the owner descriptor after deallocation. This reuses the same owner/storage/cleanup-operation readiness seam
  beyond computed-loop cleanup and makes local cleanup idempotency explicit in emitted IR.
- `examples/local_dynamic_array_owned_replacement.or` is now the checked-in local owned-element replacement demo. The
  array CLI smoke pins it through `orisonc run`, `--emit-llvm`, `--emit-object`, and `--build`, asserting that
  `__orison_owned_cleanup.Payload` is source-defined, the old element is dropped before the replacement store, and the remaining
  live element is dropped during normal local descriptor cleanup.
- Local owned-element `DynamicArray<T>` RHS move-reuse diagnostics now have checked-in CLI coverage. Moving `payload`
  or `box.payload` into `.push(...)`, and moving `payload` into indexed replacement, reject later reuse of the moved
  source owner.
- Bound `DynamicArray<T>` parameter cleanup now uses the same consumed descriptor finalization plan for the callee-local
  descriptor spill. The clear targets `%parameter.addr` storage owned by the current function frame, not caller storage,
  and runs after descriptor deallocation for scalar/non-owning and authorized owned-element parameter cleanup paths.
- Full LLVM module emission now collects consumed descriptor finalization plans from actual function cleanup emission.
  The generic audit report therefore covers computed cleanup metadata plus emitted local and bound cleanup descriptor
  finalization without inferring local/bound cleanup from source-level construction plans.
- `--dynamic-array-cleanup-audit` now merges the consumed descriptor finalization report from a successful full-emission
  pass into the metadata audit output. Individual dynamic-array cleanup report commands remain metadata-only.
- Report-mode descriptor cleanup planning now upgrades semantic origins that match a source `let`/`var`
  `DynamicArray<T> = DynamicArray()` constructor to `local` descriptor storage. Predicted origins without matching
  source-local construction remain predicted.
- Successful `--dynamic-array-cleanup-audit` full-emission probes now replace metadata cleanup
  obligation/sequence/verification/gate/capability sections with emitted cleanup reports. This keeps emitted local
  cleanup operation names aligned with consumed descriptor finalization report lines.
- DynamicArray implementation gap review after owned-parameter read coverage keeps the next backend work focused on
  parameter descriptor mutation policy, generic DynamicArray lowering beyond concrete examples, retiring remaining
  computed-cleanup test-only seams, and expanding runtime/allocator APIs beyond allocate/grow/deallocate plus bounds
  failure. These are implementation-readiness gaps, not surface syntax changes.
- DynamicArray temp-fixture audit now classifies the remaining `compile_pipeline_smoke.cpp` generated source files.
  User-facing scalar/local/owned/computed paths are covered by checked-in examples or fixtures; pipeline-only temp
  files remain appropriate for metadata, runtime request, descriptor-finalization, and test-only cleanup insertion
  seams. DynamicArray snippet capture vectors now use fixture-named result fields while explicit
  `test_only_render_dynamic_array_*` options remain the opt-in rendering gates. The remaining implementation gaps stay
  parameter mutation policy, broader generic coverage, computed-cleanup productionization, and runtime/allocator
  expansion.
- Bound `DynamicArray<T>` parameter mutation is intentionally rejected on the current production path.
  `DynamicArray<T>` parameters support descriptor reads, iteration, transfer, and cleanup; they do not support
  `items[index] = value` or `items.push(value)` as parameter descriptor mutation. Parameter-style mutable element
  writes remain represented by `exclusive.View<T>` indexed assignment.
- Bound `DynamicArray<T>` parameter mutation diagnostics now report that policy directly. Indexed assignment points to
  `exclusive.View<T>` for mutable parameter element writes, while `.push(...)` points to an owned local
  `DynamicArray<T>` or explicit view-style mutation.
- Generic `DynamicArray<T>` function use is now pinned as a front-to-back lowering boundary. A generic function that
  returns `T` from `values[0]` parses, but a concrete `DynamicArray<UInt32>` call still reaches lowering with an
  unconcretized return type. The remaining work is generic function monomorphization/substitution before descriptor
  index lowering can reuse the existing concrete parameter path.
- The first generic function specialization path now lowers same-module calls with named arguments whose source types
  are known in the caller. The current slice specializes `first<T>(values: DynamicArray<T>) -> T` to `first__UInt32`,
  substitutes the return and parameter source types, reuses the concrete `DynamicArray<UInt32>` descriptor ABI, and
  emits the concrete function body once. This is intentionally narrower than full generic dispatch.
- Generic function call dispatch now resolves multiple same-module concrete specializations by matching the call
  argument source types against each specialized signature. The current DynamicArray proof emits `first__UInt32` and
  `first__UInt64` side by side and routes each call to the matching symbol; broader inference and method dispatch stay
  out of this slice.
- Generic function specialization collection now infers direct non-generic call-result argument types from lowered
  source return metadata. The checked fixture lowers `first(make_values())` where `make_values()` returns a
  `DynamicArray<UInt32>` descriptor, specializes `first<T>` to `first__UInt32`, and transfers the local descriptor out
  of the helper without callee-side local cleanup before the consuming generic call cleans it up.
- Generic function specialization collection now prefers generic substitution over raw generic signature metadata when
  inferring call-result arguments. The checked nested fixture lowers `consume(first(make_values()))`, collecting both
  `first__UInt32` and `consume__UInt32` from source types rather than returning unresolved `T` metadata from the inner
  generic call.
- Generic function specialization collection now records inferred source types for unannotated local bindings when the
  initializer is a source-type-resolvable call expression. The checked fixture lowers `let value = first(make_values())`
  followed by `consume(value)`, collecting `consume__UInt32` from the local binding without requiring an explicit
  `UInt32` annotation.
- Generic call source-type inference now has a shared resolver used by specialization collection and emitter-side
  specialization matching. Collector mode still uses original generic syntax plus local source bindings, while emitter
  mode uses the lowered context and function lowering state, removing the duplicated call-argument matching path from
  `expression_emitter.cpp`.
- `generic_call_resolution` now has direct smoke coverage for collector-mode nested generic substitution, unannotated
  local source-type binding reuse, and emitter-mode lookup of the matching concrete specialization. CLI fixtures remain
  end-to-end coverage for emitted IR and linked execution.
- `generic_call_resolution` negative-path coverage now pins conflicting generic substitutions, no-match concrete
  specialization lookup, and ambiguous duplicate specialization lookup. These failures stay resolver-level invariants
  before they reach CLI lowering fixtures.
- Generic method-call inference now has a shared lowered-method specialization matcher that uses receiver source type,
  method name, expected LLVM return type, and user argument source types while skipping the lowered `this` parameter.
  Direct smoke coverage pins receiver call source-type queries plus positive, no-match, and ambiguous method
  specialization lookup. Expression-emitter smoke coverage pins ambiguous lowered method lookup resolving to the
  concrete source-typed method specialization and emitting that symbol.
- Generic method specialization collection now records concrete method clones for generic methods with explicit method
  parameters, appends supported lowered signatures to `context.methods`, and emits those cloned methods after ordinary
  methods. CLI smoke coverage pins `UInt32.select<T>(..., UInt64)` specializing to
  `method.UInt32.select__UInt64` and routing the member call to that symbol. Generic receiver-parameter collection for
  extension receiver patterns still needs a separate syntax/modeling slice.
- Collector-mode generic call source typing now honors explicit cast expressions, so direct `9 as UInt64` arguments can
  specialize generic functions and generic methods without an annotated temporary binding. The collector also recognizes
  uncast `Bool` and `Text` literals, while uncast numeric literals remain unresolved to avoid implicit width or
  signedness guesses.
- Generic method specialization collection now recognizes receiver-bound generic record parameters when the extension
  receiver mirrors the record declaration, such as `record Box<T>` with `extend Box<T>`. The original receiver-pattern
  method body is skipped during ordinary method emission, while collected concrete receiver methods are emitted through
  the specialization list. CLI smoke coverage pins `Box<UInt32>.value()` routing to
  `method.Box_UInt32_.value__UInt32`.
- Receiver-bound generic method coverage now includes multi-parameter receiver patterns and nested concrete receiver
  substitutions. Resolver smoke coverage pins `Pair<A, B>` binding from `Pair<UInt32, UInt64>` and `Box<T>` binding
  `T` to `Pair<UInt32, UInt64>`, while CLI smoke coverage pins emitted specializations for
  `Pair<UInt32, UInt64>.first()` and `Box<Pair<UInt32, UInt64>>.value()`.
- Built-in `DynamicArray<T>` receiver-pattern specialization now supports a minimal `count()` fixture that lowers
  `DynamicArray<UInt32>.count()` to `method.DynamicArray_UInt32_.count__UInt32`, preserves receiver `this` as a
  non-cleaned-up method receiver, and runs successfully.
- The fuller checked contract fixture now runs and pins receiver-specialized `DynamicArray<T>` methods for scalar
  append, replacement, iteration, scalar `first()`, owned-element append/replacement, owned-element iteration, nested
  scalar projection, and fixed-array scalar projection. The remaining generic descriptor work is broader user
  composition, not this receiver-contract shape.
- Receiver-specialized `DynamicArray<T>` method dispatch now has production coverage when the receiver is an inferred
  local initialized from a helper-returned descriptor. The checked fixture preserves `DynamicArray<UInt32>` source
  type through `let values = make_values()`, routes `values.count()` to `method.DynamicArray_UInt32_.count__UInt32`,
  and emits caller-side descriptor cleanup.
- Receiver-specialized `DynamicArray<T>` method dispatch now also has branch-selected helper-result coverage. Matching
  `DynamicArray<UInt32>` ternary arms produce a descriptor PHI, preserve the inferred local source type, route
  `values.count()` to the concrete receiver specialization, and emit caller-side descriptor cleanup. Mismatched
  `DynamicArray<UInt32>` and `DynamicArray<UInt64>` arms remain rejected at local source-type inference before
  receiver dispatch.
- Branch-selected owned-element receiver composition now has production coverage under source Drop proof. Matching
  `DynamicArray<Payload>` helper-result ternary arms can feed receiver-specialized `append_value(...)` and
  `replace_first(...)`, including replacement Drop and final descriptor Drop-walk cleanup. The missing-Drop fixture
  rejects both helper-owned push and receiver-owned append before unproven owned-element cleanup can lower.
- Direct scalar/non-owning `DynamicArray<T>` receiver expressions such as `make_values().count()` now lower by storing
  the returned descriptor in a synthesized internal cleanup owner, passing the receiver to the method, and immediately
  emitting descriptor cleanup after the call. Direct owned-element receivers still require a named local until the
  temporary path proves element-drop authorization.
- Parenthesized direct ternary receivers such as `(condition ? make_left() : make_right()).count()` use the same
  synthesized cleanup owner path for scalar/non-owning element types. This pins the grouped receiver path without adding
  any new source syntax.
- Direct owned-element `DynamicArray<T>` receiver expressions now use the synthesized cleanup owner path when semantic
  Drop lowering has authorized the element type. The cleanup emits the element Drop walk before descriptor deallocation;
  missing Drop proof remains rejected at the direct receiver boundary.
- Direct owned-element ternary receivers now share the same synthesized cleanup owner path after branch merge, and direct
  `Unit` receiver call statements can mutate a synthesized descriptor before immediate Drop-walk cleanup. Missing Drop
  proof remains rejected for direct receiver statements.
- Direct temporary receiver lowering now lives in a shared helper used by expression and statement member-call emission.
  The helper centralizes synthesized descriptor storage, Drop authorization, cleanup-plan registration, and receiver
  argument shaping while preserving caller-specific diagnostics.
- Direct temporary receiver chains now preserve generic receiver-method source types during specialization collection.
  A descriptor-returning receiver method transfers cleanup responsibility to the returned descriptor, so the input
  temporary is marked consumed instead of being cleaned before the next receiver call.
- Direct temporary receiver chains now have production coverage for `Unit` tail calls such as
  `make_values().forward().append_value(...)`. The returned descriptor temporary is passed by pointer to the tail call
  and cleaned once after mutation; missing owned-element Drop proof rejects before cleanup lowering.
- Runtime-index cleanup function integration now builds a separate function-local IR rewrite candidate. The candidate
  splices the rendered cleanup CFG into the target function copy, verifies the cleanup and continuation labels appear
  exactly once, and leaves module `ir_text` unchanged by this function-candidate path.
- Runtime-index cleanup function-module integration now has a disabled-by-default candidate gate. When explicitly
  requested, the pipeline swaps the verified target-function candidate into a separate candidate module string and
  verifies that the candidate module contains the verified function body exactly once while production readiness remains
  blocked.
- Runtime-index cleanup function candidates now perform a real predecessor-terminator rewrite. The candidate replaces
  the predecessor branch to the continuation block with a branch to the cleanup entry, appends only the cleanup CFG
  block lines inside the function, and verifies the predecessor now routes through cleanup.
- Runtime-index cleanup function-module candidates now run the existing LLVM IR verifier. Structural replacement can
  succeed while LLVM verification still blocks candidate verification and production readiness until the candidate
  module is verifier-clean.
- Runtime-index cleanup function-module candidates now use the pre-pseudo-mutation module snapshot as their base. The
  verifier input contains the real function-integrated cleanup CFG only, not the older appended module artifact.
- Runtime-index cleanup function-module candidates now carry fixed-array owner address metadata into the rendered slice.
  The checked `holder.items[index]` path projects `%holder.addr` to the `[2 x %record.Inner]` owner, renders a
  verifier-readable element GEP, omits dynamic descriptor deallocation for the fixed array, and declares source Drop
  ABI callees needed by the candidate verifier.
- Runtime-index cleanup rendered CFG now exits before moved-index skip/drop evaluation when the cleanup index is outside
  the fixed-array length. The condition block branches to a live-check block only when the index is in bounds; the
  continue block then unconditionally loops back to the condition.
- Runtime-index cleanup plans now support direct `DynamicArray<T>` descriptor owners as an audit-gated path. The plan
  loads the descriptor, projects data/length/capacity, drops every live element except the moved runtime index, and
  renders the finite `__orison_dynamic_array_deallocate(ptr, i64, i64)` call while ordinary computed-index ownership
  moves remain rejected by default.
- Runtime-index cleanup audit now requests the function-module rewrite verifier and reports compact verification gates.
  Fixed-array candidates reach LLVM verification and pass; descriptor-backed `DynamicArray<T>` audit emission now
  completes, produces function-module candidates, retargets interposed PHI predecessors, inserts after runtime-index
  value definition, and passes LLVM verification.
- Runtime-index cleanup function-module mutation is now enabled under the explicit audit gates for the current
  single-candidate path. The mutation replaces module IR with the verified function-integrated candidate, reruns LLVM
  verification on the final module, and reports function integration plus production readiness only when that final
  verifier passes.
- Multi-candidate runtime-index cleanup now composes verifier-clean function-module candidates when replacement targets
  are unique. The `runtime_indexed_cleanup_two_function_candidates.or` fixture produces two function rewrites, applies
  them in deterministic function-symbol order, reruns LLVM verification on the composed module, and reports production
  readiness after the final verifier passes.
- Runtime-index cleanup function-module replacement-target uniqueness now treats duplicate function symbols as
  conflicting targets. The `runtime_indexed_cleanup_same_function_two_candidates.or` fixture keeps two verifier-clean
  same-function candidates blocked before mutation, preventing one function candidate from overwriting another until an
  ordered intra-function splice model exists.
- Runtime-index cleanup function IR candidates now carry original-function splice ranges for the predecessor
  terminator replaced by each cleanup branch. The same-function two-candidate fixture proves the current pair targets
  the same terminator range, so module mutation stays blocked until overlapping splice ranges have an explicit
  composition or rejection rule.
- Runtime-index cleanup plans now preserve the predecessor block active when each runtime-index ownership move is
  recorded. The same-function non-overlap fixture uses ordinary early-return branches to place two cleanup candidates
  in distinct predecessor blocks; typed splice metadata recognizes the ordered, non-overlapping ranges while duplicate
  function-symbol module mutation remains blocked.
- Runtime-index cleanup function-module mutation now composes same-function candidates when their typed splice ranges
  are ordered and non-overlapping. The composer rewrites predecessor terminators from the original function offsets,
  appends each cleanup CFG tail, retargets PHI incoming predecessors, swaps the composed function into the module once,
  and reruns LLVM verification before reporting production readiness. Overlapping same-function candidates remain
  blocked by replacement-target verification.
- Runtime-index cleanup function-module verification now records typed same-function splice conflicts. Audit output
  reports the conflict count in the verification summary and emits detail lines naming the function, candidate indexes,
  and overlapping splice ranges.
- Runtime-index cleanup production-readiness now consumes typed same-function splice conflicts. Overlapping
  same-function splice ranges block the readiness splice-conflict check and render a dedicated diagnostic instead of
  relying only on lower-level audit detail.
- Runtime-index cleanup splice-conflict diagnostics now preserve source-line correlation from the original
  runtime-index constructor-move arguments. Conflict detail and production-readiness diagnostics report the left and
  right source lines alongside candidate indexes and splice ranges.
- Runtime-index cleanup production-readiness diagnostics now keep structured blocker fields for the first splice
  conflict: function symbol, candidate indexes, and left/right source lines. Formatted CLI diagnostics are derived from
  this typed state.
- Runtime-index cleanup production-readiness diagnostics now render through a shared pipeline formatter. The pipeline
  cached diagnostic text and CLI readiness report consume the same typed-state formatter.
- Runtime-index cleanup production-readiness diagnostics now classify the first blocked prerequisite with an explicit
  internal blocker kind before formatting text. This keeps insertion gates, preview/candidate readiness, verification,
  mutation, function integration, and splice conflicts observable through one finite diagnostic model.
- Runtime-index cleanup production-readiness CLI reports now expose the classified blocker as a stable `blocker-kind`
  token on every readiness line. Ready reports use `blocker-kind none`; blocked reports still include the formatted
  diagnostic text after the stable kind.
- Runtime-index cleanup production-readiness report formatting now lives in the pipeline layer with the stable
  blocker-kind token mapping. The CLI delegates to that helper, and pipeline smoke coverage consumes it directly.
- Runtime-index cleanup production-readiness blockers now carry structured diagnostic provenance: blocker stage name,
  optional function symbol, and optional source line when module rewrite verification can correlate a source candidate.
  Reports include function/source fields only when populated.
- Runtime-index cleanup production-readiness now records an ordered blocker list while preserving the existing
  first-blocker summary fields. Shared reports include a stable `blocker-count` before the first blocker kind.
- Runtime-index cleanup production-readiness now has a compact per-blocker detail formatter for audit consumers. The
  full runtime-index cleanup audit appends one line per blocker with index, kind, stage, function, and source line when
  available, while the test-only readiness command stays summary-only.
- Runtime-index cleanup full-audit CLI coverage now pins the production-ready zero-blocker path: non-overlapping
  same-function cleanup candidates report `blocker-count 0 blocker-kind none` and emit no per-blocker detail lines.
- Runtime-index cleanup pipeline coverage now pins the same zero-blocker contract at the shared formatter boundary:
  the ready report must match the CLI summary exactly, no blocked diagnostic text may appear, and the blocker-detail
  report must be empty.
- Runtime-index cleanup pipeline coverage now verifies final module text for non-overlapping same-function cleanup
  candidates: both owner-specific cleanup entry branches are present, both cleanup loop condition blocks appear once,
  and both emitted drop calls target `Inner` cleanup element addresses.
- The driver now has a guarded `--runtime-indexed-cleanup-emit-llvm` command that emits the production-ready mutated
  LLVM IR on stdout. Blocked inputs return nonzero and report runtime-index cleanup production-readiness diagnostics on
  stderr without emitting partial LLVM IR.
- CLI smoke coverage now feeds `--runtime-indexed-cleanup-emit-llvm` output into the LLVM object emitter and host
  linker, proving the production-ready non-overlapping same-function cleanup artifact reaches a linked executable.
- CLI smoke coverage now executes a scalar non-overlapping same-function runtime-index cleanup artifact and asserts a
  successful process exit, covering guarded LLVM emission, object emission, host linking, and host execution
  end-to-end without dynamic-array allocator side effects.
- Runtime-index cleanup emission now defines proven finite source-derived drop functions needed by generated cleanup
  loops under the runtime-index cleanup gate, preventing linked artifacts from carrying unresolved element-drop
  symbols such as `__orison_owned_cleanup.Inner`.
- A test-only runtime-index cleanup production-readiness CLI command now exercises the production-readiness diagnostic
  surface without printing the full audit transcript. Blocked same-function splice conflicts return a nonzero exit
  code and the source-correlated readiness diagnostic; non-overlapping same-function cleanup candidates return success
  with the ready production-readiness line.
- Runtime-index constructor moves from fixed-array owners now finalize the moved source slot with `zeroinitializer`
  after the destination value is lowered. This prevents later ordinary scope cleanup from freeing copied
  `DynamicArray<T>` descriptors twice, and CLI smoke now links and runs the DynamicArray-backed non-overlapping
  same-function fixture successfully.
- Source-derived record Drop definitions now lower direct `DynamicArray<T>` fields by walking owned elements when a
  finite source Drop exists, deallocating each descriptor, and finalizing the descriptor slot. Runtime-index fixed-array
  cleanup also zeroes each source element after calling the element Drop so later ordinary cleanup remains idempotent.
- Source-derived record Drop definitions now delegate owned nested record fields and finite `Array<Record, N>` fields
  to their generated source Drop symbols, then store `zeroinitializer` into each delegated slot. This extends the same
  idempotent cleanup guarantee beyond direct `DynamicArray<T>` fields.
- Function-return cleanup now uses emitted source Drop symbols for local owned record slots and finite
  `Array<Record, N>` locals that have nested `DynamicArray<T>` descriptor cleanup obligations. The source Drop call
  clears each covered slot and removes covered nested descriptor cleanup plans before ordinary local descriptor cleanup
  runs; runtime-index owners keep their specialized live-element cleanup and moved-slot skip path.
- Local cleanup-plan owner checks, owner-plan removal, and moved-expression cleanup release now live in shared lowering
  support. Function-return cleanup and binding-initializer cleanup retirement use the same owner-prefix bookkeeping.
- Function-return source Drop cleanup now skips record owners that contain runtime-index cleanup owners, allowing the
  runtime-index loop to remain the authoritative live-element cleanup path. CLI smoke now covers a moved choice payload
  whose selected variant owns a nested `DynamicArray<Payload>` descriptor.
- Runtime-index choice-payload computed member cleanup-run fixtures now use full production smoke coverage instead of
  duplicate emit-only assertions. The covered paths are ordinary `run`, LLVM object emission/link/run,
  `--emit-object`, and `--build` execution.
- DynamicArray receiver missing-Drop fixtures that already execute successfully now use full production smoke coverage
  instead of emit-only checks. This pins direct receiver count, direct receiver statement, chained receiver statement,
  ternary receiver method, and append receiver boundaries across ordinary run/build paths.
- Runnable generic DynamicArray missing-Drop projection fixtures now use full production smoke coverage instead of
  emit-only checks. The owned-parameter missing-Drop fixture remains emit-only while its source-level `main()` exits
  nonzero.
- The remaining generic owned-parameter missing-Drop boundary now uses a named smoke helper that verifies specialized
  LLVM emission, owned-element cleanup/deallocation IR, and the expected source-level runtime exit status.
- The generic driver smoke no longer keeps a broad emit-only success helper. Remaining compile-only boundaries use
  named helpers that state their expected runtime behavior.
- Runtime-index cleanup function IR mutation now receives predecessor, inserted branch, and CFG tail data through a
  structured insertion object before text mutation. This keeps the current splice implementation behavior intact while
  shrinking the raw string/vector API surface that still needs replacement by a fuller structured IR representation.
- Same-function runtime-index cleanup composition now builds structured composition parts before mutating function IR.
  Each part captures the validated splice range, replacement branch, cleanup CFG tail, and PHI-retarget predecessor
  data, separating candidate verification from the remaining text rewrite step.
- Same-function runtime-index cleanup IR composition now lives in a named pipeline-internal support module with focused
  smoke coverage for composition parts, branch replacement, cleanup CFG tail appending, and PHI predecessor retargeting.
- Single-candidate runtime-index cleanup predecessor rewrite now lives in the same pipeline-internal support module.
  Focused smoke coverage pins inserted-branch replacement, cleanup CFG tail insertion, continuation branch restoration,
  and PHI predecessor retargeting for that boundary.
- Runtime-index cleanup IR text helper logic for occurrence counting, block-label lookup, predecessor branch matching,
  and predecessor terminator discovery now lives in the same pipeline-internal support module. Focused smoke coverage
  pins those helpers before both report verification and rewrite composition consume them.
- Runtime-index cleanup IR composition helpers now expose structured result APIs with finite failure kinds. Focused
  smoke coverage pins representative missing-predecessor, unexpected-splice-text, and empty-input failures without
  parsing empty strings.
- Runtime-index cleanup audit reporting now carries structured IR composition failure counts and first-failure tokens
  through function rewrite candidates, function-module verification, and mutation reports. Successful paths report
  `composition-failures 0 first-composition-failure none` and mutation `composition-failure none`.
- Runtime-index cleanup production-readiness blockers now retain composition-failure provenance. Blocked module-mutation
  or function-integration diagnostics can include the stable `composition-failure <token>` detail without changing
  ready-path output.
- Runtime-index cleanup IR composition callers now consume structured result APIs directly. The previous string/vector
  wrapper APIs were removed from the pipeline-internal support module.
- Same-function runtime-index cleanup composition now builds a typed function-rewrite operation before applying text
  mutation. The operation owns splice replacement parts and the appended cleanup CFG, leaving PHI retargeting in one
  operation application helper.
- Runtime-index cleanup function-rewrite operation application is now exposed through the pipeline-internal
  composition API. Direct smoke coverage pins empty-operation, missing-closing-brace, and PHI-retarget failure paths.
- Single-candidate runtime-index cleanup predecessor rewrite now builds a one-part function-rewrite operation and uses
  the shared operation application helper. Direct smoke coverage also pins invalid-operation rejection.
- Runtime-index cleanup function-rewrite operation validation is now separate from operation application. The validator
  reports finite failure tokens without mutating IR text, and the applicator consumes that validation result.
- Runtime-index cleanup operation validation now carries typed failing-part diagnostics: part availability, part index,
  and splice start/end offsets. Direct smoke coverage pins the empty-operation and second-part invalid-operation paths.
- Runtime-index cleanup mutation and production-readiness audit state now carry operation validation part diagnostics
  through composition failures. CLI mutation reports and readiness diagnostics include `composition-part` and
  `splice-range` only when those details are available.
- Runtime-index cleanup driver mutation report formatting now lives in a shared driver helper. Direct smoke coverage
  pins `composition-part` and `splice-range` detail rendering for synthetic mutation states.
- Runtime-index cleanup function-rewrite operation parts now carry the exact original branch text they expect to
  replace. Operation validation rejects mismatched splice text before mutating function IR and reports the failing
  part range.
- Runtime-index cleanup function-rewrite operation application now exposes a staged result. Branch replacement,
  cleanup CFG append, and PHI predecessor retarget state are tracked separately while the existing rewrite API remains
  the final-IR wrapper.
- Runtime-index cleanup function-module mutation audit state now carries staged apply availability plus branch
  replacement, cleanup CFG append, and PHI retarget outcomes. CLI mutation reports expose those stage tokens so
  same-function rewrite failures can be distinguished from validation-only blockers.
- Runtime-index cleanup production-readiness blockers now carry staged apply availability and stage outcomes. Blocked
  readiness diagnostics and blocker-detail reports expose those tokens when staged apply data exists.
- Runtime-index cleanup function-rewrite operations now lower into an explicit function-IR edit script before
  validation and staged application. The script separates branch replacements from the cleanup CFG append text while
  preserving the existing final IR output.
- Runtime-index cleanup function-IR edit scripts now use narrow branch-replacement entries instead of reusing full
  composition parts. PHI retargeting and branch replacement consume only predecessor, continuation, expected text,
  replacement text, and splice range data.
- Runtime-index cleanup function-IR edit scripts now carry a typed cleanup CFG append entry instead of raw append text.
  Edit-script validation rejects missing append text before any branch replacement is applied.
- Runtime-index cleanup CFG append entries now also carry explicit placement intent and expected closing-anchor text.
  Edit-script validation rejects append entries that have payload text but no approved placement.
- Runtime-index cleanup function-IR edit scripts now carry typed PHI predecessor retarget entries instead of deriving
  PHI retargeting from branch-replacement entries during staged application.
- Runtime-index cleanup edit-script validation now requires PHI predecessor retarget entries to match branch
  replacements one-for-one before staged mutation can run.
- Runtime-index cleanup branch-replacement edit-script entries now carry a typed text-splice range value object instead
  of raw start/end offset fields.
- Runtime-index cleanup validation results now retain the typed text-splice range internally while preserving the
  existing start/end offset fields consumed by report formatting.
- Runtime-index cleanup staged-apply results now retain the typed validation text-splice range internally while
  preserving the existing validation start/end offset fields consumed by report formatting.
- Runtime-index cleanup final rewrite results now also retain the typed validation text-splice range internally while
  preserving the existing validation start/end offset fields consumed by report formatting.
- Runtime-index cleanup mutation and readiness report state now carry typed composition-failure splice ranges internally
  while preserving the existing raw offset fields used by public text reports.
- Runtime-index cleanup mutation and readiness report state now use typed composition-failure splice ranges as the only
  report-layer range carrier. Lower-level IR composition validation still keeps raw offsets until its API is migrated.
- Runtime-index cleanup function-IR composition parts now carry typed splice ranges directly. Rewrite candidates and
  validation result compatibility offsets remain as separate follow-up seams.
- Runtime-index cleanup function-IR rewrite validation, staged-apply, and final rewrite results now expose typed splice
  ranges only. Rewrite candidates and splice-conflict records remain as separate raw-offset migration seams.
- Runtime-index cleanup function-IR rewrite candidates and candidate verifications now carry typed splice ranges.
  Splice-conflict records remain as the final raw-offset migration seam in this cleanup chain.
- Runtime-index cleanup same-function splice-conflict records now carry typed left and right splice ranges while
  preserving the existing CLI conflict text.
- Runtime-index cleanup IR composition and report paths now use one shared typed text-splice range record instead of
  separate report and function-IR range types.
- Runtime-index cleanup text-splice ranges now live in a dedicated pipeline value header, keeping the small shared
  value separate from the broad compile-pipeline API declaration.
- Runtime-index cleanup IR composition failure tokens now live in a dedicated pipeline value header, further narrowing
  the compile-pipeline API surface.
- Runtime-index cleanup function-IR rewrite candidate and verification state now live in a dedicated pipeline value
  header, keeping candidate data separate from the broad compile-pipeline API declaration.
- Runtime-index cleanup module-IR rewrite candidate, verification, conflict, and mutation state now live in a dedicated
  pipeline value header, keeping module rewrite data separate from the broad compile-pipeline API declaration.
- Runtime-index cleanup production-readiness blocker/state values and format declarations now live in a dedicated
  pipeline value header, keeping readiness reporting data separate from the broad compile-pipeline API declaration.
- Runtime-index cleanup CFG rewrite plan and verification values now live in a dedicated pipeline value header, keeping
  CFG rewrite data separate from the broad compile-pipeline API declaration.
- Runtime-index cleanup module-IR artifact, insertion gate, preview, candidate, verification, and mutation values now
  live in a dedicated pipeline value header, keeping module insertion data separate from the broad compile-pipeline API
  declaration.
- Runtime-index cleanup capability, emission-plan, and IR-render values now live in a dedicated pipeline value header,
  keeping emission readiness data separate from the broad compile-pipeline API declaration.
- Computed DynamicArray production sequence and module-artifact values now live in a dedicated pipeline value header,
  keeping production-sequence data separate from the broad compile-pipeline API declaration.
- Computed DynamicArray render and cleanup-transition values now live in a dedicated pipeline value header, keeping
  render-stage data separate from the broad compile-pipeline API declaration.
- Computed DynamicArray cleanup-call, consumed-descriptor, inserted-cleanup, and production-readiness values now live
  in a dedicated pipeline value header, keeping cleanup-state data separate from the broad compile-pipeline API
  declaration.
- DynamicArray cleanup availability, cleanup sequencing, allocation, construction, runtime request, Drop planning, and
  production-readiness values now live in a dedicated pipeline value header, keeping general DynamicArray pipeline data
  separate from the broad compile-pipeline API declaration.
- Aggregate projection access plan values now live in a dedicated pipeline value header, keeping aggregate access data
  separate from the broad compile-pipeline API declaration.
- Compile-pipeline options and result declarations now live in dedicated headers, leaving the compile-pipeline facade
  focused on pipeline operations and readiness helper declarations.
- Compile-pipeline readiness helper declarations now live in a dedicated header, leaving the compile-pipeline facade
  focused on the `CompilePipeline` class API.
- Generic `DynamicArray<Box<T>>` owned-element scalar projection now lowers on the default CLI path when source Drop
  proof exists for the concrete generic record element. Dynamic-array parameter cleanup and element source-drop
  authorization use the canonical Drop ABI symbol renderer, so concrete generic elements such as `Box<UInt32>` map to
  `__orison_owned_cleanup.Box_UInt32_` consistently across push, parameter cleanup, and source Drop definition emission.
- The same path rejects concrete generic record elements without source Drop proof. Missing concrete authorization for
  `DynamicArray<Box<UInt32>>` blocks owned-element append and keeps parameter cleanup from lowering through an
  unproven Drop path.
- Nested generic record element projections now avoid open generic record layouts. The lowering context skips
  template-shaped instantiations such as `Outer<T>` and retains concrete layouts such as `Outer<UInt32>` and
  `Box<UInt32>`, allowing `DynamicArray<Outer<T>>` specializations to project scalar nested fields safely.
- The nested projection path keeps the same Drop proof boundary as direct generic record elements. Missing concrete
  source Drop proof for `Outer<UInt32>` blocks owned-element append before `DynamicArray<Outer<T>>` parameter cleanup
  or nested scalar projection lowering can proceed.
- Nested generic dynamic-array projections now also cover fixed-array fields after generic record fields.
  `DynamicArray<Outer<T>>` can specialize through `Outer<UInt32>.inner.items: Array<UInt32, 2>` and lower a scalar
  indexed read while preserving concrete element cleanup.
- The fixed-array projection path retains the same owned-element Drop proof gate. Missing concrete source Drop proof
  for `Outer<UInt32>` blocks owned-element append before fixed-array nested projection or parameter cleanup lowering.
- Generic call-result inference now covers nested fixed-array projection arguments. A helper returning
  `DynamicArray<Outer<UInt32>>` can feed `second_inner_item<T>(DynamicArray<Outer<T>>)`, specialize `T` to `UInt32`,
  and reuse the concrete nested record plus fixed-array projection layout with source Drop proof.
- The same direct call-result path retains the source Drop proof boundary. A helper that appends `Outer<UInt32>` without
  concrete Drop authorization fails before returning the descriptor to the generic fixed-array projection call.
- Inferred local bindings initialized from helper call results now preserve the same concrete source type for nested
  fixed-array projection specialization. `let values = make_values()` feeds `second_inner_item(values)` without an
  explicit `DynamicArray<Outer<UInt32>>` annotation while retaining source Drop proof.
- The inferred-local call-result path keeps the same proof boundary. If the helper appends `Outer<UInt32>` without
  concrete Drop authorization, lowering fails before the inferred local can feed the generic projection call.
- Same-source-type ternary helper results now feed nested fixed-array projection specialization. Matching
  `DynamicArray<Outer<UInt32>>` return descriptors from both ternary arms allow `second_inner_item<T>` to specialize
  `T` to `UInt32` and reuse the concrete Drop-proofed projection path.
- Mismatched ternary helper-result source types remain rejected before specialization. `DynamicArray<Outer<UInt32>>`
  and `DynamicArray<Outer<UInt64>>` arms cannot feed the same `DynamicArray<Outer<T>>` argument.
- Inferred local bindings initialized from same-source-type ternary helper results retain the concrete descriptor source
  type. `let values = flag ? make_left() : make_right()` can feed `second_inner_item(values)` through the existing
  nested fixed-array projection specialization path.
- Mismatched ternary helper-result locals remain rejected at the local initializer. The diagnostic reports
  `DynamicArray<Outer<UInt32>>` versus `DynamicArray<Outer<UInt64>>` before the local can feed projection lowering.
- The nested generic fixed-array projection source-type matrix is now documented as covered in the README gap analysis.
  Follow-up DynamicArray work should return to computed-index and partial-ownership cleanup coverage.
- DynamicArray runtime-index constructor-move coverage now mirrors the fixed-array gated boundary: the explicit test
  seam accepts the computed-index move, preserves sibling reads, and rejects reuse of `items[index]`, while ordinary
  `--emit-llvm` keeps the computed-index constructor move rejected.
- Runtime-index cleanup function integration now retargets DynamicArray constructor-move cleanup to the block produced
  after lowering the moved argument. This keeps bounds checking and moved-value materialization ahead of cleanup, then
  runs skip-aware live-element cleanup and descriptor deallocation before the function return.
- Runtime-index constructor-move production readiness now has a non-test CLI report. The report states that cleanup
  proof, cleanup emission, constructor-move acceptance, and ordinary LLVM emission are ready for the checked
  fixed-array and source-backed DynamicArray fixtures.
- Runtime-index constructor-move cleanup emission is isolated from unrelated Drop-definition and cleanup paths through
  the verified function-IR rewrite gate used by the default driver path.
- Runtime-index cleanup proof/emission is now isolated from runtime-index source-derived Drop declaration and
  definition emission. The constructor-move cleanup gate can collect/prove runtime-index plans without requesting the
  broader module Drop surface; only module-IR insertion, mutation, or function-rewrite gates request that broader Drop
  surface for audit/rewrite paths, with the explicit constructor-move run seam opting in through a named pipeline
  option.
- Fixed-array runtime-index constructor moves are enabled on the ordinary driver path with source-slot zeroing.
  Source-backed DynamicArray runtime-index owners are also enabled through verified function cleanup CFG insertion.
- Runtime-index member cleanup now has a report-only function-rewrite candidate for rendered member cleanup CFG slices.
  The candidate verifies anchor, label, and branch-preview shape before any future production module mutation can use it.
- Verified runtime-index member cleanup candidates now derive a report-only edit-script plan with branch replacement,
  cleanup CFG append, and PHI predecessor retarget readiness separated before production mutation is considered.
- Runtime-index member cleanup edit-script plans now have report-only validation with finite blocker tokens for
  candidate, branch replacement, CFG append, PHI retarget, and production module mutation readiness.
- Runtime-index member cleanup module-mutation gates now consume edit-script validation as an explicit prerequisite,
  keeping validated report-only rewrite plans separate from disabled production mutation.
- Runtime-index member cleanup edit-script validation diagnostics now distinguish structural blockers from the
  validated-but-production-disabled state, so readiness reports can separate correctness gaps from gate policy.
- Runtime-index member cleanup now derives a report-only staged-apply plan from validated edit scripts, tracking
  branch replacement, cleanup CFG append, and PHI retarget planning separately from disabled IR mutation.
- Runtime-index member cleanup module-mutation gates now consume staged-apply readiness as an explicit prerequisite,
  keeping validated staged plans separate from disabled production IR mutation.
- Runtime-index member cleanup staged-apply plans now emit report-only diagnostics for staged planning blockers and
  production-disabled policy blockers as separate audit lines.
- Runtime-index member cleanup module-mutation gates now emit report-only diagnostics for each prerequisite and policy
  blocker before production-readiness diagnostics are reported.
- Runtime-index member cleanup now ends its audit chain with a report-only promotion checklist that summarizes the
  candidate, edit script, validation, staged apply, module mutation, and production readiness phases.
- Runtime-index member cleanup now has a disabled report-only promotion seam for real IR mutation. The seam can select
  the mutation path only after structural checklist readiness and still reports IR mutation and production gates as
  disabled.
- Runtime-index member cleanup promotion seams now derive a report-only mutation operation plan with explicit branch
  replacement, cleanup CFG append, and PHI retarget operation records. These records remain unapplied while IR mutation
  is disabled.
- Runtime-index member cleanup mutation operation plans now have report-only validation for operation count, operation
  order, required fields, readiness, and unapplied status before any production IR mutation path is enabled.
- Runtime-index member cleanup mutation validation now feeds report-only conflict detection for unique branch anchor,
  closing anchor, and PHI predecessor matches. The detector can report conflict-free readiness while still denying
  apply authorization until production IR mutation is enabled.
- Runtime-index member cleanup conflict detection now feeds a report-only apply-authorization gate. The gate consumes
  validation readiness and conflict-free status, then remains blocked while production IR mutation is disabled.
- Runtime-index member cleanup apply authorization now feeds a report-only ordered apply preview. The preview renders
  the future branch replacement, cleanup CFG append, and PHI retarget actions without mutating IR.
- Runtime-index member cleanup apply previews now feed report-only post-apply verification targets. These targets name
  the branch target, cleanup CFG append, and PHI predecessor checks expected after a future authorized apply step.
- Runtime-index member cleanup mutation post-apply verification now feeds a final report-only promotion summary across
  operation planning, validation, conflict detection, apply authorization, apply preview, and post-apply verification.
- Runtime-index member cleanup mutation promotion summaries now feed a final report-only production readiness gate that
  separates prerequisite readiness from disabled IR mutation and disabled production gates.
- Runtime-index member cleanup mutation production-readiness gates now emit stable per-blocker diagnostic lines for
  prerequisite, authorization, post-apply verification, disabled IR mutation, and disabled production gates.
- Runtime-index member cleanup mutation production-readiness diagnostics now end with a compact report-only verdict
  line summarizing readiness, guarded rewrite status, blocker count, and diagnostic count.
- Runtime-index member cleanup mutation readiness verdicts now feed a report-only guarded rewrite authorization record
  that remains blocked until readiness and guarded rewrite prerequisites are met.
- Runtime-index member cleanup mutation guarded rewrite authorization now emits stable per-blocker diagnostics for
  blocked readiness verdicts and blocked guarded rewrite authorization.
- Runtime-index member cleanup mutation guarded rewrite authorization now feeds a report-only rewrite execution plan
  that keeps actual IR mutation disabled until rewrite authorization is ready.
- Runtime-index member cleanup mutation rewrite execution plans now emit stable per-blocker diagnostics for blocked
  rewrite authorization and unauthenticated rewrite execution.
- Runtime-index member cleanup mutation rewrite execution diagnostics now end with a compact report-only verdict
  summarizing execution readiness, blocker count, diagnostic count, and disabled production execution.
- Runtime-index member cleanup mutation rewrite execution verdicts now feed a final report-only promotion status line
  that aggregates authorization, execution-plan, execution-verdict, and production-disabled readiness.
- Runtime-index member cleanup mutation rewrite authorization and execution planning now have explicit internal opt-in
  gates that can reach promotion-ready status while default audit paths and production mutation remain disabled.
- Runtime-index member cleanup rewrite execution requests now thread from a test-only pipeline option into lowering
  audit state. The request is observable as `rewrite-requested` and `execution-requested`, but authorization and
  execution still require the existing readiness gates and production mutation remains disabled.
- Pipeline smoke coverage now pins the source-backed computed DynamicArray member-transfer audit path for
  `items[index + zero].item`, including member Drop metadata readiness, production-readiness blockers, mutation
  operation validation readiness, and default-blocked guarded rewrite authorization.
- Runtime-index member cleanup mutation apply authorization now accepts an internal test-only IR mutation request.
  The request can be audited without enabling the production gate, so apply authorization and IR mutation remain
  blocked.
- Runtime-index member cleanup mutation apply authorization now also accepts an internal production-gate request. Both
  request bits can make authorization report ready, while `apply-authorized` remains false and action application stays
  disabled.
- Runtime-index member cleanup mutation apply authorization now has a separate internal apply request. The request only
  reports applied actions when validation, conflict detection, IR mutation request, and the production gate are already
  ready, allowing post-apply verification and mutation production-readiness to be audited independently.
- Runtime-index member cleanup rewrite execution now reaches gated function-IR mutation. The pipeline records
  verifier-backed mutation state, appends the member cleanup CFG, and falls back to the function final return anchor for
  fixtures that do not yet contain an abstract cleanup branch.
- Runtime-index member cleanup rewrite plans now carry the synthetic member cleanup target through to the pipeline
  mutation helper. The fully gated emitted CFG routes through the sibling-cleanup block and records the target symbol,
  while real Drop/deallocation call lowering remains the next backend step.
- Runtime-index member cleanup rewrite mutation now emits a verifier-clean synthetic cleanup helper declaration and
  call. The call uses the selected runtime-indexed element address; helper body expansion into concrete sibling-member
  Drop/deallocation calls remains the next backend step.
- Runtime-index member cleanup helper generation now emits a verifier-clean helper body for the current no-sibling
  `Box.except.item` fixture instead of leaving a declaration-only helper. A sibling-owned-field fixture is still needed
  to drive concrete Drop/deallocation expansion.
- Runtime-index member cleanup helper generation now derives concrete sibling cleanup from parsed record fields,
  emitted source Drop definitions, and the emitted record layout line for top-level member transfers. The current
  fixture-backed helper skips the moved `item` field, drops owned siblings on both sides, and zeroes each dropped
  sibling slot. Nested member paths, generic record layouts, and richer typed cleanup metadata remain follow-up work.
- Runtime-index member cleanup sibling discovery now materializes `RuntimeIndexedMemberCleanupSiblingField` metadata
  in the lowering namespace before helper rendering. The pipeline still derives the metadata from parsed record
  declarations and emitted IR in this step, but helper emission consumes typed cleanup-field records containing owner,
  moved-path, field index, source type, LLVM type, and Drop symbol data.
- Runtime-index member cleanup sibling metadata derivation now lives in LLVM lowering emission. The emitter consumes
  lowered record layouts, planned member cleanup edit scripts, and source Drop definition symbols to populate
  `runtime_indexed_member_cleanup_sibling_fields`; the pipeline no longer inspects parsed record declarations or
  emitted record-layout text to discover helper fields.
- Pipeline smoke coverage now directly asserts `runtime_indexed_member_cleanup_sibling_fields` for the two-sibling
  `Box.except.item` fixture. This pins the typed metadata boundary independently from helper-body IR rendering before
  nested member-path cleanup expands the same model.
- Runtime-index member cleanup sibling metadata now covers nested moved member paths. Cleanup field records carry the
  full sibling path, per-hop field indexes, and container LLVM type names so helper rendering can emit chained GEPs for
  root and nested siblings without rediscovering record layout in the pipeline.
- Runtime-index member cleanup rewrite mutation now emits the source-backed `DynamicArray<T>` owner cleanup loop. The
  mutated CFG walks initialized elements, dispatches the member-preserving helper at the moved index, dispatches the
  full element Drop for other indexes, then deallocates and finalizes the consumed owner descriptor.
- Runtime-index member cleanup previously had a driver-level executable test seam for internal member-cleanup mutation,
  production-gate, apply, and rewrite-execution requests. That seam has been retired; production driver paths and
  direct pipeline smoke assertions now own the coverage.
- Driver smoke coverage now stays on ordinary production paths for member-transfer fixtures, while pipeline smoke
  coverage asserts typed promotion and execution-summary details directly.
- Runtime-index member cleanup mutation gates now use production-named pipeline options internally for IR mutation,
  production gate, apply authorization, and rewrite execution. The retired driver seam no longer exposes those controls
  through a test-only command.
- Ordinary driver defaults now enable only the first member-cleanup mutation gate. Default production-readiness reports
  show IR mutation requested/enabled, while production-gate, apply authorization, and rewrite execution remain disabled
  so ordinary `--emit-llvm` continues to reject owned member projections.
- Ordinary driver defaults now also enable the member-cleanup production gate. Mutation planning, validation, conflict
  detection, apply authorization readiness, and previews can report cleanly on default production-readiness paths while
  apply authorization and rewrite execution remain disabled.
- Ordinary driver defaults now enable member-cleanup apply authorization. Default production-readiness paths can prove
  mutation application and post-apply checks, while rewrite execution stays disabled to keep ordinary `--emit-llvm`
  rejection intact until final guarded rewrite promotion.
- Runtime-index constructor-move production-readiness now appends member-cleanup readiness and blocker details when
  member-granular cleanup state exists. This gives the non-test driver report an explicit default-promotion blocker for
  member cleanup while keeping the ordinary emission path rejected.
- Runtime-index cleanup audit no longer emits driver-only promoted-view readiness lines. Promotion evidence now
  converges into the raw member and module readiness records when it is integrated, while blocked/non-integrated states
  remain visible through the ordinary promotion and blocker reports.
- Driver smoke coverage now pins nested member-cleanup helper bodies for `Wrap.except.box.item`, including chained GEP
  cleanup for nested `box.left` and `box.right` siblings on the ordinary CLI LLVM emission path.
- Runtime-index member-cleanup helper bodies now cross lowering and pipeline as typed records. The records summarize
  sibling cleanup operations, chained address projections, cleanup calls, and zero stores without parsing generated IR
  text.
- Runtime-index member-cleanup helper definition emission now consumes typed helper-body records rather than
  rediscovering helper operations from sibling fields at the emission site.
- Member-cleanup tests now prefer typed helper-body assertions for per-sibling helper semantics. IR text checks remain
  concise end-to-end shape checks for definition presence, representative nested projection, helper invocation, and
  descriptor cleanup.
- Runtime-index member-cleanup helper-body readiness is now driver-visible. Constructor-readiness and audit reports can
  show operation, address-projection, cleanup-call, and zero-store counts without requiring LLVM IR inspection.
- Blocked helper-body operations now emit per-field diagnostics. Diagnostics identify the sibling field path and
  whether address projection, cleanup call, or zero-store readiness is blocked.
- Member-cleanup production readiness now crosses the lowering-to-pipeline boundary as typed
  `RuntimeIndexedMemberCleanupProductionReadiness` records. Driver reporting formats those typed records directly
  instead of filtering audit text by prefix.
- Member-cleanup mutation-production readiness now uses the same typed driver reporting path from
  `RuntimeIndexedMemberCleanupMutationProductionReadiness` records, covering the next promotion gate without depending
  on audit-line filtering.
- Member-cleanup guarded-rewrite and rewrite-execution readiness now cross the lowering, LLVM emission, and pipeline
  boundaries as typed records. The driver report formats mutation verdict, rewrite authorization, execution plan,
  execution verdict, and promotion status directly from those records.
- Member-cleanup helper Drop bindings now have a typed readiness record derived from concrete sibling cleanup fields.
  The driver production-readiness report can show nested sibling binding count, Drop definition readiness, helper
  definition readiness, and production-disabled status without inspecting emitted helper IR.
- Member-cleanup production readiness now uses helper Drop-binding readiness as an explicit prerequisite for non-empty
  moved member paths. Whole-element paths do not require helper bindings; member paths report
  `member-helper-drop-bindings` until concrete helper binding metadata is ready.
- Member-cleanup production readiness now separates `production_gate_ready` from `production_enabled`. Late helper
  Drop-binding refreshes recompute the gate from explicit proof, metadata, CFG, module-mutation, and production-member
  cleanup prerequisites before applying the final production-enabled flag.
- Member-cleanup helper Drop-binding refresh now applies across mutation readiness records and regenerated audit
  lines. Once concrete helper binding evidence exists for a member path, mutation operation validation, conflict
  detection, apply authorization, apply preview, post-apply verification, promotion summary, production readiness, and
  verdict reporting all remove `member-helper-drop-bindings`.
- Member-cleanup apply authorization, apply preview, post-apply verification, and promotion summary now cross the
  lowering, pipeline, and driver boundaries as typed records. The constructor-move production-readiness report renders
  those mutation-stage details directly instead of relying on audit-line filtering.
- Member-cleanup mutation operation plan, operation validation, and conflict detection now cross the lowering,
  pipeline, and driver boundaries as typed records. The constructor-move production-readiness report renders the full
  mutation-stage readiness sequence before final mutation production readiness.
- Constructor-move production-readiness now derives a typed member-cleanup promotion state from member production
  readiness, mutation production readiness, and rewrite promotion-status records. The headline reports
  `member-cleanup-promotion none|blocked|ready` and record counts without consulting audit text.
- Member-cleanup promotion now has a typed internal gate between the promotion checklist and mutation seam. The gate
  derives IR mutation and production-gate enablement from explicit internal requests plus checklist readiness, and the
  apply-authorization path consumes those derived fields instead of duplicating raw request decisions.
- Member-cleanup typed promotion gates now cross the function-emission, LLVM-emission, pipeline, and driver
  boundaries as typed records. The constructor-move production-readiness headline reports `member-gate-records` and
  uses those records as part of the typed promotion decision.
- The former executable member-cleanup run seam printed the same typed promotion gate report after successful host
  execution. That compact observability now lives in direct pipeline smoke assertions.
- The former executable member-cleanup run seam also appended a compact typed execution summary. The same promotion,
  apply, guarded rewrite, helper-binding, and production fields are now covered through pipeline result records.
- Member-cleanup execution-summary rendering now lives in the pipeline layer with direct pipeline smoke coverage. The
  driver consumes the shared helper rather than locally assembling execution state from result vectors.
- Member-cleanup execution summaries now also cross the pipeline boundary as typed result records. Consumers can inspect
  promotion, apply, guarded rewrite, helper Drop-binding, and production fields directly before choosing a formatted
  report line.
- Member-cleanup execution summary derivation now emits one summary per typed promotion gate. Downstream apply,
  guarded rewrite, execution, promotion, and helper Drop-binding records are matched by owner, index, element type,
  moved type, and moved member path instead of vector position.
- Member-cleanup matching now has a reusable pipeline match-key helper for owner, index, element type, moved type, and
  moved member path comparisons. Execution-summary derivation consumes the helper, and smoke coverage pins both
  matching and non-matching records.
- Constructor-move production-readiness member-cleanup detail rendering now uses a pipeline-owned helper that groups
  each promotion gate's helper Drop-binding, production, apply, mutation, rewrite, and diagnostic records by that
  shared key. Synthetic coverage pins two out-of-order promotion chains so report assembly no longer relies on vector
  position.
- Constructor-move production-readiness member-cleanup promotion state now also lives in the pipeline. It derives
  `none|blocked|ready` per typed promotion gate through the shared key and requires matching production-readiness,
  mutation-readiness, and rewrite-promotion records before reporting `ready`.
- Constructor-move production-readiness now formats keyed member-cleanup promotion blocker lines. Each line names the
  gate owner, index, element type, moved type, member path, blocker kind, and detail for missing or blocked production,
  mutation, or rewrite promotion records.
- Runtime-index member-cleanup keyed lookup, keyed counting, report-line appending, diagnostics appending, and dotted
  member-path formatting now live in the shared pipeline match-key utility. Readiness reporting and execution-summary
  derivation use that utility instead of local helper copies.
- Runtime-index member-cleanup typed promotion gates now remove stale `member-cleanup-module-mutation` and
  `production-member-cleanup` blockers once the internal IR-mutation request and production-gate request are both
  enabled. This keeps ready gate reports aligned with their `production enabled` state while leaving helper
  Drop-binding blockers intact until concrete helper metadata is available.
- Constructor-move member-cleanup promotion state now treats stale upstream production-readiness disabled-gate blockers
  as superseded when the keyed typed promotion gate is production-enabled and the upstream proof, metadata, helper
  binding, and CFG prerequisites are ready. Missing keyed records, non-stale upstream blockers, and downstream
  mutation/rewrite blockers still prevent a `ready` promotion state.
- Member-cleanup helper Drop-binding refresh now also applies to typed promotion gate records and regenerated audit
  lines. Once concrete helper metadata exists for a keyed member path, ready internal gates no longer retain stale
  `member-helper-drop-bindings` blockers.
- The same helper Drop-binding refresh now recomputes mutation promotion-summary and mutation production-readiness
  booleans after blocker removal. Fully requested member-cleanup seams can report promotion and readiness as
  ready/enabled instead of retaining stale blocked fields with zero blockers.
- Helper Drop-binding refresh now also propagates refreshed mutation readiness into the readiness verdict, rewrite
  authorization, rewrite execution plan, execution verdict, and rewrite promotion status records. Fully requested
  member-cleanup seams can report the guarded rewrite chain as ready/enabled from typed state.
- Helper Drop-binding refresh now uses a single LLVM-local refresh-key helper aligned with the shared
  owner/index/element/moved/member-path key fields when propagating readiness through mutation production, guarded
  rewrite authorization, execution, and promotion records. LLVM emission no longer carries repeated local copies of the
  same comparison.
- Source-backed `DynamicArray<Box>` member-cleanup pipeline coverage now includes two computed member transfers in one
  function. The fully requested internal path asserts each keyed owner/index chain reaches ready/enabled mutation,
  guarded rewrite, execution, and promotion records independently.
- The two-owner source-backed member-cleanup fixture now also pins generated LLVM IR for both owner-specific cleanup
  CFGs, including cleanup entry/drop/deallocate blocks, member helper calls, element Drop calls, descriptor
  finalization, and one shared helper definition.
- The two-owner source-backed member-cleanup fixture now also object-emits, host-links, and runs successfully through
  the fully requested internal gated path, extending the proof from typed readiness and IR shape to native execution.
- The two-owner source-backed fixture now keeps keyed typed-promotion-gate and execution-summary coverage in direct
  pipeline smoke assertions, with production behavior covered through ordinary driver paths.
- Driver CLI smoke coverage pins the same two-owner fixture on ordinary production paths.
- Runtime-index constructor-move production-readiness now runs a conservative report-only pre-scan over annotated local
  bindings and constructor-call arguments. This records every keyed source-backed `DynamicArray<T>` member-cleanup
  candidate visible in the function before ordinary lowering stops at the first unsupported owned member transfer,
  while the internal rewrite execution seam remains responsible for executable IR mutation.
- Driver CLI smoke coverage now asserts the same-function two-owner fixture on the ordinary production-readiness path.
  The split-function readiness fixture was removed so the test directly pins aggregation across multiple blocked
  member transfers in one function.
- Runtime-index constructor owner-key construction now lives in the ownership-transfer layer. Expression lowering and
  the report-only member-cleanup readiness pre-scan now share one builder for owner, index, element type, moved type,
  moved member path, owner LLVM type, and cleanup sizing metadata.
- Fixed-array and source-backed `DynamicArray<T>` runtime-index constructor owner keys now have direct parity coverage
  for their overlapping metadata fields. The same ownership-transfer smoke keeps owner storage shape distinct while
  asserting shared index, element, moved member path, cleanup strategy, and element-size metadata.
- Pipeline smoke coverage now also compares the typed cleanup emission plans produced for fixed-array and
  source-backed `DynamicArray<T>` runtime-index moves. Shared index, element, Drop callee, and operation metadata must
  match across storage forms, while static length, element size, and descriptor-owner readiness remain deliberately
  storage-specific.
- A same-layout fixed-array fixture now mirrors the source-backed `DynamicArray<Inner>` runtime-index constructor move
  fixture. Pipeline parity coverage uses this pair to assert element-size metadata equality across storage forms while
  continuing to keep static length and descriptor-owner readiness storage-specific.
- Constructor-move production-readiness reporting now includes one typed cleanup-plan metadata line per runtime-index
  cleanup emission plan. Driver smoke coverage pins same-layout fixed-array and source-backed `DynamicArray<Inner>`
  element-size parity at that CLI boundary while preserving storage-specific owner representation fields.
- Runtime-index constructor-move cleanup-plan metadata formatting now lives in the pipeline layer. The driver consumes
  those shared formatter lines, and pipeline smoke coverage pins the formatter independently from CLI execution.
- Runtime-index cleanup emission plans now have a typed parity summary in the pipeline. The summary captures shared
  metadata equality across storage forms and expected storage-representation differences so tests and future tools do
  not need to repeat field-by-field comparison logic.
- Runtime-index cleanup emission plans now also have a typed IR-shape parity summary. The summary checks the rendered
  cleanup loop/drop shape independently from storage-specific descriptor loads, inline element GEPs, zeroing, and
  deallocation tails.
- Runtime-index constructor-move production-readiness reporting now appends typed cleanup IR-shape lines. The driver
  exposes the same common-loop/drop readiness and descriptor-versus-inline storage facts that pipeline smoke coverage
  compares.
- Runtime-index cleanup module-IR production readiness now gates on typed cleanup IR shape. Plans with rendered cleanup
  IR must expose a complete common loop/drop shape and either descriptor-backed or inline-storage cleanup shape before
  the module-IR production state reports ready.
- Runtime-index cleanup production-readiness derivation is now exposed as a typed pipeline helper. Smoke coverage uses
  that helper to verify malformed rendered cleanup slices fail through the real `ir-shape` gate while otherwise-ready
  insertion, candidate, mutation, and function-integration states stay ready.
- Runtime-index cleanup `ir-shape` readiness now also has positive builder-path coverage. The same typed helper accepts
  a well-formed fixed-array cleanup slice when insertion, candidate, mutation, and function-integration states are
  ready, producing production-ready state with zero blockers.
- Runtime-index cleanup `ir-shape` readiness now has equivalent descriptor-backed positive builder-path coverage. The
  typed helper accepts a well-formed `DynamicArray<T>` cleanup slice with descriptor load, descriptor-data element GEP,
  Drop call, and descriptor deallocation when upstream states are ready.
- Runtime-index cleanup `ir-shape` readiness now also rejects descriptor-backed cleanup slices that omit descriptor
  deallocation. Smoke coverage derives that negative fixture from the positive `DynamicArray<T>` fixture and verifies
  only the `ir-shape` blocker remains when upstream states are ready.
- Runtime-index cleanup `ir-shape` readiness now also rejects inline-storage cleanup slices that omit post-Drop
  zeroing. Smoke coverage derives that negative fixture from the positive fixed-array fixture and verifies only the
  `ir-shape` blocker remains when upstream states are ready.
- Runtime-index member-cleanup promotion now consumes the shared runtime-index cleanup module-IR `ir-shape` gate as a
  typed prerequisite. Keyed member production, mutation, and rewrite records cannot report overall promotion ready while
  the shared cleanup IR shape gate is blocked.
- Runtime-index member-cleanup promotion blockers now carry the first blocked cleanup IR-shape detail. The detail names
  the owner and reports common-loop/drop readiness plus descriptor/inline storage-tail presence for the blocked slice.
- Runtime-index constructor-move production-readiness CLI output now surfaces the same typed member module-IR shape
  status used by promotion, and includes the blocked shape detail when a malformed cleanup slice is present.
- A test-only constructor-move CLI seam can remove a descriptor deallocation tail after real source-backed
  `DynamicArray<T>` runtime-index cleanup lowering. This pins blocked module-IR shape detail at the driver boundary
  without changing production lowering or source-language behavior.
- Runtime-index cleanup blocked-shape test seams now use a typed test-only IR-shape fault injection enum. The current
  driver seam selects the descriptor-deallocate-tail omission through that enum, and the same mechanism can target
  inline zero-store, Drop-call, or loop-shape omissions as future negative coverage expands.
- Driver smoke coverage now exercises the typed fault injector for both descriptor-backed deallocate-tail omission and
  fixed-array inline zero-store omission. These negative cases keep common loop/drop readiness intact while proving the
  storage-tail gate blocks malformed cleanup slices.
- Driver smoke coverage now also exercises Drop-call omission through the same typed fault injector. The
  descriptor-backed slice keeps descriptor load/GEP/deallocate evidence intact while missing `drop-call` evidence
  blocks common-loop and module-IR shape readiness.
- Driver smoke coverage now also exercises condition-block omission through the typed fault injector. Descriptor-backed
  storage evidence remains intact while the common-loop shape gate blocks module-IR readiness.
- The driver routes all four test-only runtime-index cleanup IR-shape fault commands through one internal helper that
  accepts the typed fault enum, preserving command behavior while keeping option setup in one place.
- Driver smoke coverage now also shares one assertion helper for those four shape-fault reports while each named fault
  wrapper keeps its command and expected report shape explicit.
- Runtime-index cleanup IR-shape fault smoke coverage now uses explicit expectation rows and a shared table-driven
  assertion loop for descriptor-backed and inline-storage fault cases.
- Runtime-index cleanup IR-shape fault coverage now lives in pipeline smoke through typed `CompilePipelineOptions`
  instead of test-only driver commands. The driver no longer exposes the four blocked-shape fault commands.
- Runtime-index cleanup module-IR production-readiness success and splice-conflict coverage now lives in pipeline smoke
  and the ordinary `--runtime-indexed-cleanup-emit-llvm` diagnostic path. The driver no longer exposes the
  readiness-only `--test-only-runtime-indexed-cleanup-production-readiness` command.
- Computed DynamicArray cleanup-call report coverage now uses the public computed cleanup report commands plus pipeline
  formatter/state smoke coverage. The driver no longer exposes the six duplicate test-only computed cleanup report
  aliases.
- Ordinary driver defaults now enable runtime-index member-cleanup rewrite execution for checked source-backed
  `DynamicArray<T>` computed-index member transfers. The promoted path requires typed member proof, helper Drop
  binding, mutation authorization, rewrite authorization/execution readiness, and shared module IR-shape readiness.
- Runtime-index member-cleanup production default gates now use a shared pipeline option builder consumed by the
  driver, so CLI defaults and direct pipeline callers can share one gate set.
- Runtime-index member-cleanup rewrite selection is keyed by owner-specific lowered DynamicArray element-path
  temporaries before deriving the moved-index operand. This keeps multi-owner rewrites from comparing one cleanup walk
  against another owner or cleanup-loop index.
- Runtime-index `DynamicArray<T>` computed-expression member-transfer fixtures now use positive filenames after the
  default-path promotion. The rename is test/documentation hygiene only and does not alter source syntax.
- Runtime-index member-cleanup helper synthesis now accepts compiler-derived owned cleanup symbols for every live
  sibling field. Missing sibling cleanup metadata blocks production-gated `emit_llvm` instead of allowing incomplete
  cleanup IR to omit or reference unavailable helper calls.
- Two-owner nested source-backed `DynamicArray<Wrap>` member transfers now have positive helper-binding coverage. Each
  owner independently proves the same `Wrap.box.item` helper target with four sibling `Drop` bindings before native
  object emission and linking.
- Semantic DynamicArray descriptor origins now carry an internal owner-boundary classification. `origin local` marks
  source-backed local descriptors and `origin parameter` marks ABI-bound parameter descriptors, giving lowering a typed
  lifetime boundary before broader owned parameter/return work expands.
- Returned `DynamicArray<T>` descriptors from direct Orison function-call result bindings now use `origin returned`.
  Constructors, intrinsics, and foreign calls remain excluded so the ABI/lifetime model has a narrow, auditable source.
- DynamicArray descriptor lifetime planning now pairs semantic origins with descriptor cleanup plans. The typed pipeline
  state records owner, source type, element type, origin kind, descriptor storage status, and cleanup responsibility for
  local, parameter, and returned descriptors.
- Bound owned-parameter cleanup lowering now consumes a lowering-local typed lifetime helper before descriptor cleanup
  emission. That narrows the remaining ABI/lifetime gap to returned descriptors and broader call-forwarding paths.
- Returned descriptor cleanup transfer now consumes a lowering-local typed lifetime helper before callee-local cleanup
  is suppressed, making the caller-owned returned cleanup handoff explicit.
- Pipeline descriptor lifetime reporting and lowering parameter/return cleanup decisions now share the same
  semantic-origin-backed lowering helper. A matching parameter or returned origin is required before descriptor cleanup
  ownership changes.
- Lowering smoke coverage now proves missing or mismatched semantic descriptor origins cannot silently enable owned
  parameter cleanup through name-only fallback. Type lowering smoke separately pins returned-transfer helper rejection
  for mismatched returned origins.
- Specialized generic function lowering now seeds parameter source types from concrete signature metadata, so
  source-backed owned `DynamicArray<T>` generic fixtures stay on the ordinary `--emit-llvm` path while
  descriptor-origin and Drop-authorization checks remain required.
- Descriptor-origin matching accepts concrete specializations of generic element patterns such as
  `DynamicArray<Box<T>>`, while owner and origin-kind mismatches still block cleanup ownership changes.
- Descriptor lifetime reporting now surfaces origin blockers explicitly. The report counts blocked origin pairs and
  emits detail lines for semantic origins with missing cleanup plans and cleanup plans without matching semantic
  descriptor origins.
- DynamicArray cleanup production readiness now consumes descriptor-origin blocker state. Checked forwarding paths can
  still emit through their current lowering seams, but they do not report production-ready unless every semantic
  descriptor origin has a matching cleanup plan and every cleanup plan has a matching semantic origin.
- Lowering now derives descriptor lifetime plans before function emission and threads them through `LlvmIrEmissionOptions`.
  Returned descriptor cleanup transfer consumes that lowering-owned shared plan vector when available, while direct
  function-emitter tests retain a narrow fallback path.
- Bound owned-parameter cleanup seeding and cleanup-plan emission now also prefer the lowering-owned descriptor
  lifetime plan vector. Semantic-origin lookup remains only as a direct lower-level fallback when no shared plan vector
  is present.
- Descriptor-lifetime matching now lives in one DynamicArray lowering utility used by function emission, cleanup-plan
  emission, and pipeline reporting. Shared lifetime-plan mismatches now block descriptor lifetime reporting instead of
  being hidden by cleanup-plan recomputation.
- Pipeline smoke coverage now injects mismatched shared lifetime metadata and verifies the resulting
  `shared-lifetime-plan-mismatched` origin blocker prevents DynamicArray cleanup production readiness.
- DynamicArray cleanup production-readiness reports now include explicit descriptor lifetime metadata diagnostics for
  origin blockers. Each diagnostic names the blocker reason, owner, source type, element type, origin kind, and source
  line when available.
- DynamicArray cleanup production readiness now prefers emitted function-level cleanup capabilities over global
  predicted capability metadata when emitted cleanup reports exist. This lets returned owned-element choice payloads
  report ready from the actual lowered caller cleanup path.
- Returned owned-element `DynamicArray<T>` values can now be bound then forwarded into an owned parameter exactly once.
  The lifetime report records local, returned, and parameter origins; emitted cleanup belongs to the callee parameter;
  and the caller's moved returned local does not emit stale cleanup.
- Returned owned-element `DynamicArray<T>` values can now cross a two-call forwarding chain through an intermediate
  owned parameter. The lifetime report records local, returned, and both parameter origins; emitted cleanup belongs to
  the final consuming parameter; and neither the intermediate forwarder nor the caller emits stale cleanup.
- Returned owned-element `DynamicArray<T>` values can now enter a branch-join forwarding function where both branches
  pass the descriptor to the same consuming shape. The lifetime report records local, returned, and both parameter
  origins; emitted cleanup belongs to the consuming parameter; and neither the branch wrapper nor the caller emits
  stale cleanup.
- Returned owned-element `DynamicArray<T>` choice payloads can now compose with branch forwarding. The fixture returns
  a choice payload through a switch, binds the returned descriptor, forwards it through a branch wrapper, and leaves
  cleanup only at the final consuming parameter.
- Returned owned-element `DynamicArray<T>` fields inside returned records can now forward through aggregate projection
  into a final consuming parameter. The lifetime report records the field-level returned owner as `returned.values`,
  and neither the returned aggregate helper nor the caller emits stale descriptor cleanup.
- Nested returned record fields can now forward owned-element `DynamicArray<T>` descriptors into the same final
  consuming parameter path. The fixture records both the intermediate `inner.values` returned origin and the final
  `returned.inner.values` returned origin while keeping cleanup at the callee parameter.
- Nested returned record fields can now compose with branch forwarding before final consumption. The fixture records
  both returned aggregate-field origins, both branch parameter lifetime plans, and leaves cleanup only at the final
  consuming parameter owner.
- Returned aggregate fields can now compose with direct choice-payload unwrap forwarding. The fixture constructs the
  choice payload at the transfer site, records returned origins for `returned.values` and `unwrapped`, and leaves
  cleanup only at the final consuming parameter.
- Stored local choice payloads can now compose with returned aggregate-field forwarding. By-value call lowering marks
  the same-typed owned aggregate argument consumed when its source type has `DynamicArray` cleanup descendants, so the
  caller does not emit stale `Packet` payload cleanup after unwrap transfers the descriptor.
- Stored local choice-payload forwarding now composes with branch forwarding. The fixture unwraps a stored `Packet`,
  forwards the returned descriptor through `choose_items`, records both branch `items` parameter cleanup plans, and
  leaves `main` without stale descriptor cleanup.
- Stored local choice-payload forwarding now composes with nested aggregate-field owners. The fixture wraps
  `returned.inner.values` in a stored `Packet`, unwraps it, records `inner.values`, `returned.inner.values`, and
  `unwrapped` returned origins, and leaves cleanup with the final consuming parameter.
- Recent DynamicArray forwarding smoke coverage now uses shared helpers for repeated lifetime-plan counting,
  returned-owner checks, production-readiness checks, no-`main` cleanup checks, and object/link/run validation. This
  keeps new forwarding fixtures smaller while preserving the same coverage points.
- Stored choice-payload forwarding now composes with both nested aggregate owners and branch wrappers. The combined
  fixture wraps `returned.inner.values` in a stored `Packet`, unwraps it, forwards through a two-arm branch wrapper,
  records `inner.values`, `returned.inner.values`, `unwrapped`, and both branch `items` cleanup owners, and leaves
  cleanup only at the final consuming parameter.
- Distinct stored choice-payload owners in scalar final `if` arms and `switch` cases can now converge. Each arm/case
  emits cleanup for the stored choice payload owner not forwarded by that arm/case, then marks that owner consumed
  before ownership-transfer merging.
- Ownership mismatch diagnostics for final control-flow now include a typed branch-local cleanup plan. The plan records
  each owner consumed in only some arms, the consumed-arm indices, and the cleanup-arm indices when broader unsupported
  branch-local cleanup shapes still fail.
- Branch-local local `DynamicArray<Payload>` owners in scalar final `if` arms now share the scoped cleanup emitter used
  by switch cleanup paths. Each arm emits the local owner's element Drop walk and descriptor deallocation before the
  merge PHI, and smoke coverage pins LLVM emission plus object/link/run behavior.
- Branch-local local `DynamicArray<Payload>` owners in scalar final `switch` cases now use the same scoped cleanup
  emitter. Each case emits the local owner's cleanup before the switch merge PHI, matching the final-if behavior.
- Owned-result final `if` arms now mark the named returned `DynamicArray<T>` owner consumed before scoped branch-local
  cleanup. This preserves the returned descriptor while cleaning separate branch-local scratch descriptors before the
  owned-result merge PHI.
- Owned-result final `switch` cases now use the same returned-owner preservation helper. The checked case fixture keeps
  the returned `DynamicArray<T>` descriptor live while cleaning branch-local scratch descriptors before the switch merge
  PHI.
- Branch-local DynamicArray cleanup smoke coverage now uses shared assertion helpers for the local-owner and
  owned-result scratch-owner fixtures across final `if` and final `switch`.
- Owned-result final `if` arms and final `switch` cases now allow distinct branch-local returned
  `DynamicArray<Payload>` owner names. Lowering marks the returned branch-local owner consumed to suppress local
  cleanup, erases that local owner name from the post-branch ownership merge, and emits cleanup for the unreturned
  branch-local owner before the owned-result PHI.
- Nested owned-result final `if` and nested final `switch` branch-local returned-owner shapes now have fixture
  coverage through CLI and pipeline smoke paths. The checked paths verify recursive cleanup block threading,
  inner-result PHIs, object emission, host linking, and execution.
- Mixed nested owned-result cleanup now has fixture coverage for final `if` containing final `switch` and final
  `switch` containing final `if`, preserving the same branch-local returned-owner cleanup guarantees.
- Asymmetric owned-result cleanup now has fixture coverage when one outer branch returns a branch-local owner directly
  and the other outer branch uses nested final `if` or final `switch` cleanup.
- Three-case owned-result final `switch` cleanup now has fixture coverage with distinct branch-local returned owners
  and one cleaned scratch owner per case before the owned-result PHI.
- Three-case owned-result final `switch` cleanup now also covers a mixed direct/nested shape where one case returns
  directly and another case uses nested final `if` cleanup before the outer switch PHI.
- Three-case owned-result final `switch` cleanup now also covers a direct/nested-switch shape where one case uses
  nested final `switch` cleanup before the outer switch PHI.
- Three-case owned-result final `switch` cleanup now covers multiple nested cases in the same outer switch, with two
  outer cases each merging their own nested final `switch` cleanup result before the outer switch PHI.
- Multi-nested final `switch` cleanup now has negative coverage for returning a branch-local owner after that owner was
  already consumed in the same nested case.
- Multi-nested final `switch` cleanup now supports consuming a branch-local scratch owner in one nested case while
  cleaning sibling branch-local scratch owners before their joins. Branch-local cleanup merge state now drops consumed
  entries for cleanup-bearing source bindings introduced inside the branch/case scope.
- Negative multi-nested final `switch` coverage now rejects reusing a branch-local scratch owner after it is consumed
  inside a nested case.
- Branch-local cleanup smoke assertions for three-case and multi-nested final `switch` coverage now share owner-list
  helpers for expected scratch cleanup and returned-owner cleanup suppression.
- Branch-local owned-result cleanup now covers an outer final `if` where both arms return through separate nested final
  `switch` joins, preserving returned owners while cleaning scratch owners in each nested case.
- Branch-local owned-result cleanup now also covers the mirror outer final `switch` shape where multiple cases return
  through nested final `if` joins and the default case returns directly.
- Mixed direct/nested branch-local owned-result cleanup now supports returned values flowing through same-type helper
  calls before the final merge. Helper-call returned local owners are consumed for branch ownership joins while sibling
  scratch owners still clean before the owned-result PHI.
- Same-type helper functions that return an owned `DynamicArray<T>` parameter now suppress callee-side parameter
  cleanup for that returned descriptor, leaving cleanup with the caller/ultimate consumer and avoiding duplicate frees.
- Helper-call returned-owner cleanup now covers multiple nested final `switch` cases, preserving returned descriptors
  through helper calls while cleaning branch-local scratch owners in each nested case.
- Helper-call returned-owner cleanup now also covers mirrored outer `if`/nested `switch` and outer `switch`/nested `if`
  combinations, preserving returned descriptors across helper calls while branch-local scratch cleanup still runs in
  each nested arm/case.
- Helper-call returned-owner misuse now has negative coverage: using a branch-local `DynamicArray<T>` owner after it
  was transferred through a same-type helper call in a nested control-flow leaf is rejected as use-after-move.
- Final ternary expressions now have helper-call returned-owner coverage when each branch constructs a fresh
  `DynamicArray<T>` owner and immediately returns it through a same-type helper call.
- Final ternary expressions now also support named `DynamicArray<T>` candidate owners allocated before the ternary:
  the selected owner is returned through the helper call, and the unselected owner is cleaned on its branch path.
- Final ternary named-owner helper-call transfer now has negative coverage for later reuse of the transferred owner.
  The checked fixture rejects `left_values` after `flag ? forward_values(left_values) : forward_values(right_values)`.
- Named helper-call ternary cleanup now recursively discovers the source owner through same-source-type helper-call
  arguments, so `forward_again(forward_values(left_values))` preserves the selected descriptor and cleans the
  unselected candidate before the ternary merge.
- Negative chained-helper ternary coverage now rejects reuse of `left_values` after that owner transfers through
  `forward_again(forward_values(left_values))`.
- Helper-call ternary cleanup now supports storing the selected owner in a local before returning that local as the
  final function result. The checked fixture verifies scratch cleanup while suppressing stale cleanup for `selected`.
- Negative local-return ternary coverage now rejects reusing `selected` after that local has been moved into a
  consuming owned parameter before the final return.
- Local-return ternary cleanup now supports forwarding the stored selected owner through distinct final helper
  consumers in another ternary before returning the final local owner. Ternary lowering snapshots ownership whenever
  both arms return an owned `DynamicArray<T>` owner, including same-owner arms, and only emits unselected-owner cleanup
  when the returned owner names differ.
- Negative branch-consumer local-return ternary coverage now rejects reusing `final_selected` after it moves into a
  consuming owned parameter before the final return.
- Nested branch-consumer local-return ternary cleanup now supports final consumer arms that themselves chain same-type
  helper calls before returning the final local owner.
- Negative chained branch-consumer ternary coverage now rejects reusing `selected` after the chained final-consumer
  ternary transfers it.
- Branch-consumer ternary cleanup now supports final consumer arms that allocate independent scratch owners, forward
  those scratch owners through same-type helpers, clean the forwarded scratch locally, and return the selected owner.
- Negative final-consumer scratch coverage now rejects reusing `scratch` after forwarding it through a same-type helper
  inside a branch-consumer helper.
- Branch-consumer ternary cleanup now supports final consumer helpers that move the selected owner into a local alias
  and return that alias. The move-consumption tracker treats named `DynamicArray<T>` parameters as consumed even when
  they have no local cleanup plan, preventing stale parameter cleanup after alias transfer.
- Negative alias-return branch-consumer coverage now rejects reusing the final-consumer parameter after it has moved
  into a returned local alias.
- Branch-consumer ternary cleanup now supports final consumer helpers that move the selected owner through a nested
  local alias chain and return the final alias, while suppressing stale cleanup for the parameter and each
  intermediate alias.
- Negative nested-alias branch-consumer coverage now rejects reusing the first alias after it moves into a returned
  second alias.
- Branch-consumer ternary cleanup now supports asymmetric final-consumer alias depths: one helper can return a single
  alias while the sibling helper returns a nested alias chain, with stale cleanup suppressed for all moved aliases.
- Negative asymmetric-alias branch-consumer coverage now rejects reusing the shallow-arm alias after it moves into the
  returned owner.
- Branch-consumer ternary cleanup now supports final consumer helpers that return locally aliased selected owners
  through same-type helper-call chains, while suppressing stale cleanup for the parameter and intermediate aliases.
- Negative alias-helper-call branch-consumer coverage now rejects reusing an alias after it moves into a same-type
  helper-call return path.
- Branch-consumer ternary cleanup now supports final consumer helpers that store same-type helper-call results in
  another local before returning, with stale cleanup suppressed for the stored returned owner.
- Negative stored-helper-result branch-consumer coverage now rejects reusing `returned` after it moves into the final
  return owner.
- Branch-consumer ternary cleanup now supports final consumer helpers that store same-type helper-call results through
  asymmetric local chains before returning, with stale cleanup suppressed for both stored locals.
- Negative asymmetric stored-helper branch-consumer coverage now rejects reusing `final_return` after it moves into the
  final owner.
- Branch-consumer ternary cleanup now supports final consumer helpers that return through a three-local helper-result
  chain, with stale cleanup suppressed for every moved helper-result local.
- Negative three-local helper-result branch-consumer coverage now rejects reusing `middle_return` after it moves into
  `final_return`.
- Branch-consumer ternary cleanup now supports final consumer helpers whose helper-result locals are named differently
  per branch.
- Negative distinct-local branch-consumer coverage now rejects reusing a branch-specific helper-result local after it
  moves.
- Branch-consumer ternary cleanup now supports final consumer helpers that mix direct same-type helper-call returns with
  distinct branch-local helper-result chains.
- Negative mixed direct/local branch-consumer coverage now rejects reusing a distinct branch-local helper-result after
  it moves.
- Branch-consumer ternary cleanup now supports final consumer helpers receiving the selected owner through nested
  same-type helper-call arguments.
- Negative nested helper-argument branch-consumer coverage now rejects reusing `selected` after it transfers to a final
  branch consumer.
- Branch-consumer ternary cleanup now supports asymmetric nested same-type helper-call arguments across final consumer
  branches.
- Negative asymmetric nested helper-argument branch-consumer coverage now rejects reusing `selected` after it transfers
  to a final branch consumer.
- Branch-consumer ternary cleanup now supports nested helper-call arguments feeding final consumer helpers that return
  through branch-local helper-result chains.
- Negative nested-argument local-chain branch-consumer coverage now rejects reusing a branch-local helper-result after
  it moves.
- Branch-consumer ternary cleanup now supports final consumer helper results feeding another branch-consumer ternary
  before return.
- Negative result-nested branch-consumer ternary coverage now rejects reusing `finished` after it feeds the second
  branch-consumer ternary.
- Branch-consumer ternary cleanup now supports second-stage wrapper helpers returning through asymmetric local chains
  before final return.
- Negative asymmetric wrapper-chain coverage now rejects reusing `wrapped_right_middle` after it moves into the final
  wrapper result.
- Branch-consumer ternary cleanup now supports second-stage wrapper helpers that mix direct helper-call returns with
  local-chain returns before final return.
- Negative mixed wrapper-chain coverage now rejects reusing `wrapped_right_middle` after a mixed direct/local wrapper
  transfer.
- Branch-consumer ternary cleanup now supports second-stage wrapper helpers receiving the transferred owner through
  nested helper-call arguments.
- Negative nested wrapper-argument coverage now rejects reusing `finished` after a nested helper-call argument transfers
  it to a second-stage wrapper helper.
- Branch-consumer ternary cleanup now supports second-stage wrapper results feeding a final consumer helper before
  return.
- Negative wrapper-result final-consumer coverage now rejects reusing `final_selected` after the selected wrapper
  result moves into the final consumer helper.
- Outer final `if` cleanup now supports nested final `switch` joins where one nested case consumes a branch-local
  scratch `DynamicArray<T>` owner, omits cleanup for that consumed owner, and still cleans sibling scratch owners
  before the outer merge.
- Negative outer final `if` plus nested final `switch` coverage now rejects reusing the consumed branch-local scratch
  owner in the same nested case.
- Final scalar `if` and `switch` cleanup now promotes the first typed branch-local cleanup-plan case from diagnostic
  proof to emitted IR: if one branch/case consumes an owned `DynamicArray<T>` parameter and a sibling leaves it live,
  the sibling cleanup path emits the bound-parameter element drop walk, descriptor deallocation, and descriptor
  finalization before the merge, then records the owner as consumed for ownership-state merging.
- Negative final scalar `if` and `switch` coverage now rejects caller-side reuse after the final-control-flow consumer
  function takes ownership of an owned `DynamicArray<T>` parameter.
- Final scalar `if` and `switch` cleanup now also supports preexisting local `DynamicArray<T>` cleanup owners. When one
  arm/case transfers the local descriptor into an owned parameter and a sibling leaves it live, the sibling emits the
  local descriptor cleanup before merge and records the owner as consumed for ownership-state merging.
- Negative lowering-smoke coverage now pins the matching post-merge ownership state for preexisting local
  `DynamicArray<T>` owners. After the final `if` or `switch` cleanup/transfer merge, a direct internal read of `items`
  reports `use after move: items`; source-level post-final reuse remains unavailable in ordinary function bodies.
- Returned aggregate-field `DynamicArray<T>` descriptors can now participate in same-owner computed `for` cleanup when
  an existing field cleanup plan proves a finite owner path such as `returned.values`. The computed cleanup path reuses
  the seeded field descriptor storage, emits element Drop walks when authorized, deallocates the descriptor, and
  finalizes the field storage.
- The same returned aggregate-field computed cleanup rule now covers nested finite member paths such as
  `returned.inner.values`. The internal owner proof remains a dotted owner path matched to an existing seeded cleanup
  plan; no new language syntax is introduced.
- Computed `DynamicArray<T>` cleanup now commits the consumed-owner transfer state before leaving the computed-loop
  branch scope. This prevents later same-case reuse of a finalized payload binding such as `values` after the cleanup
  path has emitted element drops, descriptor deallocation, and descriptor zero-finalization.
- Final `switch` case lowering now has positive coverage for composing returned aggregate-field computed cleanup with
  branch-local `DynamicArray<T>` cleanup. The computed owner `returned.values` finalizes first, then the same-case
  `scratch` owner emits its element Drop walk, descriptor deallocation, and descriptor zero-finalization before the
  switch merge.
- The same final-switch composition shape now rejects branch-local owner reuse after transfer. A final expression that
  passes `scratch` to an owned-parameter helper twice fails with `use after move: scratch`.
- Nested returned aggregate-field owners now have the same final-switch composition coverage. The checked
  `returned.inner.values` fixture emits computed cleanup before same-case `scratch` cleanup and reaches the switch
  merge with both descriptors finalized.
- The nested final-switch composition now has paired branch-local reuse coverage. Passing same-case `scratch` to an
  owned-parameter helper twice after the `returned.inner.values` computed loop fails with `use after move: scratch`.
- Final `if` arm lowering now has positive coverage for composing returned aggregate-field computed cleanup with
  branch-local `DynamicArray<T>` cleanup. The checked `returned.values` fixture emits computed cleanup before same-arm
  `scratch` cleanup and reaches the `if` merge with both descriptors finalized.
- The direct final-if composition now has paired branch-local reuse coverage. Passing same-arm `scratch` to an
  owned-parameter helper twice after the `returned.values` computed loop fails with `use after move: scratch`.
- Nested returned aggregate-field owners now have the same final-if composition coverage. The checked
  `returned.inner.values` fixture emits computed cleanup before same-arm `scratch` cleanup and reaches the `if` merge
  with both descriptors finalized.
- The nested final-if composition now has paired branch-local reuse coverage. Passing same-arm `scratch` to an
  owned-parameter helper twice after the `returned.inner.values` computed loop fails with `use after move: scratch`.
- Final-if nested returned-field cleanup now also covers same-type aggregate helper forwarding. A helper returning
  `OuterBox` can forward `make_outer_box()` into a caller-owned `returned.inner.values` cleanup path while suppressing
  stale helper-parameter cleanup.
- The forwarded final-if nested returned-field shape now has paired owner-reuse coverage. Reusing
  `returned.inner.values` after the forwarded computed cleanup fails with `use after move: returned.inner.values`.
- Final-switch nested returned-field cleanup now also covers same-type aggregate helper forwarding. The caller-owned
  `returned.inner.values` cleanup path remains responsible after `forward_outer(make_outer_box())`, and same-case
  `scratch` cleanup still runs before the switch merge.
- The forwarded final-switch nested returned-field shape now has paired owner-reuse coverage. Reusing
  `returned.inner.values` after the forwarded computed cleanup fails with `use after move: returned.inner.values`.
- Branch-returned aggregate values now cover same-type helper forwarding before nested returned-field computed cleanup.
  The joined `OuterBox` result keeps caller-owned cleanup on `returned.inner.values` after `choose_outer` merges
  helper-forwarded branch results.
- The branch-forwarded nested returned-field shape now has paired owner-reuse coverage. Reusing
  `returned.inner.values` after the computed cleanup fails with `use after move: returned.inner.values`.
- Branch-returned direct aggregate-field cleanup now covers `PayloadBox` joins feeding `returned.values` computed
  cleanup, with paired reuse rejection after the computed loop.
- Branch-forwarded direct aggregate-field cleanup now covers helper-forwarded `PayloadBox` joins feeding
  `returned.values` computed cleanup, with paired reuse rejection after the computed loop.
- Mixed direct/helper-forwarded branch joins now cover returned direct aggregate-field cleanup. One branch returns
  `PayloadBox` directly, one branch forwards it through `forward_box`, and post-cleanup reuse is rejected.
- Mixed direct/helper-forwarded branch joins now cover nested returned aggregate-field cleanup. One branch returns
  `OuterBox` directly, one branch forwards it through `forward_outer`, and post-cleanup reuse is rejected.
- Mixed direct/helper-forwarded branch joins now feed final-if returned-field cleanup composition. The checked path
  cleans `returned.inner.values`, then branch-local `scratch`, with paired `scratch` reuse rejection.
- Mixed direct/helper-forwarded branch joins now feed final-switch returned-field cleanup composition. The checked case
  cleans `returned.inner.values`, then case-local `scratch`, with paired `scratch` reuse rejection.
- Mixed direct/helper-forwarded branch joins now feed final-if and final-switch direct returned-field cleanup
  composition. The checked `PayloadBox` paths clean `returned.values`, then local `scratch`, with paired `scratch`
  reuse rejection.
- Switch-returned aggregate fields now feed returned-field computed cleanup. The checked `PayloadBox` switch join
  cleans `returned.values` and rejects post-cleanup reuse.
- Switch-returned nested aggregate fields now feed returned-field computed cleanup. The checked `OuterBox` switch join
  cleans `returned.inner.values` and rejects post-cleanup reuse.
- Switch-returned nested aggregate fields now feed final-if and final-switch cleanup composition. The checked paths
  clean `returned.inner.values`, then local `scratch`, with paired `scratch` reuse rejection.
- Switch-returned direct aggregate fields now feed final-if and final-switch cleanup composition. The checked
  `PayloadBox` paths clean `returned.values`, then local `scratch`, with paired `scratch` reuse rejection.
- Switch-returned direct aggregate fields now cover helper-forwarded switch cases. The checked `PayloadBox` switch join
  calls `forward_box`, cleans caller-owned `returned.values`, suppresses stale `box.values` cleanup, and rejects
  post-cleanup `returned.values` reuse.
- Switch-returned nested aggregate fields now cover helper-forwarded switch cases. The checked `OuterBox` switch join
  calls `forward_outer`, cleans caller-owned `returned.inner.values`, suppresses stale `box.inner.values` cleanup, and
  rejects post-cleanup `returned.inner.values` reuse.
- Switch-forwarded direct aggregate fields now feed final-if and final-switch cleanup composition. The checked
  `PayloadBox` paths call `forward_box`, clean `returned.values`, then local `scratch`, suppress stale `box.values`
  cleanup, and reject `scratch` reuse.
- Switch-forwarded nested aggregate fields now feed final-if and final-switch cleanup composition. The checked
  `OuterBox` paths call `forward_outer`, clean `returned.inner.values`, then local `scratch`, suppress stale
  `box.inner.values` cleanup, and reject `scratch` reuse.
- Mixed direct/helper-forwarded switch cases now feed final-if and final-switch direct returned-field cleanup
  composition. The checked `PayloadBox` paths join direct and `forward_box` cases, clean `returned.values`, then local
  `scratch`, suppress stale `box.values` cleanup, and reject `scratch` reuse.
- Mixed direct/helper-forwarded switch cases now feed final-if and final-switch nested returned-field cleanup
  composition. The checked `OuterBox` paths join direct and `forward_outer` cases, clean `returned.inner.values`, then
  local `scratch`, suppress stale `box.inner.values` cleanup, and reject `scratch` reuse.
- Runtime-index constructor move shape-fault coverage now derives from shared production pipeline defaults and only
  overrides audit collection plus targeted fault injection. This keeps source Drop, runtime-index constructor move, and
  DynamicArray production gates under the same default option path.
- Runtime-index cleanup audit driver options and fully-enabled constructor move smoke calls now derive from shared
  production pipeline defaults, adding only audit/module-rewrite overrides where the test needs them.
- Runtime-index staged member-cleanup gate tests now use named helpers for audit-only, IR-mutation, and production-gate
  request states while deriving their base behavior from shared production defaults.
- Multi-candidate runtime-index cleanup fixtures now use the shared production-default audit/module-rewrite helper for
  separate-function, overlapping same-function, and non-overlapping same-function coverage.
- Single-candidate runtime-index module-mutation and module-rewrite checks now use named option helpers, including the
  adjacent DynamicArray computed-index rejection fixture.
- Runtime-index emission, insertion, mutation, and Drop-surface staged checks now use named option helpers that preserve
  the old gate boundaries while removing repeated option literals.
- Runtime-index source-drop audit-only and rewrite-execution-only staged checks now use named option helpers, keeping
  those gate boundaries visible while removing repeated raw option literals.
- The remaining runtime-index option-literal audit found no further helper cleanup that improves staged-gate clarity.
  Smoke coverage now pins the source-drop audit-only and rewrite-execution-only helper states directly.
- Runtime-index same-function splice-conflict records now carry trimmed source-line snippets for both conflicting
  candidates. Driver audit output and blocked emit-LLVM readiness diagnostics render those snippets alongside the
  existing candidate indexes, source lines, and IR splice ranges.
- Runtime-index module-IR production-readiness blocker reports now carry trimmed primary source-line text alongside the
  existing source-line numbers.
- Runtime-index member-cleanup mutation-stage reports now retain source-line metadata from the computed-index
  constructor move through mutation planning, readiness, authorization, guarded rewrite execution, and promotion
  status.
- Runtime-index member-cleanup mutation-stage audit and readiness reports now add trimmed source-text snippets in the
  pipeline layer, keeping source buffers out of lowering.
- Ordinary production `--emit-llvm` smoke coverage now pins runtime-index member cleanup for the source-backed
  nested-member and two-owner fixtures. The production path emits member-cleanup helpers, sibling cleanup calls, and
  descriptor deallocation without blocked member-cleanup diagnostics.
- Ordinary production object/link/run smoke coverage now covers the source-backed nested-member, two-owner, and two
  nested-owner runtime-index member-cleanup fixtures after normal `--emit-llvm`. The diagnostic member-cleanup run
  command remains only for typed promotion and execution-summary audit coverage.
- Ordinary production `--emit-object` and `--build` smoke coverage now covers those same member-cleanup fixtures through
  the user-facing artifact commands.
- Diagnostic member-cleanup run assertions now check only typed promotion summary identity, execution summary identity,
  helper target, and sibling-binding counts. Production behavior remains covered by ordinary CLI paths.
- Runtime-index member-cleanup diagnostic helper names now use summary wording in driver and smoke code. The retained
  test-only command spelling marks the explicit diagnostic CLI seam, not production behavior ownership.
- Runtime-index member-cleanup production-readiness output now promotes ready mutation/rewrite member cleanup into the
  top-level cleanup proof and production fields, and suppresses superseded old keyed production blocker and
  whole-element detail lines.
- Runtime-index member-cleanup production coverage now includes a source-backed `DynamicArray<Box>` transfer whose
  computed index comes from a final `if` helper, pinned across ordinary `run`, `--emit-llvm`, object/link/run,
  `--emit-object`, and `--build`.
- Runtime-index member-cleanup production coverage now also includes a source-backed `DynamicArray<Box>` transfer whose
  computed index comes from a final `switch` helper, pinned across the same ordinary user-facing paths.
- Runtime-index member-cleanup production coverage now includes an approved choice payload binding over a source-backed
  `DynamicArray<Box>` payload, pinned across ordinary `run`, `--emit-llvm`, object/link/run, `--emit-object`, and
  `--build`. DynamicArray index-read prelude detection now includes approved switch payload bindings.
- The approved choice-payload runtime-index member-cleanup shape now has negative smoke coverage for post-transfer
  payload reuse and missing owned-element Drop authorization.
- Scoped local DynamicArray cleanup now suppresses runtime-index cleanup owners before switch/branch-arm cleanup
  emission. The approved choice-payload member-cleanup fixture now pins a single `items.member_cleanup` path with no
  duplicate `items.dynamic_array_cleanup` loop.
- Runtime-index member cleanup now covers a nested choice-payload aggregate owner path,
  `holder.items[index + zero].box.item`. Member-owned DynamicArray reads preserve the projected descriptor pointer for
  the rewrite stage, and stored choice-payload cleanup suppresses matching promoted runtime-index owner paths.
- The nested choice-payload aggregate-owner runtime-index member-cleanup shape now has negative coverage for
  post-transfer member reuse and missing owned-element Drop authorization.
- Final switch/if ownership reuse failures now render the direct `use after move` diagnostic instead of wrapping it in
  final-control-flow lowering context. Runtime-index member-cleanup reuse diagnostics retain precise owner/index paths.
- DynamicArray owned-element push Drop-authorization diagnostics now include the source owner and element type, so
  runtime-index cleanup setup failures identify the missing obligation without relying on fixture names.
- Runtime-index member-cleanup production blocker diagnostics now include source-line metadata when the originating
  constructor move is known.
- Runtime-index member-cleanup production blocker diagnostics now include trimmed source text when source-line metadata
  is available.
- Runtime-index member-cleanup promotion blocker diagnostics now carry source-line metadata from the gate or matched
  readiness record and include trimmed source text when the source buffer is available.
- Runtime-index member-cleanup promotion checklist and promotion seam reports now carry source-line metadata and
  trimmed source text when the originating constructor move is known.
- Runtime-index member-cleanup typed promotion gate reports now carry source-line metadata and trimmed source text when
  the originating constructor move is known.
- Runtime-index member-cleanup execution summary reports now carry source-line metadata from the typed promotion gate
  and trimmed source text in pipeline report output when source text is available.
- Runtime-index member-cleanup helper binding and primary production-readiness reports now carry source-line metadata
  and trimmed source text when source text is available.
- Runtime-index member-cleanup function-rewrite candidate, edit-script, staged-apply, and module-mutation reports now
  carry source-line metadata and trimmed source text when source text is available.
- Runtime-index member-cleanup plan, proof, sketch, target, emission gate, insertion, composition, and CFG-slice reports
  now carry source-line metadata and trimmed source text when source text is available.
- Runtime-index member-cleanup source-correlation audit closed the remaining raw audit enrichment mismatch: promotion
  blocker lines now receive trimmed source text in the lowering-emission report path as well as the readiness report
  path.
- Three-case owned-result `DynamicArray<Payload>` switch, nested-switch, and mixed switch/if cleanup fixtures now have
  generic CLI production coverage across ordinary `run`, `--emit-llvm`, object/link/run, `--emit-object`, and
  `--build`.
- Owned-result `DynamicArray<Payload>` ternary helper-call, named helper-call, named chained helper-call, and
  branch-consumer scratch cleanup fixtures now have generic CLI production coverage across ordinary `run`, `--emit-llvm`,
  object/link/run, `--emit-object`, and `--build`.
- Owned-result branch-consumer direct, chained, alias, nested-alias, asymmetric-alias, helper-alias, local-chain,
  three-local-helper, distinct-local-name, and mixed-direct cleanup fixtures now have the same generic CLI production
  coverage matrix.
- Returned aggregate-field stored choice-payload forwarding, branch-forwarding, nested-field, distinct nested-field,
  and multi-hop returned forwarding `DynamicArray` fixtures now have generic CLI production coverage across ordinary
  `run`, `--emit-llvm`, object/link/run, `--emit-object`, and `--build`.
- Owned-result branch-consumer nested-ternary, asymmetric-wrapper, mixed-wrapper, nested-wrapper-argument, and
  wrapper-result final-consumer cleanup fixtures now have the same generic CLI production coverage matrix.
- Owned-result branch-consumer nested helper-argument and asymmetric nested helper-argument cleanup fixtures now have
  the same generic CLI production coverage matrix.
- A generic CLI coverage-gap audit found remaining positive `DynamicArray` cleanup fixtures outside the production CLI
  matrix. Direct returned, alias-chain, helper-call, choice-payload, aggregate-field, nested-field, and branch-returned
  computed cleanup fixtures now have generic CLI production coverage.
- Branch-forwarded, branch-mixed-forwarded, and switch-forwarded returned aggregate-field and nested aggregate-field
  owned-computed cleanup fixtures now have generic CLI production coverage.
- Branch-mixed-forwarded, switch-forwarded, and switch-mixed-forwarded returned aggregate-field and nested
  aggregate-field final-if/final-switch cleanup fixtures now have generic CLI production coverage.
- Straight helper-forwarded returned nested aggregate-field final-if/final-switch cleanup fixtures now have generic CLI
  production coverage.
- Choice-payload switch/final-switch binding owned-computed cleanup fixtures now have generic CLI production coverage.
- Local final-if/final-switch `DynamicArray` cleanup fixtures, including consumed-owner variants, now have generic CLI
  production coverage.
- Owned-parameter branch/switch `DynamicArray` cleanup fixtures now have generic CLI production coverage.
- Owned-result direct, returned-local, and nested final-if/final-switch `DynamicArray` cleanup fixtures now have generic
  CLI production coverage.
- Owned-result direct nested-if/switch and mixed if-switch/switch-if branch cleanup fixtures now have generic CLI
  production coverage.
- Owned-result multi-nested-switch, if-two-switches, and switch-two-ifs cleanup fixtures now have generic CLI
  production coverage.
- Returned aggregate-field and nested aggregate-field final-if/final-switch cleanup fixtures now have generic CLI
  production coverage.
- Switch-returned base, aggregate-field, and nested aggregate-field computed/final-control cleanup fixtures now have
  generic CLI production coverage.
- Remaining owned-result helper cleanup fixtures now have generic CLI production coverage. The positive
  `dynamic_array*cleanup_run.or` fixture audit now reports no remaining generic CLI production gaps.
- The generic CLI `DynamicArray` cleanup production matrix is split into targeted CTest modes for owned-result,
  returned, control-flow, and forwarded cleanup groups while preserving direct all-mode smoke execution.
- Generic CLI timing showed `core` and forwarded cleanup as the longest split modes. Forwarded cleanup now has
  narrower returned-final, forwarded-computed, forwarded-final, and wrapper-final-consumer CTest modes.
- Generic CLI runtime-indexed constructor/member cleanup coverage is isolated into its own CTest mode, keeping `core`
  focused on non-runtime-index fixture families while preserving direct all-mode execution.
- Void-returning null-safe member calls used as statements lower through receiver-tag control flow: the present branch
  extracts the `Maybe<T>` payload and emits the void member call, the empty branch skips the call, and both branches
  merge without materializing `Maybe<Unit>`.
- Value-level `Maybe<Unit>` uses a tag-only LLVM `i1` ABI. `false` represents `Empty`; `true` represents `Some(unit)`.
  Source context retains the distinction between `Maybe<Unit>` and `Bool`, and LLVM-only `i1` inference remains
  `Bool`. Constructors emit constants without payload storage or temporary instructions.
- Null-safe `Unit` method calls materialize that tag-only value when used as expressions. The empty receiver path
  contributes `false`; the present path invokes the void method and contributes `true`; an LLVM `phi i1` merges both
  paths. Direct returns and typed immutable bindings preserve the source-level `Maybe<Unit>` identity.
- Descriptor-backed runtime-index DynamicArray cleanup now zero-finalizes the descriptor owner after deallocation,
  matching the newer member-cleanup rewrite tail.
- Runtime-index constructor-move IR-shape diagnostics now report descriptor-owner zeroing separately from inline
  element zeroing, so descriptor-backed cleanup readiness is explicit and unambiguous.
- Descriptor-backed runtime-index cleanup production readiness now requires descriptor-owner zeroing; synthetic fault
  coverage verifies that omitting the descriptor finalization tail blocks IR-shape readiness.
- Runtime-index DynamicArray sibling-path fixtures now run through the ordinary production CLI matrix, covering direct,
  computed, and nested sibling paths across IR emission, object emission, host linking, and build execution.
- Runtime-index member cleanup negative fixtures now pin the same diagnostics across ordinary `run`, `--emit-llvm`,
  `--emit-object`, and `--build` for post-move reuse and missing-Drop boundaries.
- Runtime-index direct computed-index member reuse rejection now uses the same production diagnostic matrix as sibling
  and nested reuse rejects.
- Runtime-index nested sibling-member cleanup now pins compiler-derived helper bindings for outer and nested sibling
  fields, replacing the old source-backed missing-sibling rejection with positive production coverage.
- Runtime-index member cleanup multi-owner IR checks now pin helper reuse: same-shape cleanup emits one helper
  definition and owner-specific helper calls for each cleanup site.
- Runtime-index choice-payload member cleanup IR checks now pin packet choice cleanup handoff before the promoted
  member cleanup loop while keeping old payload descriptor cleanup suppressed.
- Runtime-index branch/switch computed-member cleanup IR checks now pin one helper definition and one owner-specific
  helper call for each single-owner shape.
- Simple scalar and owned-element computed `DynamicArray<T>` examples now participate in backend object emission
  coverage alongside the nested computed examples.
- Simple scalar and owned-element computed `DynamicArray<T>` examples now have explicit example-smoke IR shape
  assertions for loop emission, cleanup handoff, Drop walks, deallocation, and descriptor zeroing.
- Branch-returned and switch-returned computed `DynamicArray<Payload>` owner-mismatch fixtures now pin the same
  ownership-join diagnostic across ordinary `run`, `--emit-llvm`, `--emit-object`, and `--build`.
- Scalar computed `DynamicArray<UInt32>` owner-mismatch fixtures now pin the same ownership-join diagnostic across
  ordinary `run`, `--emit-llvm`, `--emit-object`, and `--build`.
- Static indexed aggregate DynamicArray owner paths now normalize into the existing fixed-array cleanup-owner naming
  convention, so expressions like `holders[0].items` and `holders[0 as UInt64].items` can prove descriptor ownership
  when a matching lowered cleanup plan exists. Dynamic indexes remain outside this computed-iterable proof path.
- Static indexed aggregate DynamicArray computed-loop production coverage now exercises a `for ... in` over
  `holder.buckets[0].values` / `holder.buckets[0 as UInt64].values`, including runtime execution, LLVM emission,
  object emission, host linking, computed cleanup, sibling cleanup, and descriptor zeroing.
- Nested static indexed aggregate DynamicArray computed-loop production coverage now exercises a `for ... in` over
  `holder.grid[1][0].values` / `holder.grid[1 as UInt64][0 as UInt64].values`, including the same production artifact
  and cleanup checks for the normalized `holder.grid.element1.element0.values` owner path.
- Static indexed aggregate DynamicArray owner-mismatch coverage now pins rejection for distinct fixed-array element
  owners like `holder.buckets[0].values` and `holder.buckets[1].values` across ordinary `run`, `--emit-llvm`,
  `--emit-object`, and `--build`.
- Nested static indexed aggregate DynamicArray owner-mismatch coverage now pins rejection for distinct nested
  fixed-array element owners like `holder.grid[1][0].values` and `holder.grid[0][1].values` across the same production
  CLI paths.
- Static indexed aggregate DynamicArray nested same-owner ternary coverage now proves and emits
  `true ? holder.buckets[0].values : false ? holder.buckets[0 as UInt64].values : holder.buckets[0].values` through
  the same production CLI paths.
- Static indexed aggregate owner-name normalization is factored into explicit decimal-index and aggregate-step helpers,
  with source-query smoke coverage for nested `Array<Array<...>>` owner names like
  `grid.element1.element0.items`.
- Simple forwarded-parameter same-owner computed `DynamicArray<T>` leaves now have source-query and production CLI
  coverage. A ternary over `items` and `forward_items(items)` proves the same descriptor owner and emits through
  `run`, `--emit-llvm`, `--emit-object`, and `--build`.
- Forwarded-parameter computed `DynamicArray<T>` owner-mismatch coverage now proves helper-call leaves map back to
  their argument owner before ownership joining; `left` versus `forward_items(right)` is rejected across the same
  production CLI paths.
- Multi-hop forwarded-parameter computed `DynamicArray<T>` leaves now cover `forward_again(items)` through
  `forward_items(items)`, proving same-owner cleanup and rejecting distinct-owner joins across source-query and
  production CLI paths.
- Cyclic forwarded-parameter computed `DynamicArray<T>` helper chains now have bounded-recursion rejection coverage.
  The resolver exhausts its finite forwarding depth and reports an unsupported computed shape across source-query and
  production CLI paths.
- Acyclic forwarded-parameter computed `DynamicArray<T>` chains now pin the resolver depth boundary: sixteen
  forwarding helpers prove the original owner in source-query coverage, while longer synthetic chains reject as an
  unsupported computed shape. Depth-nine fixture coverage now emits, builds, runs, and participates in mutation smoke
  coverage across production paths.
- Source-query forwarding coverage now uses shared C++ helpers for one-parameter `DynamicArray<UInt32>` forwarding
  signatures and source functions, reducing fixture scaffolding duplication without changing the resolver model.
- Forwarded-parameter computed `DynamicArray<T>` helper bodies that move the parameter into one typed local alias and
  return that alias now resolve back to the original argument owner across source-query and production CLI paths.
- The same forwarded-parameter local-alias proof is pinned for immutable `let` bindings, covering both accepted typed
  local binding forms without expanding helper-body shape.
- Forwarded-parameter local-alias proof remains intentionally narrow: helper bodies with extra statements reject as
  unsupported computed shapes, and alias reassignment rejects at the ownership boundary before computed cleanup
  planning.
- Forwarded-parameter helper calls now resolve through final `if` and final `switch` value statements when every
  continuing branch forwards the same `DynamicArray<T>` parameter owner, with source-query and production CLI coverage.
- Final-control forwarded-parameter helpers now have negative coverage for distinct owner parameters: source-query
  planning reports owner mismatch, while production lowering rejects the helper's branch or case ownership mismatch
  before computed-loop cleanup planning.
- Nested final-control forwarded-parameter helpers now have same-owner coverage for a final `if` containing a final
  `switch`, with all continuing leaves proving the same `DynamicArray<T>` parameter owner.
- Nested final-control forwarded-parameter helpers now have distinct-owner negative coverage for a final `if`
  containing a final `switch`; source-query planning reports owner mismatch, while production lowering rejects the
  inner case ownership mismatch before computed-loop cleanup planning.
- Final-control forwarded-parameter helpers now cover branch-local alias leaves in final `if` and final `switch`
  blocks; each accepted branch stays limited to one typed alias binding followed by the final alias value.
- Final-control alias-leaf forwarding now has negative coverage for branch blocks with extra statements and alias
  reassignment, preserving the intentionally narrow proof boundary across final `if` and final `switch`.
- Returned aggregate-field computed leaves now resolve through proven forwarding helpers, so
  `forward_box(returned).values` maps back to the original `returned.values` cleanup owner; owner-mismatch and
  unsupported helper-body boundaries are covered in source-query and production CLI paths.
- Nested returned aggregate-field computed leaves now resolve through the same projected-helper forwarding path, so
  `forward_outer(returned).inner.values` maps back to `returned.inner.values` with matching positive and negative
  coverage.
- Static-indexed returned aggregate-field computed leaves now resolve through projected-helper forwarding for literal
  and cast-literal indexes, so `forward_holder(holder).buckets[0].values` maps back to
  `holder.buckets.element0.values`; dynamic indexes and unsupported helper bodies remain rejected.
- Internal choice-payload computed leaves now resolve through projected-helper forwarding when the variant payload
  owner is statically proven, so the source-query path `forward_packet(packet).Primary.values` maps back to
  `packet.Primary.values`; this does not add direct variant-payload projection to Orison source syntax.
- Source-level choice-payload switch bindings now have forwarded-packet production coverage: `switch
  forward_packet(packet)` can bind the payload, run a same-owner computed `DynamicArray<T>` loop, emit object code,
  link, and execute, while post-loop payload reuse remains rejected.
- Returning a named choice value now marks the choice owner consumed for payload cleanup planning, preventing callee
  cleanup after ownership has transferred to the caller.
- Forwarded choice-payload switch-binding coverage now includes final `if` and final `switch` helpers that return the
  same `Packet` owner through direct and forwarded branches, preserving computed payload cleanup and caller-owned
  return cleanup transfer.
- Final-control lowering now marks named choice returns consumed before branch/case ownership merge, aligning direct
  named choice returns with helper-forwarded choice returns.
- Final-control `Packet` helpers now have negative production coverage for distinct owners, pinning branch and case
  ownership diagnostics when direct and forwarded arms return different choice values.
- Final-control `Packet` helpers now have positive production coverage for branch-local alias leaves in final `if` and
  final `switch` blocks when every arm returns the same choice owner through one typed local alias.
- Final-control `Packet` branch-local alias returns now have negative production coverage for extra statements and
  alias reassignment, preserving the narrow accepted proof shape.
- Nested final-control `Packet` alias returns now have production coverage for a final `if` containing a final
  `switch`, including same-owner cleanup success and distinct-owner rejection.
- The 2026-09-03 implementation gap snapshot records `DynamicArray<T>` as production-usable for proven fixture
  families, with arbitrary user composition still incomplete.
- Branch-selected direct temporary receiver chains now have production coverage for `count` and Unit-tail mutation
  after descriptor-returning forwarding. The branch PHI feeds the synthesized receiver temporary; cleanup transfers
  through the forwarding result and runs once after the tail call.
- Returned aggregate-field direct receiver chains now infer concrete record field source types during generic method
  specialization collection. `make_box().values.forward().count()` and the Unit-tail mutation form now lower through
  production run and emit-LLVM paths with cleanup transferred to the forwarded descriptor.
- Static-indexed aggregate-field direct receiver chains now infer indexed sequence element source types during generic
  method specialization collection. `make_holder().buckets[0].values.forward().count()` and the Unit-tail mutation
  form lower through production run and emit-LLVM paths, with selected descriptor cleanup transferred to the forwarded
  descriptor and unselected sibling element descriptors cleaned at function return.
- Nested static-indexed aggregate-field direct receiver chains now have production coverage for
  `make_grid().grid[1][0].values.forward().count()` and the Unit-tail mutation form. The existing indexed-sequence
  source-type inference composes across nested fixed-array projections, with selected descriptor cleanup transferred to
  the forwarded descriptor and unselected sibling descriptors cleaned at function return.
- Returned aggregate projections with more than one reachable `DynamicArray` descriptor now lower on production emit
  paths when every unselected descriptor has a static record-field or fixed-array path. Single-descriptor aggregate
  projections remain accepted.
- Runtime-indexed returned aggregate-field direct receiver chains now lower when the returned aggregate has a finite
  record-field or fixed-array descriptor set. The selected descriptor is loaded through the runtime path, its original
  slot is zeroed, and every descriptor slot in the spilled aggregate receives normal cleanup.
- Runtime-indexed fixed-array projections in returned aggregate receiver paths now emit a production bounds guard before
  the selected descriptor GEP. The guard compares the runtime index with the fixed array length and branches to the
  existing bounds-failed runtime trap on failure.
- Runtime-indexed returned aggregate receiver bounds coverage now includes an out-of-bounds execution fixture. The
  fixture uses `row = 2` for a two-element fixed array and verifies the generated trap path exits nonzero.
- Runtime-index expression helpers now centralize decimal literal detection, runtime-index classification, and
  recursive runtime-indexed projection discovery for lowering and module runtime declaration collection.
- Runtime-indexed fixed-array projections in aggregate read/address/assignment paths now share the same bounds guard
  used by returned aggregate receiver lowering before emitting runtime-index GEPs.
- Runtime bounds prelude declaration discovery records inferred record-constructor locals, so aggregate paths such as
  `var log = Log(...); log.entries[index]` request the bounds trap declaration when guarded.
- Runtime-indexed fixed-array value indexing now emits a bounds guard before spilling and GEP-loading the selected
  element. Runtime-index constructor source-slot finalization reuses that checked index for zeroing the moved slot.
- Same-function runtime-index constructor cleanup with two fixed-array move candidates now verifies and runs when the
  guarded value-index blocks give cleanup rewrite distinct insertion points.
- Runtime-indexed record-constructor fixed-array moves now include out-of-bounds execution coverage. Index `2` into
  `Array<Inner, 2>` reaches the shared bounds trap before element load or source-slot finalization.
- Runtime-indexed choice-constructor fixed-array moves now have matching out-of-bounds execution coverage, confirming
  the shared value-index guard also protects choice payload construction.
- Runtime-indexed fixed-array GEP audit found the active selected-value and source-slot finalization paths guarded
  before runtime-index GEP emission. Cleanup-walk GEPs remain covered by their loop bounds rather than the selected
  index guard.
- Runtime-indexed DynamicArray constructor sibling-member transfer has been promoted from stale rejected fixture status
  to production run coverage. The source moves `items[index + zero].item`, emits the member-cleanup helper for sibling
  fields, deallocates the descriptor, and succeeds through run, emit-LLVM/link, emit-object, and build paths.
- Constructor computed-index move fixtures with production success now use `_run` names. The promoted set covers
  record, fixed-array, single-payload choice, multi-payload choice, owned multi-variant choice, and runtime-indexed
  DynamicArray constructor moves.
- A follow-up runtime-index `_rejected` fixture probe found no remaining fixture that succeeds on both production
  `run` and `--emit-llvm`. Current runtime-index `_rejected` names therefore continue to represent negative coverage.
- Runtime-indexed DynamicArray nested member cleanup missing-Drop diagnostics now include the source line and trimmed
  source text for the move site. The fixture remains rejected until all sibling Drop bindings needed by the generated
  member-cleanup helper are present.
- Runtime-indexed DynamicArray direct post-move reuse diagnostics now report the ownership violation directly as
  `use after move` on production paths, without the generic unsupported-return-expression wrapper.
- Runtime-indexed DynamicArray sibling and nested post-move reuse fixtures now assert the same direct ownership
  diagnostic and reject the stale unsupported-return-expression wrapper on emit-LLVM and production paths.
- Runtime-indexed choice-payload DynamicArray post-move reuse fixtures now assert direct `use after move` diagnostics
  and reject the stale unsupported-return-expression wrapper on emit-LLVM and production paths.
- Runtime-indexed choice-payload DynamicArray missing-Drop fixtures now assert line-bearing `DynamicArray.push`
  diagnostics at the first owned-element insertion site.
- A fresh runtime-index `_rejected` fixture audit on 2026-09-07 found no fixture that succeeds on either production
  `run` or `--emit-llvm`. Record- and choice-constructor runtime-index post-move reuse fixtures now have production
  negative coverage and assert the direct `use after move` diagnostic without the unsupported-return-expression wrapper.
- Runtime-indexed member-cleanup transfer fixtures for nested members, two owners, branch/switch-selected owners, and
  choice payloads now use full production smoke coverage across `run`, `--emit-llvm` link/run, `--emit-object`, and
  `--build` paths.
- Runtime-indexed returned aggregate receiver bounds coverage now includes the Unit-tail append-chain shape. The new
  out-of-bounds fixture verifies the selected descriptor GEP remains guarded before mutation and traps on production
  `run`.
- Returned aggregate direct receivers now reject paths that cross a growable `DynamicArray` element before selecting a
  nested descriptor. The diagnostic names the dynamic descriptor-enumeration blocker instead of suggesting a named
  binding workaround for this temporary-aggregate shape.
- Named aggregate direct receivers can now transfer a nested descriptor out of a growable `DynamicArray` element path
  such as `holder.items[index].values.forward().count()`. Lowering loads the selected descriptor, zeroes the source
  slot before the receiver call, runs the synthesized receiver cleanup, and leaves parent-owner cleanup in place.
- The same named dynamic-element receiver transfer path now covers Unit-tail mutation through
  `holder.items[index].values.forward().append_value(...)`. Production coverage pins run, emit-LLVM/link, emit-object,
  build, selected-slot zeroing, receiver cleanup, and parent `DynamicArray<Bucket>` cleanup.
- Named dynamic-element receiver bounds coverage now includes an out-of-bounds count fixture. The guard compares the
  runtime index before selected descriptor load and source-slot zeroing, and production `run` exits nonzero through the
  shared bounds trap when index `2` targets a two-element owner.
- Named dynamic-element receiver transfers now mark the selected nested descriptor owner consumed, using the
  runtime-index owner path such as `holder.items[index].values`. Follow-up receiver reuse of that path rejects with a
  direct `use after move` diagnostic on production emit and run paths.
- Unit-tail named dynamic-element receiver mutation now has matching post-transfer reuse coverage:
  `holder.items[index].values.forward().append_value(...)` followed by `holder.items[index].values.count()` rejects
  statically with the same owner path.
- Named dynamic-element receiver coverage now includes computed index expressions such as `index + zero`. The
  production success path preserves the dynamic bounds guard, selected descriptor transfer, and cleanup behavior; the
  reuse path rejects as `use after move: holder.items[(index + zero)].values`.
- Computed-index named dynamic-element receiver coverage now includes the Unit-tail mutation form
  `holder.items[index + zero].values.forward().append_value(...)`. Production checks pin mutation cleanup, and
  follow-up reuse rejects with the same computed owner path.
- Computed-index named dynamic-element receiver mutation now has out-of-bounds coverage. The fixture evaluates
  `index + one` to `2`, checks the computed index before descriptor transfer, and traps through the shared bounds path
  on production `run`.
- Named dynamic-element receiver coverage now composes computed indexing with an additional nested record-field hop:
  `holder.items[index + zero].box.values.forward().count()`. Production checks pin the nested `Bucket` to
  `BoxedValues` projection, selected descriptor transfer, cleanup, reuse rejection, and out-of-bounds trap behavior.
- The nested computed-index receiver projection now covers the Unit-tail mutation form:
  `holder.items[index + zero].box.values.forward().append_value(...)`. Production checks pin mutation cleanup, precise
  post-transfer reuse rejection, and bounds trapping before the nested descriptor transfer.
- Generic method specialization collection now seeds switch-case choice payload source types before walking case
  statements. Choice-bound `DynamicArray` payloads therefore support nested computed receiver chains such as
  `items[index + zero].box.values.forward().count()`, with success, reuse rejection, and bounds coverage.
- Value-producing statement blocks now accept leading `Unit` call statements before their final value expression. This
  enables choice-bound `DynamicArray` payload mutation chains such as
  `items[index + zero].box.values.forward().append_value(...)` inside switch cases, with production success, reuse
  rejection, and bounds coverage.
- Multi-payload choice variants now have production receiver-chain coverage for switch-bound payloads. The smoke
  matrix pins payload extraction for `Primary(items, marker)`, scalar payload use after receiver mutation, selected
  descriptor transfer, cleanup, reuse rejection, and bounds trapping.
- Multi-payload choice variants now also pin the expression-tail receiver-chain form. `Primary(items, marker)` coverage
  verifies `items[index + zero].box.values.forward().count()` can transfer and clean the selected descriptor while the
  scalar payload remains available for the final value expression.
- Switch ownership merge now treats consumed descendants of case-local payload bindings as branch-local. Multi-variant
  choices can therefore merge a receiver-transfer case such as `Primary(items, marker)` with a scalar fallback case
  without leaking `items[...]` ownership transfers across cases.
- Out-of-bounds runtime-trap fixtures now rely on compiler-derived cleanup instead of source-authored `interface Drop`
  and `implements Drop` stubs. Generic CLI smoke coverage preserves dynamic bounds guards, selected descriptor
  transfer setup, and nonzero runtime trap behavior for runtime-indexed constructor moves and DynamicArray receiver
  chains.
- DynamicArray cleanup capability, availability, and production-readiness typed state now use owned-cleanup pair names
  for element cleanup authorization metadata. Existing `element-drop-pairs` and `missing-element-drop-pairs` report
  text remains compatibility output.
- DynamicArray element cleanup walk helpers, test-only render options, test-only emitted-result vectors, and element
  cleanup symbol helpers now use owned-cleanup wording internally. Existing `.drop.*` IR labels and compatibility
  report text remain unchanged.
- DynamicArray bound-parameter cleanup proof fields and element cleanup invariant fields now use owned-cleanup wording
  internally. Existing `drop-proof` report text remains compatibility output.
- DynamicArray readiness smoke helpers, lowerer helper functions, and local report variables now use owned-cleanup
  wording internally. Existing `.drop.*` IR labels, drop-readiness report helper APIs, report text, CLI flags, and
  fixture names remain compatibility surfaces.
- Computed DynamicArray owner-mismatch diagnostics now include a short source-oriented branch-owner summary before the
  detailed audit chain, preserving the existing proof reports while making the immediate failure clearer.
- Computed DynamicArray owner-mismatch and cleanup-owner-unproven summaries now state the expected owner condition
  before listing resolved branch owners, so production diagnostics explain the blocked proof without requiring readers
  to infer the invariant from the detailed audit chain.
- Computed DynamicArray cleanup-owner-unproven summaries now include per-branch cleanup-owner proof statuses, allowing
  diagnostics to distinguish predicted semantic origins, audit-only parameter descriptors, missing cleanup plans, and
  proven lowered descriptors at the short-summary level.
- Computed DynamicArray cleanup-owner-unproven diagnostics are now treated as internal proof-suppression coverage.
  Ordinary same-owner source paths are expected to prove descriptor ownership before production lowering.
- Computed DynamicArray unsupported-shape diagnostics now include a short source-oriented summary before the detailed
  audit chain, while keeping the existing unsupported-shape proof report intact.
- Computed DynamicArray same-owner cleanup-proof failures now include a short source-oriented summary before the
  detailed audit chain, and owned-element cleanup-authorization failures now append a short source-oriented summary to
  the existing diagnostic.
- Computed DynamicArray forwarded-parameter planning now accepts finite direct and final-control alias handoffs with
  intervening harmless local bindings that do not mention the source owner or alias. Production coverage pins `run`,
  `--emit-llvm`, `--emit-object`, and `--build` for the accepted local-alias handoffs while keeping owner reads and
  reassignment rejected.
- The harmless-local alias handoff proof now has multi-local coverage across direct, final-if, and final-switch helper
  shapes. Name-use scanning includes ternary alternate arms before a local binding can be treated as harmless.
- The same scanner boundary now has negative coverage for direct, final-if, and final-switch alias helpers where a
  scalar local reads the transferred owner through a ternary alternate arm. Source-query coverage keeps those helper
  shapes out of accepted alias handoffs, while CLI fixtures verify the source is rejected as a use-after-move.
- Negative coverage now also spans binary, cast, and unary scalar locals that read the transferred owner after an alias
  binding. Direct, final-if, and final-switch helper shapes stay outside the accepted alias handoff proof, and CLI
  fixtures verify use-after-move rejection for each source shape.
- Forwarded-parameter computed cleanup now pins the mirrored nested final-control shape: final `switch` with a nested
  final `if` forwarding the same owner. This complements the existing final `if` with nested final `switch` coverage.
- The mirrored final `switch` with nested final `if` shape also has owner-mismatch rejection coverage, keeping
  differing nested branch owners blocked across source-query and production diagnostics.
- Nested final-control forwarded-parameter alias handoffs now cover both final `if` with nested final `switch` and
  final `switch` with nested final `if`, proving branch-local aliases can still resolve to the same cleanup owner.
- The same nested final-control alias shapes now reject ternary alternate owner reads after alias binding, preserving
  use-after-move safety across nested branch scanners.
- Nested final-control forwarded-parameter alias handoffs also reject reassignment of the alias from the moved owner,
  matching the direct final `if` and final `switch` alias reassignment boundary.
- Runtime-indexed member-cleanup rewrite enablement is centralized behind
  `runtime_indexed_member_cleanup_rewrite_enabled(...)`. The helper requires mutation request, production-gate request,
  apply authorization, and rewrite execution before the internal rewrite path is considered enabled; partial gate
  combinations remain disabled.
- The obsolete `--test-only-runtime-indexed-constructor-move-run` driver command has been removed. Its success and
  failure coverage now stays on ordinary production `run`, `--emit-llvm`, `--emit-object`, and `--build` paths.
- The obsolete `--test-only-runtime-indexed-member-cleanup-run` driver command has been removed. Its typed
  promotion-gate and execution-summary coverage now lives in direct pipeline smoke assertions, while production
  behavior remains covered by ordinary driver paths.
- Generic driver smoke coverage now names the computed DynamicArray owner-mismatch production-failure helper directly,
  keeping that rejection boundary distinct from unrelated reuse-rejection helpers.
- Runtime-indexed DynamicArray member/sibling reuse-rejection production coverage now uses a named helper, keeping that
  boundary distinct from receiver method-chain and fixed record/choice constructor reuse-rejection helpers.
- Receiver method-chain DynamicArray reuse-rejection production coverage now uses a named helper, keeping that boundary
  distinct from runtime-indexed member/sibling and fixed record/choice constructor reuse-rejection helpers.
- Runtime-indexed fixed record/choice constructor reuse-rejection production coverage now uses a named helper, leaving
  the broader production-failure-without helper as an internal delegate for named smoke boundaries.
- Receiver method-chain DynamicArray reuse-rejection emit-LLVM coverage now uses a named helper, matching the existing
  production-path receiver helper boundary.
- Runtime-indexed DynamicArray member/sibling reuse-rejection emit-LLVM coverage now uses a named helper, matching the
  existing production-path runtime-indexed member helper boundary.
- Runtime-indexed fixed record/choice constructor reuse-rejection emit-LLVM coverage now uses a named helper, leaving
  the broader emit-failure-without helper as an internal delegate for named smoke boundaries.
- The shared emit-LLVM diagnostic helper now uses delegate-oriented wording so fixture-family intent stays on named
  smoke helpers.
- The shared production-path diagnostic helper now uses delegate-oriented wording so fixture-family intent stays on
  named smoke helpers.
- Nested loop-control coverage now spans inner `while` `break`/`continue` and inner `repeat` `break`/`continue`
  paths for owned `DynamicArray<T>` parameter replacement plus stale-read rejection after inner moves.
- Aggregate-path `DynamicArray<T>` element assignment now emits authorized old-element cleanup when the dynamic-array
  index is the final assignment target, matching direct `items[index] = value` replacement semantics.
- Nested aggregate-path coverage verifies the same replacement cleanup and repeated move rejection through
  `holder.inner.items` field projections.
- Static-indexed aggregate-path coverage verifies replacement cleanup and repeated move rejection through
  `holder.items[0].values` projections.
- Runtime-indexed fixed-array aggregate-path coverage verifies replacement cleanup, fixed-array bounds guarding, and
  repeated move rejection through `holder.items[index].values` projections.
- Nested runtime-indexed fixed-array aggregate-path coverage verifies the same replacement cleanup, bounds guarding,
  and repeated move rejection through `holder.groups[group_index].items[item_index].values` projections.
- Nested runtime-indexed fixed-array aggregate-path out-of-bounds coverage verifies guard ordering and runtime trap
  behavior for the first selected fixed-array projection.
- Nested runtime-indexed fixed-array aggregate-path out-of-bounds coverage also verifies the second selected
  fixed-array projection traps before reaching the DynamicArray element guard.
- Nested runtime-indexed aggregate-path DynamicArray out-of-bounds coverage verifies both fixed-array guards pass
  before the DynamicArray element guard traps.
- Nested runtime-indexed aggregate-path DynamicArray success coverage verifies both fixed-array guards and the
  DynamicArray guard pass before old-element cleanup and replacement store.
- Nested runtime-indexed aggregate-path DynamicArray reuse-rejection coverage rejects dynamic-index element replacement
  after the same runtime-indexed descriptor projection has been moved.
- Runtime-indexed aggregate owner-key suffix formatting now has focused smoke coverage and a shared lowering helper,
  keeping call-argument move recording aligned with assignment-target reuse checks.
- Returned-temporary DynamicArray element receiver chains now lower for both read-only and Unit-tail mutation chains
  by cleaning the returned root descriptor while transferring the selected nested descriptor into the receiver owner.
- Returned-temporary DynamicArray element receiver out-of-bounds coverage verifies the dynamic index guard traps
  before selected descriptor transfer for both read-only and Unit-tail mutation chains.
- Returned-temporary DynamicArray element receiver smoke coverage verifies returned-owner transfer lowering stays
  separate from named-owner reuse tracking; source-level post-transfer reuse is not expressible for an unnamed
  returned aggregate.
- Returned-temporary nested DynamicArray element receiver coverage verifies `make_holder().items[index].box.values`
  paths lower for read-only, Unit-tail mutation, and out-of-bounds trap cases.
- Returned-temporary sibling-descriptor receiver coverage verifies selecting one descriptor field from a dynamic
  element still leaves sibling descriptor fields to returned-root cleanup.
- Returned-temporary sibling-descriptor out-of-bounds coverage verifies the dynamic index guard traps before selected
  descriptor transfer while keeping sibling cleanup metadata present in emitted IR.
- Returned-temporary DynamicArray element indexed replacement now materializes the returned aggregate into an internal
  temporary root, reuses aggregate assignment-target traversal, emits old-element cleanup before the replacement store,
  and emits returned-root cleanup before the function return.
- Returned-temporary indexed replacement out-of-bounds coverage verifies both the outer returned-root dynamic index
  guard and the inner selected-descriptor dynamic index guard trap before old-element cleanup or replacement stores.
- Returned-temporary nested runtime-indexed replacement coverage now verifies fixed-array guard ordering, DynamicArray
  guard ordering, old-element cleanup before replacement, and returned-root cleanup across all nested descriptor slots.
- Returned-temporary nested runtime-indexed replacement out-of-bounds coverage now verifies group-index, item-index,
  and value-index traps before the later replacement/cleanup path.
- Returned-temporary nested runtime-indexed replacement sibling-cleanup coverage now verifies the selected descriptor
  cleanup and each unselected sibling descriptor cleanup remain scheduled after the replacement store.
- Forwarded returned-root nested sibling-cleanup coverage now verifies computed cleanup for the consumed nested
  descriptor and regular cleanup for an unconsumed nested sibling descriptor.
- Forwarded returned-root nested sibling-cleanup coverage now includes final `switch` and mixed branch-join shapes,
  keeping selected computed cleanup and sibling descriptor cleanup aligned across control-flow exits.
- Forwarded returned-root nested sibling reuse-rejection coverage now verifies direct, final `switch`, and mixed
  branch-join attempts to reuse the consumed selected descriptor fail with `use after move`.
- Forwarded returned-root nested sibling-after-primary coverage now verifies the sibling descriptor may still be moved
  after computed cleanup consumes the selected `primary` field, across direct, final `switch`, and mixed branch-join
  exits.
- Forwarded returned-root nested sibling-after-primary coverage now also verifies primary computed cleanup completes
  before the sibling handoff and the sibling descriptor cleanup is owned by the callee.
- Returned-root nested sibling-after-primary coverage now mirrors the forwarded path with order-sensitive checks for
  direct, final `switch`, and branch-join exits.
- Returned-root nested sibling-after-primary reuse-rejection coverage now verifies direct, final `switch`, and
  branch-join attempts to reuse the moved sibling descriptor fail with `use after move`.
- Final-control ownership reuse diagnostics now preserve direct `use after move` messages from failing `if` and
  `switch` arms instead of adding final-control wrapper text.
- Return-expression aggregate-projection ownership diagnostics now preserve direct `use after move` messages instead
  of adding the generic return-expression wrapper text.
- CLI receiver/member reuse coverage now rejects both return-expression wrappers and lower-level
  `unsupported expression: use after move` wrapper text.
- Computed `DynamicArray<T>` owner proof now accepts direct aggregate helper forwarding with harmless local scalar
  bindings before the final returned owner. Returned aggregate-field, nested returned aggregate-field, and
  static-indexed aggregate-field fixtures cover the shape across pipeline and full CLI production paths.
- Source-query smoke coverage now separates harmless aggregate helper scalar locals from owner-touching extra
  statements, keeping accepted proof cases and rejected owner-read cases pinned independently.
- Forwarded choice-payload computed cleanup now has direct helper harmless-local coverage across source-query,
  pipeline, emit-object, build, and run smoke paths.
- Forwarded choice-payload final `if` and final `switch` branch-local alias helpers now have harmless-local positive
  production coverage. Owner-touching `extra` and reassignment fixtures remain rejected.
- Forwarded choice-payload nested final-control branch-local alias helpers now have harmless-local positive
  production coverage for `if`-then-`switch` and `switch`-then-`if` shapes.
- Returned aggregate receiver cleanup now excludes the exact selected descriptor when the projection path is fully
  static. Runtime-indexed selections keep conservative returned-root cleanup over finite descriptor candidates, while
  the selected descriptor slot is zeroed before cleanup reaches it.
- Returned aggregate indexed replacement keeps selected-descriptor cleanup even when the selected aggregate path is
  fully static. Element replacement updates one element inside the descriptor; it does not transfer descriptor
  ownership out of the returned root.
- Forwarded returned-root sibling-after-primary handoff now has production driver emit-LLVM coverage matching the
  pipeline assertions: primary cleanup completes first, sibling cleanup is emitted in the callee, and caller-side
  returned sibling cleanup is absent.
- Returned aggregate receiver cleanup now registers choice-typed sibling fields as internal addressable cleanup
  owners, allowing the existing tag-guarded choice payload cleanup path to clean unselected sibling payload
  descriptors without exposing cleanup syntax in user source.
- Returned aggregate receiver coverage now includes fixed arrays of records that contain choice payload DynamicArray
  siblings, proving finite array element choice owners reach the same tag-guarded cleanup path.
- Returned aggregate receiver coverage now includes nested fixed arrays of records that contain choice payload
  DynamicArray siblings, proving multidimensional finite choice-owner discovery reaches tag-guarded cleanup.
- Returned aggregate receiver cleanup now registers `Maybe<T>` sibling fields with DynamicArray descendants as
  internal addressable cleanup owners. Function return cleanup emits an `i1` guarded payload cleanup for active
  `Some` payloads.
- Returned aggregate receiver coverage now includes fixed arrays of `Maybe<DynamicArray<T>>` sibling payloads,
  proving finite array traversal composes with Maybe tag-guarded descriptor cleanup.
- Returned aggregate receiver coverage now includes nested fixed arrays of `Maybe<DynamicArray<T>>` sibling payloads,
  proving multidimensional finite traversal composes with Maybe tag-guarded descriptor cleanup.
- Returned aggregate receiver coverage now includes `Maybe<RecordWithDynamicArray>` sibling payloads, proving Maybe
  cleanup can extract nested record-field descriptors before returning the selected aggregate field.
- Returned aggregate receiver coverage now includes `Maybe<Array<DynamicArray<T>, N>>` sibling payloads, proving
  Maybe payload cleanup can descend into finite arrays of descriptors.
- Returned aggregate receiver coverage now includes `Maybe<Array<Array<DynamicArray<T>, N>, M>>` sibling payloads,
  proving Maybe payload cleanup can descend through multidimensional finite arrays of descriptors.
- Returned aggregate receiver coverage now includes `Maybe<Array<RecordWithDynamicArray, N>>` sibling payloads,
  proving Maybe payload cleanup composes finite array traversal with nested record-field descriptor extraction.
- Returned aggregate receiver coverage now includes `Maybe<Array<Array<RecordWithDynamicArray, N>, M>>` sibling
  payloads, proving multidimensional finite arrays compose with nested record-field descriptor extraction under a
  Maybe tag guard.
- Choice and Maybe payload descriptor cleanup discovery now share one internal traversal for DynamicArray leaves,
  finite arrays, and record fields. Choice and Maybe handling still differ only at the tag-guard emission layer.
- Returned aggregate receiver projection discovery now shares the same array/record traversal for selected
  DynamicArray descriptors, Maybe owners, and Choice owners. Each collection mode still keeps its own boundary rule,
  so registration and tag-guard emission remain distinct.
- Returned aggregate receiver Maybe-owner and Choice-owner projection registration now share one addressable-binding
  helper after discovery. Selected DynamicArray descriptor cleanup still remains separate to preserve selected-path
  exclusion and descriptor cleanup-plan setup.
- Returned aggregate receiver selected DynamicArray descriptor cleanup registration now uses one helper that preserves
  selected-path exclusion, lowered-local descriptor status, and source-line propagation.
- Choice and Maybe payload cleanup emission now share descriptor cleanup preparation for obligation planning,
  owned-element authorization, sequence verification, and emitted cleanup report registration. Their tag-guard branch
  emission remains separate.
- Returned aggregate receiver coverage now includes Choice payload records containing `DynamicArray<T>` descriptors,
  proving Choice tag-guarded cleanup can extract nested record-field descriptors before returning the selected field.
- Returned aggregate receiver coverage now includes Choice payload fixed arrays of `DynamicArray<T>` descriptors,
  proving Choice tag-guarded cleanup composes finite array traversal with direct descriptor cleanup.
- Returned aggregate receiver coverage now includes Choice payload nested fixed arrays of `DynamicArray<T>`
  descriptors, proving Choice tag-guarded cleanup composes multidimensional finite traversal with direct descriptor
  cleanup.
- Returned aggregate receiver coverage now includes Choice payload fixed arrays of records containing
  `DynamicArray<T>` descriptors, proving Choice tag-guarded cleanup composes finite array traversal with nested
  record-field descriptor extraction.
- Returned aggregate receiver coverage now includes Choice payload nested fixed arrays of records containing
  `DynamicArray<T>` descriptors, proving Choice tag-guarded cleanup composes multidimensional finite traversal with
  nested record-field descriptor extraction.
- Choice payload cleanup emission now uses a shared helper for descriptor-owner skip decisions, keeping
  runtime-indexed cleanup ownership and consumed-owner filtering together before tag-guarded descriptor cleanup emits.
- Direct DynamicArray receiver lowering now shares lowered-local cleanup plan registration for returned aggregate
  sibling descriptors and receiver temporaries, preserving source-line propagation and descriptor-storage status.
- Statement lowering now shares lowered-local DynamicArray cleanup plan construction for source declarations,
  aggregate-descendant seeding, and assignment-target cleanup while preserving call-site diagnostics.
- Switch payload DynamicArray cleanup seeding now records the matched pattern source line on lowered-local cleanup
  plans, aligning payload-bound cleanup metadata with statement and direct receiver cleanup metadata.
- Runtime-indexed constructor-move coverage now pins the whole-element boundary: moving `items[index]` into a
  constructor is cleanup-production ready through the constructor-move path, while member-cleanup promotion remains
  blocked with `member-path none`.
- Runtime-indexed member cleanup helper binding reports now mark production enabled when the concrete helper
  definition is ready, aligning helper metadata with the already-promoted mutation path.
- Runtime-indexed member cleanup readiness reports now render a promoted production-readiness view when typed
  promotion, mutation readiness, rewrite promotion, and module IR shape are all ready, so the member-specific report
  remains complete instead of suppressing the original stale production record.
- Runtime-indexed cleanup audit output now appends promoted-view member production-readiness lines beside raw
  report-only records. This preserves raw audit evidence while making the effective promoted readiness visible in the
  CLI audit stream.
- Runtime-indexed cleanup audit output now also appends a promoted-view module production-readiness line when member
  cleanup promotion is ready. The raw whole-element module readiness line remains unchanged and continues to describe
  the whole-element cleanup pipeline.
- Runtime-indexed module readiness now integrates member-cleanup promotion evidence when the member mutation path is
  production-enabled and module IR shape is ready. The module readiness report marks this as
  `member-cleanup-promotion integrated`, removing the need for a separate promoted-view module line in that case.
- Runtime-indexed member cleanup production-readiness now converges after module readiness integration. Proven member
  cleanup records remove stale module-mutation blockers and render as production-ready in the final audit stream,
  removing the need for a promoted-view member production line in that case.
- Runtime-index aggregate computed cleanup reports now name the explicit `runtime aggregate cleanup proof blocked`
  readiness seam when descriptor storage is known but cleanup-owner proof is still audit-only.
- Runtime-index aggregate computed cleanup handoff metadata now records branch descriptor storage, audit-proof presence,
  single-owner agreement, and descriptor-storage consistency as separate finite inputs while production cleanup remains
  disabled.
- Runtime-index aggregate computed cleanup authorization now has a dedicated internal metadata gate that consumes
  finite handoff inputs and reports authorization blocked separately from production emission.
- Runtime-index aggregate cleanup sequence planning now consumes that authorization gate and reports
  `cleanup authorization blocked` when handoff inputs are ready but production cleanup is still unauthorized.
- Runtime-index aggregate descriptor render and loop-control reports now preserve `cleanup authorization blocked`
  instead of collapsing the blocker back to generic cleanup-owner wording.
- Runtime-index aggregate element address/load, loop-continue, loop-render, loop-exit, and production gate reports now
  preserve `cleanup authorization blocked` through the rest of the computed cleanup metadata pipeline.
- Runtime-index aggregate cleanup authorization gates now carry a finite proof contract: named available proof inputs
  plus the remaining production cleanup authorization requirement, while production emission stays disabled.
- Cleanup sequence and production emission gate reports now preserve that finite proof contract so downstream blocked
  diagnostics keep the missing production cleanup authorization visible.
- Production cleanup authorization is now tracked as a named internal readiness predicate across the authorization gate,
  cleanup sequence, and production emission gate reports while emission remains disabled.
- Runtime-index aggregate production cleanup authorization can now be satisfied from internal lowering state for
  metadata-only tests; the contract can become ready while cleanup authorization and production emission remain blocked.
- When that internal contract is ready, runtime-index aggregate cleanup authorization now advances to metadata-only
  authorized planning and can build production-gate metadata while final emission remains disabled.
- Production emission gate reports now separate metadata readiness from IR mutation permission with an explicit
  mutation-allowed predicate that remains blocked while production emission stays disabled.
- Production emission mutation permission now opens only when production-gate readiness, the cleanup authorization
  contract, production cleanup authorization, and cleanup insertion capability are all ready; production emission still
  remains separately disabled until the final mutation path is enabled.
- Production mutation preview reporting now records a metadata-only `would mutate` decision once the production gate,
  sequence, and mutation permission are ready, without performing module IR mutation.
- Production mutation preview reporting now includes a final module-IR mutation authorization gate. It defaults to
  blocked, so `would mutate` can be true while `will mutate` remains false until the internal gate is enabled.
- Production mutation execution now renders a verifier-safe private module IR constant for each production sequence,
  appends those non-comment lines only when `will mutate` is true, records the exact inserted line count, and reports
  `ir changed` when the candidate reaches module IR.
- Production mutation execution now composes that proof artifact as a verifier-checked function-slice rewrite, inserting
  a non-comment local instruction at the owning function entry terminator rather than appending a module-level global.
  The report records candidate availability, rewrite application, and LLVM verifier status.
- Production mutation execution now uses the first rendered production-sequence instruction as the function-slice
  candidate, so the gated rewrite inserts a real descriptor load instead of a synthetic proof instruction.
- Production mutation execution now expands the verifier-gated function-slice candidate to the full descriptor
  extraction prefix: descriptor load plus data, length, and capacity extracts.
- Production mutation execution now stages a verifier-gated computed-loop skeleton by splitting the owning function's
  return terminator, inserting descriptor extraction plus loop control, adding a synthetic body-to-continue branch,
  and resuming with the original return from the computed-loop exit block.
- Production mutation execution now records LLVM verifier diagnostic text for blocked computed-loop mutation
  candidates, matching the existing runtime-indexed cleanup candidate reporting pattern.
- Production mutation execution now replaces the synthetic body-to-continue placeholder with a copied lowered body from
  the existing source loop, retargeting the loop item and continue label to the mutation loop and namespacing copied
  temporary SSA values.
- Production mutation execution now replaces the existing numbered computed-loop region with the unnumbered mutation
  loop, copies exit cleanup/finalization into the mutation exit block, and verifies the old numbered loop is absent in
  the mutated module.
- Pipeline smoke coverage now proves the replacement path on both local same-owner and local nested same-owner
  computed DynamicArray production mutation fixtures.
- Computed DynamicArray production metadata collection now seeds annotated local `DynamicArray<T>` bindings initialized
  from matching DynamicArray-returning calls, letting returned-owned locals enter the same gate/sequence path as
  constructor-backed locals.
- Pipeline smoke coverage now proves the returned-owned computed DynamicArray production mutation path: the numbered
  source loop is replaced by the unnumbered mutation loop, owned element cleanup and descriptor deallocation remain in
  the rewritten IR, and object emission accepts the mutated module.
- Computed DynamicArray production metadata collection now also seeds annotated aggregate locals and their
  DynamicArray field cleanup plans, letting returned aggregate-field owners reach production gate/sequence readiness.
- Production mutation execution now retargets the descriptor load to the actual storage operand from the replaced
  source loop. This keeps aggregate-field rewrites valid when normal lowering assigns a unique projection storage name.
- Pipeline smoke coverage now proves the returned aggregate-field owned computed DynamicArray production mutation path,
  including owned element cleanup, descriptor deallocation, numbered loop removal, and object emission.
- Pipeline smoke coverage now also proves the nested returned aggregate-field production mutation path for owners like
  `returned.inner.values`.
- Branch- and switch-returned aggregate-field fixtures reuse the same descriptor-storage retargeting path and now have
  mutation coverage proving readiness, rewrite execution, numbered loop removal, cleanup preservation, and object
  emission.
- Forwarded branch/switch returned aggregate-field fixtures, including nested and mixed-forwarded variants, now use the
  same verified mutation smoke helper. Remaining numbered aggregate-field computed-loop checks are concentrated in
  final-control cleanup families that still assert `computed_for.1` source-loop lowering.
- Final-control returned aggregate-field cleanup families now also use the verified mutation smoke helper against their
  `computed_for.1` source loops. Coverage includes final `if` and final `switch` shapes across direct, returned-through
  switch, forwarded, mixed-forwarded, nested, and forwarded-nested aggregate-field owners.
- Computed DynamicArray production metadata collection now seeds direct `DynamicArray<T>` choice payload bindings from
  choice `switch` cases. Explicit choice-payload computed-loop fixtures now have verified mutation coverage over their
  `values.computed_for.1` source loops.
- Forwarded choice-payload computed-loop fixtures now also use the verified mutation path for owner `values` over
  `values.computed_for.1`, including harmless-local, final-control, branch-local alias, and nested final-control
  variants.
- Computed DynamicArray production metadata collection now also seeds fixed-array aggregate element owners like
  `holder.buckets.element0.values` and `holder.grid.element1.element0.values`. Static-indexed aggregate computed-loop
  fixtures now have verified mutation coverage over their numbered source loops.
- Forwarded-parameter computed-loop fixtures now use verified mutation coverage for owner `items`, including multi-hop,
  local/let alias, depth8/depth9, final-control, and alias final-control variants.
- Returned-owned computed-loop fixtures now use verified mutation coverage for alias-chain, helper-call,
  returned-choice-payload, branch-returned, and switch-returned variants.
- Returned aggregate-field helper fixtures with harmless extra statements now use verified mutation coverage for
  direct and nested owners.
- Local final-control consumed-owner cleanup fixtures now verify consume-before-cleanup ordering for final `if` and
  final `switch` paths.
- Owned-scope cleanup fixtures now pair their direct cleanup-order assertions with table-driven object/link/run
  coverage.
- Owned-parameter forwarding and branch-join fixture files now pair migrated source-drop cleanup checks with direct
  object/link/run coverage.
- Remaining migrated cleanup fixture tables now use explicit `source_drop_spelling_*` names and a shared helper, making
  their compatibility-guard role distinct from mutation and executable coverage.
- Returned forwarding cleanup fixtures now also participate in the source-drop spelling guard, covering parameter,
  multi-hop, branch-join, choice-branch, direct aggregate-field, nested aggregate-field, and branch nested-field
  forwarding shapes.
- Returned choice-payload forwarding cleanup fixtures now also participate in the source-drop spelling guard, covering
  direct, stored, branch, nested, and distinct stored Choice forwarding shapes.
- Owned-result final-control cleanup fixtures now also participate in the source-drop spelling guard, covering direct,
  returned-local, and nested final-if/final-switch result cleanup shapes.
- Owned-result mixed/nested branch cleanup fixtures now also participate in the source-drop spelling guard, covering
  if/switch composition, three-case switches, multi-nested switches, two-switch/two-if compositions, consumed scratch,
  and helper-call variants.
- Owned-result helper and named-ternary cleanup fixtures now also participate in the source-drop spelling guard,
  covering direct helper calls, unnamed ternaries, named ternaries, chained forwarding, and local returns.
- Owned-result ternary branch-consumer cleanup fixtures now also participate in the source-drop spelling guard,
  covering base, chained, scratch, direct-alias, nested-alias, and asymmetric-alias variants.
- Owned-result ternary branch-consumer helper cleanup fixtures now also participate in the source-drop spelling guard,
  covering alias helper forwarding, stored local returns, asymmetric stored helpers, and three-local helper chains.
- Owned-result ternary branch-consumer nested-helper cleanup fixtures now also participate in the source-drop spelling
  guard, covering distinct local names, mixed direct forwarding, nested helper arguments, asymmetric arguments, and
  nested local chains.
- Owned-result ternary branch-consumer result-nested cleanup fixtures now also participate in the source-drop spelling
  guard, covering symmetric, asymmetric, mixed, nested-wrapper-argument, and final-consumer variants.
- A source-spelling guard audit over 149 positive `record Payload` cleanup-run fixtures found 90 guarded and 59
  uncovered fixtures. Direct owned-parameter plain, branch, and switch cleanup now join the guard-and-run table,
  bringing the audited matrix to 93 guarded fixtures with 56 remaining.
- Forwarded-parameter control-flow and harmless-local cleanup fixtures now all participate in the source-drop spelling
  guard. The nine added variants bring the audited matrix to 102 guarded fixtures with 47 remaining.
- Indexed-aggregate cleanup fixtures now all participate in the source-drop spelling guard. The table now covers
  static, dynamic, forwarded-helper, and returned runtime-indexed variants; the five additions bring the audited
  matrix to 107 guarded fixtures with 42 remaining.
- Returned aggregate-field helper and final-control cleanup fixtures now all participate in the source-drop spelling
  guard. The 26 added direct, nested, forwarded, branch, switch, mixed, and sibling variants bring the audited matrix
  to 133 guarded fixtures with 16 remaining.
- Returned aggregate-field base, forwarding, and sibling cleanup fixtures now all participate in the source-drop
  spelling guard. The 14 additions bring the audited matrix to 147 guarded fixtures, leaving only the projected-
  argument and consumed-scratch singletons.
- Projected-argument forwarding and multi-nested-switch consumed-scratch cleanup fixtures now participate in the
  source-drop spelling guard. All 149 positive `record Payload` cleanup-run fixtures are guarded.
- A fresh production-lowering gap audit separates safety rejections from proof limitations. Forwarding helpers now
  resolve same-owner ternary arguments through the existing single-owner gate, with full production coverage. Missing,
  literal, unknown-owner, mixed-owner, and post-move-read shapes remain rejected. The new positive fixture extends the
  source-drop spelling audit to 150 guarded fixtures with none uncovered.
- The broad `dynamic_array_complete_contract.or` fixture now exercises scalar and owned `DynamicArray<T>` methods from
  `main`, and CLI core-mode coverage pins run, build, specialization, indexed projection, owned replacement cleanup,
  and final owned descriptor cleanup for that contract.
- The `dynamic_array_owned_parameter_cleanup_run.or` fixture now has an executable `main` and is covered by the
  existing array CLI forwarding-mode run, emit-object, and build checks for owned-parameter cleanup.
- A positive `dynamic_array*_run.or` fixture coverage audit found no remaining run fixtures outside the existing CLI
  smoke harnesses. The remaining unmatched `dynamic_array_cleanup_audit.or` fixture is intentionally audit-only and
  keeps its single-function shape for drop-report assertions.
- Final-control forwarded choice-payload alias fixtures with an extra post-forward owner read now report the direct
  `use after move: packet` diagnostic instead of a generic branch/case lowering failure. The source remains rejected;
  the change tightens the safety explanation without expanding accepted syntax or ownership behavior.
- Owned `DynamicArray<T>` element scalar projection now has explicit production CLI coverage. The accepted
  `values[0].value` path is pinned beside rejected owned-element copy and owned aggregate projection fixtures, keeping
  the safety boundary visible in tests.
- Named aggregate fields containing `DynamicArray<T>` now admit scalar element reads through the descriptor-aware
  element-path lowerer. Field projection precedes descriptor loading and length checks, while aggregate-owned cleanup
  remains attached to the enclosing record.
- Paired runtime coverage for named aggregate-field scalar reads proves an out-of-bounds index reaches the descriptor
  bounds abort before data projection, element addressing, or loading.
- Nested named aggregate fields containing `DynamicArray<T>` use the same descriptor-aware scalar read path. Recursive
  record projection reaches the descriptor, while cleanup remains attached to the enclosing outer record and delegates
  through the nested record cleanup.
- Paired runtime coverage for nested aggregate-field scalar reads proves recursive projection completes before the
  descriptor bounds abort and no element address or load executes on failure.
- Named aggregate-field scalar assignment now has awaited-index compile-link-run coverage. The assignment path projects
  the descriptor, checks its runtime length, stores one element, permits readback, and retains enclosing-record cleanup.
- Paired runtime coverage for named aggregate-field scalar assignment proves an out-of-bounds awaited index reaches the
  descriptor bounds abort before element addressing or replacement storage.
- Nested named aggregate-field scalar assignment now has awaited-index compile-link-run coverage. Recursive record
  projection reaches the descriptor, one bounded element store supports readback, and cleanup remains rooted at the
  enclosing outer record while delegating through the inner record.
- Paired runtime coverage for nested aggregate-field scalar assignment proves an out-of-bounds awaited index completes
  recursive projection and task cleanup before descriptor bounds failure, with replacement storage confined to the
  in-bounds block.
- Local scalar append now has awaited-value compile-link-run coverage. Synchronization completes before capacity
  selection, the zero-capacity descriptor grows, the awaited scalar is stored at the old length, and the updated
  descriptor supports readback and automatic cleanup.
- DynamicArray append lowering now accepts mutable aggregate-field receivers through the existing aggregate assignment
  target path. Runtime-symbol discovery infers aggregate receiver types, ensuring field append growth receives its
  prelude declaration. Awaited-value coverage pins projection, growth, field writeback, readback, and record cleanup.
- Nested mutable aggregate-field append reuses the same receiver path through multiple record projections. Awaited-value
  compile-link-run coverage pins descriptor growth and writeback at the nested field plus recursive outer cleanup.
- Aggregate-field append safety coverage proves immutable record roots and previously transferred DynamicArray fields
  remain rejected before append IR emission. The receiver generalization does not weaken mutability or ownership gates.
- Fixed-array indexed record-field append now has compile-link-run coverage. Aggregate-path reads distinguish inline
  array indices from the later DynamicArray index, allowing post-append scalar readback while descriptor writeback and
  cleanup remain rooted at the indexed field and enclosing record.
- Runtime-selected fixed-array record-field append now has compile-link-run coverage. DynamicArray element-path reads
  preserve bracketed semantic owner names for ownership analysis while using sanitized `.element` names in LLVM IR;
  fixed-array bounds checks guard both append and readback projections.
- The paired out-of-bounds runtime-selected receiver exits through the fixed-array bounds abort before entering the
  append continuation. Await, growth, descriptor writeback, and readback remain isolated in the in-bounds CFG path.
- Nested runtime-selected fixed-array record-field append now has compile-link-run coverage. Both aggregate dimensions
  perform bounds checks before append, descriptor writeback targets the twice-indexed field, readback repeats both
  checks, and enclosing record cleanup delegates through both record layers.
- The outer-dimension out-of-bounds counterpart exits through the row bounds abort before projecting the selected
  `Group`. Column bounds, await, growth, descriptor writeback, and readback remain isolated in the outer in-bounds path.
- The inner-dimension counterpart crosses a valid row projection and exits through the column bounds abort before
  projecting a `Bucket`. Await, growth, descriptor writeback, and readback remain isolated in the inner in-bounds path.
- Awaited owned-record append now has compile-link-run coverage. A `Payload` task result moves from typed concurrency
  storage into grown `DynamicArray<Payload>` storage, supports scalar field readback, then participates in the automatic
  initialized-element cleanup walk before descriptor deallocation.
- Awaited nested-owned-record append now has compile-link-run coverage. The task creates a scalar DynamicArray and
  transfers its descriptor inside `Payload`; outer `DynamicArray<Payload>` cleanup calls the generated `Payload`
  cleanup for each initialized element before releasing its own 24-byte element storage. Aggregate-path scalar reads
  can cross the outer descriptor, a record field, and the inner descriptor with an independent bounds check at each
  dynamic index.
- The inner-descriptor out-of-bounds counterpart reaches the second bounds branch only after the outer projection
  succeeds. The abort block dominates no inner data projection or scalar load, and linked execution exits with code
  `134`.
- The outer-descriptor out-of-bounds counterpart exits through the first bounds branch before record-element
  addressing, field projection, or inner descriptor loading. Together, the success and two failure fixtures cover the
  complete two-level literal-index bounds matrix.
- Runtime-selected nested scalar readback preserves each nonliteral `UInt64` through its corresponding descriptor
  bounds check and element address. The outer value selects the `Payload`; the inner value selects its scalar element,
  and recursive owned-element cleanup retains the same order.
- The runtime-selected inner failure counterpart preserves both SSA index values. The outer value reaches record
  projection, while the inner value reaches the second bounds abort before inner data projection or scalar loading.
- The runtime-selected outer failure counterpart reaches the first bounds abort before record-element addressing,
  field projection, or inner descriptor loading. Runtime-selected nested reads now have complete success and two-level
  failure coverage.
- Runtime-selected nested scalar assignment has compile-link-run coverage. Assignment lowering checks both descriptors
  before storing the scalar, read lowering repeats both checked projections, and recursive owned-element cleanup keeps
  the same inner-before-outer order.
- The runtime-selected inner assignment failure counterpart crosses the valid outer projection, then exits through the
  inner bounds abort before scalar element addressing or storage.
- The runtime-selected outer assignment failure counterpart exits through the first bounds abort before record
  projection, inner descriptor inspection, or scalar storage. The two-level runtime-selected assignment bounds matrix
  now covers success plus both failure levels.
- A direct awaited `UInt64` now composes as the inner assignment index after a valid outer DynamicArray projection.
  Synchronization and consumed-handle cleanup precede inner descriptor bounds, scalar storage, readback, and recursive
  owned-element cleanup.
- The out-of-bounds awaited inner assignment-index counterpart returns `1`, destroys the consumed task handle, then
  reaches the inner bounds abort before scalar element addressing or storage.
- A direct awaited `UInt64` now composes as the outer assignment index before record projection. Synchronization and
  consumed-handle cleanup precede outer descriptor bounds, then inner bounds, scalar storage, readback, and recursive
  owned-element cleanup complete successfully.
- The out-of-bounds awaited outer assignment-index counterpart returns `1`, destroys the consumed task handle, then
  reaches the outer bounds abort before record projection, inner descriptor bounds, or scalar storage.
- Direct awaited `UInt64` values now compose as both indices of one nested DynamicArray assignment. Left-to-right
  synchronization and one cleanup per consumed handle precede their corresponding descriptor checks; scalar storage,
  readback, and recursive cleanup complete during linked execution.
- The paired inner bounds-failure case consumes the valid outer index and failing inner index in left-to-right order,
  then aborts before scalar element addressing or storage.
- The paired outer bounds-failure case consumes the failing outer index, then aborts before record projection. Inner
  synchronization, inner handle cleanup, inner descriptor inspection, and scalar storage remain in the outer
  in-bounds continuation.
- Direct awaited `UInt64` values now compose through both indices of aggregate-path nested DynamicArray scalar reads.
  Each handle is consumed before its corresponding descriptor check; scalar loading and recursive cleanup complete
  during linked execution.
- The paired inner read bounds-failure case consumes the valid outer index and failing inner index in source order,
  then aborts before inner data projection, scalar element addressing, or loading.
- The paired outer read bounds-failure case consumes the failing outer index, then aborts before record projection.
  Inner synchronization and cleanup, inner descriptor access, scalar addressing, and loading remain in the outer
  in-bounds continuation. The two-awaited scalar-read bounds matrix now covers success and both failure levels.
- Generic aggregate-path fallback no longer bypasses the owned-element read boundary after specialized DynamicArray
  index lowering rejects a value copy. Existing receiver and local negative fixtures retain their diagnostic.
- Direct runtime-index aggregate computed loops now emit bounded descriptor-storage projections for owners such as
  `holder.buckets[selected].values`. The semantic owner remains bracketed for proof metadata while LLVM labels use the
  sanitized owner spelling.
- Forwarded-helper runtime-index aggregate computed loops now reuse the proven source owner for descriptor storage.
  Shapes like `forward_holder(holder).buckets[selected].values` project from the original `holder` storage and do not
  call the forwarding helper while forming the descriptor address.
- Nested runtime-index aggregate computed loops now emit bounded descriptor-storage projections for multi-step fixed
  arrays such as `holder.grid[row][column].values`, including one runtime bounds check per dynamic fixed-array index.
- Forwarded-helper nested runtime-index aggregate computed loops now use the same source-owner projection path for
  shapes such as `forward_holder(holder).grid[row][column].values`; descriptor formation projects from `holder`
  storage rather than calling the helper.
- Nested runtime-index aggregate owner mismatches remain rejected when ternary branches resolve to different runtime
  indexed owners such as `holder.grid[row][column].values` and `holder.grid[column][row].values`.
- Forwarded-helper nested runtime-index aggregate owner mismatches use the same recovered source-owner diagnostic, so
  forwarding does not hide branch mismatches between runtime-indexed aggregate descriptors.
- Runtime-index aggregate descriptor lowering now separates source-owner projection planning from IR emission. Direct,
  forwarded, and nested computed-loop paths keep the same emitted descriptor projection while future aggregate cases can
  reuse the validated projection plan.
- Aggregate-path smoke coverage now pins the runtime-index aggregate projection-planning seam directly, including named
  roots, forwarded/call roots recovered from the semantic owner, and missing-root rejection.
- Aggregate-path smoke coverage now also pins the runtime-index aggregate projection emitter directly, including
  emitted bounds checks, nested fixed-array GEPs, final descriptor storage, and expected-source mismatch rejection.
- Returned-temporary nested runtime-index aggregate computed loops now support the one-selected-descriptor case by
  materializing the returned aggregate, moving the selected descriptor into internal cleanup storage, zeroing the
  aggregate field, and reusing the runtime-index projection renderer.
- Returned-temporary nested runtime-index aggregate computed loops now retain finite sibling `DynamicArray` descriptor
  cleanups for returned aggregate materialization. The selected descriptor is moved into computed-loop cleanup storage,
  while sibling descriptors are registered under internal returned-aggregate member cleanup owners and emitted before
  the final return.
- Returned-temporary nested runtime-index aggregate computed loops now also register internal `Maybe` and `Choice`
  owner bindings for returned aggregate siblings whose payloads contain `DynamicArray` descriptors. Final cleanup can
  now reuse the existing tag-aware Maybe and Choice cleanup emitters for those returned aggregate member owners.
- Returned aggregate sibling projection and cleanup registration now live in a dedicated returned-aggregate cleanup
  helper header. Aggregate-path smoke coverage pins finite descriptor, Maybe-owner, Choice-owner, and emitted GEP
  projection behavior at the helper seam.
- Returned aggregate materialization and selected descriptor move/zeroing now also live in the returned-aggregate
  cleanup helper. Aggregate-path smoke coverage pins the emitted alloca/store, selected descriptor load/store, zeroing,
  and selected-owner binding registration.
- Returned aggregate sibling path collection now has a grouped helper result that carries descriptor, Maybe-owner, and
  Choice-owner paths together. Aggregate-path smoke coverage pins grouped collection counts and wrapper parity.
- Returned aggregate sibling registration now uses one grouped helper for descriptor cleanup plans plus Maybe/Choice
  owner bindings. Aggregate-path smoke coverage pins descriptor cleanup plan registration and addressable owner
  bindings from the grouped result.
- Choice-payload computed cleanup fixtures that were previously emit-LLVM-only now have driver CLI run coverage. The
  smoke test verifies owned payload cleanup IR and executable behavior for ordinary and final-switch payload bindings.
- Returned aggregate-field computed cleanup fixtures that were previously emit-LLVM-only now have driver CLI run
  coverage with non-zero program return values. The smoke test verifies cleanup IR and executable behavior for direct
  and nested aggregate-field payloads.
- Returned aggregate-field `*_computed_for_cleanup_run.or` fixtures now pair their existing IR, object, and build
  checks with direct executable run coverage across direct, switch, branch, forwarded, nested, and helper-returned
  payload shapes.
- Final-if and final-switch returned aggregate-field branch-local cleanup fixtures now pair their existing IR, object,
  and build checks with direct executable run coverage across direct, switch, forwarded, mixed-forwarded, nested, and
  helper-forwarded payload shapes.
- Returned aggregate-field choice and Maybe sibling cleanup fixtures now pair their existing IR, object, and build
  checks with direct executable run coverage across scalar payload, record payload, fixed-array payload, and nested
  fixed-array payload shapes.
- The sibling-after-primary cleanup fixture audit found no missing executable coverage. The accepted returned and
  forwarded nested aggregate-field sibling-after-primary fixtures already use the generic CLI full-production helper,
  which covers source run, emitted LLVM link/run, emitted object, and built executable paths.
- Stored choice-payload forwarding fixtures now pair their detailed array-driver IR, object, and build checks with
  direct executable run coverage across aggregate-field, nested aggregate-field, branch, and distinct-owner switch
  forwarding shapes.
- The stored choice-payload forwarding rejected-path audit found no dedicated rejected fixtures for that family. All
  matching stored choice-payload forwarding fixtures are accepted run fixtures covered by the generic CLI
  full-production matrix and by the detailed array-driver IR/object/build/run checks.
- Direct returned-aggregate receiver lowering now reuses the returned-aggregate cleanup helper's descriptor-count
  walker when deciding whether a returned projection has sibling descriptors and when discovering Maybe/Choice owners.
  This keeps direct receiver cleanup gating aligned with returned runtime-index aggregate cleanup.
- Direct returned-aggregate receiver lowering now also reuses the returned-aggregate cleanup helper's projection path
  types, grouped sibling path collector, projection GEP emitter, and Maybe/Choice owner-binding registration. Its
  direct-only code now focuses on selected-descriptor exclusion for statically known selected paths.
- Returned aggregate descriptor cleanup registration now accepts an optional static selected descriptor path and skips
  that path when registering sibling cleanups. Direct returned-aggregate receiver lowering uses this shared skip policy
  for static paths and still retains cleanup when the selected path is runtime-dynamic. Runtime-index returned cleanup
  continues to register all finite sibling descriptors after the selected descriptor has been moved and zeroed.
- Returned aggregate grouped sibling registration now also accepts the same selected-descriptor policy. Direct
  returned-aggregate receiver lowering delegates descriptor, Maybe-owner, and Choice-owner registration through that
  grouped helper after discovering the selected path.
- Returned aggregate selected descriptor projection state now uses a shared helper shape with policy accessors for
  static selected-path skip and runtime-dynamic selected-path cleanup retention. Direct receiver lowering still owns
  traversal, expression lowering, and dynamic-index bounds emission for selected path discovery.
- Returned aggregate selected descriptor step construction now uses shared field and array-element append helpers.
  Direct receiver lowering still owns traversal, expression lowering, and dynamic-index bounds/control-flow emission.
- Returned aggregate receiver method-chain fixtures now pair direct run and emit-LLVM assertions with object emission and
  built-executable coverage for direct, static-indexed, nested static-indexed, sibling-field, and runtime-indexed
  aggregate receiver paths.
- Direct owned receiver fixtures now use the full production CLI helper across count, append-statement, method-chain,
  and ternary method-chain paths so object emission and built-executable behavior stay pinned beside IR assertions.
- Generic `DynamicArray<T>` parameter, projection, nested fixed-array projection, and call-result fixtures now use the
  full production CLI helper, aligning accepted generic fixtures with their existing IR assertions.
- Basic non-generic `DynamicArray<T>` receiver fixtures now use the full production CLI helper across length, local
  call-result, direct call-result, ternary call-result, and direct ternary count paths.
- Constructor member-transfer fixtures for nested, indexed, and indexed-sibling `DynamicArray<T>` member moves now use
  the full production CLI helper beside their existing IR-shape assertions.
- Runtime-index constructor fixtures now use the full production CLI helper for record sibling, choice sibling, and
  direct dynamic-array computed-index member move paths.
- Runtime-index dynamic-array constructor sibling fixtures now avoid duplicate run-only checks when full production
  coverage already exists, and computed-index constructor member move coverage now uses the same helper.
- Runtime-index record and choice constructor direct computed-index member move fixtures now use the full production
  CLI helper beside their existing guard IR checks.
- Runtime-index member cleanup audit reconciliation now carries promotion checklist metadata through lowering and
  pipeline results. When member cleanup promotion is integrated, the audit refreshes the checklist to ready and removes
  stale blocker diagnostic lines for the same site.
- Runtime-index member cleanup audit reconciliation now also carries promotion seam metadata through lowering and
  pipeline results. When the matching checklist is ready, the audit refreshes the seam line to remove stale
  helper-binding blockers for the same site.
- Runtime-index member cleanup audit reconciliation now carries edit-script validation, staged-apply, and
  module-mutation gate metadata through lowering and pipeline results. When production integration is proven for the
  same site, those staging lines are refreshed to production-enabled state with no stale production-mutation blockers.
- Runtime-index member cleanup audit reconciliation now refreshes mutation operation plans from the matching
  production apply-preview. Once application succeeds, operation plans report all planned edits as applied and
  production enabled, while operation validation remains a record of the pre-apply validation gate.
- Runtime-index member cleanup audit reconciliation now refreshes mutation conflict detection from the matching
  production apply-authorization. Once authorization succeeds, conflict detection reports apply allowed and production
  enabled while preserving the uniqueness and conflict-free proof details.
- Runtime-index cleanup audit rendering now selects the member-cleanup module rewrite state for top-level
  function-module verification and mutation lines when member cleanup promotion is integrated. Those lines now describe
  the promoted member cleanup path rather than the ordinary whole-element module rewrite path.
- Runtime-index member cleanup audit reconciliation now carries lower-level emission gate, IR insertion,
  IR composition, CFG slice, rewrite-candidate, and edit-script plan metadata through pipeline results. When production
  readiness is proven for the same site, those precursor records stay visible and report production-enabled state
  rather than stale report-only status.
- Runtime-index member cleanup owner/proof/sketch/target audit lines remain proof-only precursor records even after
  production integration. The emission gate is the first production-backed gate; earlier lines preserve the planning
  distinction and remain disabled or report-only by design.
- Runtime-index constructor-move readiness reports now classify whole-element runtime-index moves with empty member
  paths as `member-cleanup-promotion not-required`. Those moves use the ordinary runtime-index cleanup production path,
  so the summary no longer reports member-cleanup promotion blockers for them.
- Computed `DynamicArray<T>` ternary ownership planning now uses an explicit same-owner proof helper. Repeated leaves
  that all resolve to the same non-empty owner remain a single-owner join, while mixed owners still block lowering.
- Computed `DynamicArray<T>` forwarded-owner proof diagnostics now distinguish helper-cycle or over-depth resolution
  failure from generic unsupported computed shapes. The diagnostic remains metadata-only and does not expand accepted
  lowering shapes.
- Computed `DynamicArray<T>` forwarded-owner proof diagnostics now also classify non-depth forwarded helper proof
  failures as unsupported forwarded-owner shapes. This covers helper bodies or call arguments that the current proof
  model does not accept, while leaving accepted lowering behavior unchanged.
- Computed `DynamicArray<T>` forwarded-owner proof diagnostics now keep alias-reassignment failures separate from
  generic unsupported forwarded-owner shapes. Alias reassignment remains rejected, since the helper no longer preserves
  the simple single-owner forwarding proof required for computed iterable handoff.
- Computed `DynamicArray<T>` forwarded-owner proof diagnostics now keep owner-read failures separate from generic
  unsupported forwarded-owner shapes. Owner reads remain rejected unless a later proof can show the read is
  non-consuming and preserves single-owner handoff.
- Computed `DynamicArray<T>` forwarded-owner proof diagnostics now keep multiple-result helper bodies separate from
  generic unsupported forwarded-owner shapes. These helpers remain rejected until the proof model can identify one
  deterministic forwarding result for every branch.
- Computed `DynamicArray<T>` forwarded-owner proof diagnostics now keep forwarded argument-shape failures separate from
  generic unsupported forwarded-owner shapes. Missing forwarded arguments, non-name forwarded arguments, and names that
  do not resolve to caller parameters remain rejected.
- Computed `DynamicArray<T>` forwarded-owner proof diagnostics now keep forwarded callee-shape failures separate from
  generic unsupported forwarded-owner shapes. Calls through unknown helpers or helpers with incompatible source return
  types remain rejected.
- Computed `DynamicArray<T>` forwarded-owner proof diagnostics now treat unsupported forwarded-owner shape as a final
  report fallback. Current rejected forwarding fixtures use narrower depth, alias, owner-read, multiple-result,
  argument-shape, or callee-shape reasons.
- Computed `DynamicArray<T>` forwarded-owner proof now accepts read-only marker bindings between an owner/alias binding
  and the final forwarded result. The accepted marker expression shape is limited to name, literal, member/index,
  cast, unary, binary, and ternary expressions; calls, alias reads, alias reassignment, multiple result candidates, and
  unsupported argument or callee shapes still reject forwarding.
- Computed `DynamicArray<T>` forwarded-owner proof now accepts deterministic multi-result helper blocks when every
  result candidate resolves to the same forwarded owner parameter through either the owner name, a local owner alias,
  or a forwarded helper call. Ambiguous result expressions and mixed-owner branches remain rejected.
- Computed `DynamicArray<T>` forwarded-owner proof now applies the same deterministic multi-result rule to returned
  aggregate and choice projections. The projected descriptor owner must still resolve through the existing descriptor
  cleanup plan before the handoff is accepted.
- Computed `DynamicArray<T>` forwarded-owner proof now accepts helper bodies that forward a safe aggregate projection
  argument, such as forwarding `box.values` through a `DynamicArray<T>` helper, when substituting the caller argument
  yields a projected descriptor owner with existing cleanup-plan metadata.
- Computed `DynamicArray<T>` forwarded-owner rejection classification now uses a shared internal helper for direct call
  and projected helper-call paths. The priority order of depth, alias, multiple-result, argument, callee, owner-read,
  and unsupported-shape reasons is unchanged.
- Computed `DynamicArray<T>` direct-call projected forwarding now routes through a named internal collector. The
  accepted projected-argument behavior is unchanged, but the proof path is isolated for the next narrow promotion.
- Computed `DynamicArray<T>` direct-call projected-argument forwarding now has production-path fixture coverage. The
  fixture forwards `box.values` through a helper returning `DynamicArray<T>` and verifies LLVM emission, object
  emission, executable build, and runtime execution.
- Computed `DynamicArray<T>` forwarded runtime-indexed aggregate helper cleanup now has pipeline readiness coverage.
  The pipeline smoke pins production gate readiness, production mutation permission, production emission enablement,
  and the runtime-indexed cleanup owner for the existing forwarded helper fixture.
- Computed `DynamicArray<T>` forwarded returned aggregate-field helper cleanup now has pipeline readiness coverage.
  The pipeline smoke pins production gate readiness, production mutation permission, production emission enablement,
  and the projected cleanup owner for the existing forwarded helper fixture.
- Computed `DynamicArray<T>` forwarded returned nested aggregate-field helper cleanup now has pipeline readiness
  coverage. The pipeline smoke pins production gate readiness, production mutation permission, production emission
  enablement, and the nested projected cleanup owner for the existing forwarded helper fixture.
- Computed `DynamicArray<T>` forwarded returned aggregate-field helper cleanup now also covers helper bodies with
  read-only marker statements. The pipeline smoke pins the same production readiness contract for direct and nested
  projected cleanup owners.
- Computed `DynamicArray<T>` forwarded returned aggregate-field final-if cleanup now has pipeline readiness coverage
  for direct and nested projected cleanup owners.
- Computed `DynamicArray<T>` forwarded returned aggregate-field final-switch cleanup now has pipeline readiness
  coverage for direct and nested projected cleanup owners.
- Computed `DynamicArray<T>` mixed direct/helper-forwarded returned aggregate-field cleanup now has pipeline readiness
  coverage for direct and nested projected cleanup owners.
- Computed `DynamicArray<T>` mixed direct/helper-forwarded returned aggregate-field final-if cleanup now has pipeline
  readiness coverage for switch-origin and branch-origin direct/nested projected cleanup owners.
- Computed `DynamicArray<T>` mixed direct/helper-forwarded returned aggregate-field final-switch cleanup now has
  pipeline readiness coverage for switch-origin and branch-origin direct/nested projected cleanup owners.
- Computed `DynamicArray<T>` forwarded returned nested aggregate-field sibling cleanup now has pipeline readiness
  coverage for plain, final-control, mixed-forwarded, and after-primary sibling cleanup fixtures.
- Computed `DynamicArray<T>` forwarded returned nested aggregate-field sibling cleanup now has production mutation
  coverage for the plain sibling fixture. The smoke verifies mutation execution, LLVM verification, owned payload
  cleanup, descriptor deallocation, source-loop replacement, and object emission.
- Computed `DynamicArray<T>` forwarded returned nested aggregate-field sibling cleanup now has production mutation
  coverage for the final-switch sibling fixture using the same projected owner and mutation verification contract.
- Computed `DynamicArray<T>` mixed direct/helper-forwarded returned nested aggregate-field sibling cleanup now has
  production mutation coverage for the final-if sibling fixture using the same projected owner and mutation
  verification contract.
- Computed `DynamicArray<T>` forwarded returned nested aggregate-field after-primary sibling cleanup now has
  production mutation coverage for the plain after-primary fixture using the same projected owner and mutation
  verification contract.
- Computed `DynamicArray<T>` forwarded returned nested aggregate-field after-primary sibling cleanup now has
  production mutation coverage for the final-switch after-primary fixture using the same projected owner and mutation
  verification contract.
- Computed `DynamicArray<T>` mixed direct/helper-forwarded returned nested aggregate-field after-primary sibling cleanup
  now has production mutation coverage for the final-if after-primary fixture using the same projected owner and
  mutation verification contract.
- Computed `DynamicArray<T>` returned nested aggregate-field after-primary sibling cleanup now has production mutation
  coverage for the plain non-forwarded after-primary fixture using the same projected owner and mutation verification
  contract.
- Computed `DynamicArray<T>` returned nested aggregate-field after-primary sibling cleanup now has production mutation
  coverage for the final-switch non-forwarded after-primary fixture using the same projected owner and mutation
  verification contract.
- Computed `DynamicArray<T>` returned nested aggregate-field after-primary sibling cleanup now has production mutation
  coverage for the branch final-if non-forwarded after-primary fixture using the same projected owner and mutation
  verification contract.
- Computed `DynamicArray<T>` forwarded runtime-indexed aggregate helper cleanup now has production mutation coverage
  for the static-indexed aggregate helper fixture using the LLVM-safe projected owner spelling and mutation
  verification contract.
- Computed `DynamicArray<T>` forwarded returned aggregate-field helper cleanup now has production mutation coverage
  for the base direct and nested helper fixtures using the existing projected owner mutation verification contract.
- Computed `DynamicArray<T>` forwarded returned aggregate-field final-control cleanup now has production mutation
  coverage for the direct and nested final-if/final-switch fixtures using the projected owner mutation verification
  contract.
- Computed `DynamicArray<T>` mixed direct/helper-forwarded returned aggregate-field final-control cleanup now has
  production mutation coverage for switch-origin and branch-origin direct/nested final-if/final-switch fixtures using
  the projected owner mutation verification contract.

## Follow-up work

- Extend production `DynamicArray<T>` lowered signatures to owned element types only after semantic ownership/drop
  analysis proves unique ownership, initialized length, capacity bounds, and deterministic cleanup.
- Extend `for ... in` lowering beyond proven local, bound-parameter, forwarded-parameter, returned aggregate-field,
  choice-payload, and static-indexed aggregate same-owner `DynamicArray<T>` sequences only after ownership, cleanup,
  and descriptor-storage rules for broader computed owned iterables are proven.
- Keep production behavior checks on ordinary `run`, `--emit-llvm`, `--emit-object`, `--build`, object, and host-link
  paths. Keep compact typed promotion and execution-summary audit coverage in pipeline smoke tests rather than driver
  test-only commands.
- Resume lowering work by selecting the next narrow `DynamicArray<T>` shape that remains blocked or diagnostic-only,
  while keeping future production fixture families isolated by mode.
- Extend returned aggregate sibling cleanup beyond finite record-field, fixed-array, `Maybe`, and `Choice` descriptor
  sets only after a broader dynamic descriptor-discovery model is proven.
- Continue migrating returned aggregate sibling cleanup emission toward smaller call-site orchestration while
  preserving distinct selected-descriptor, Maybe-owner, and Choice-owner cleanup rules.
- 2026-10-15 Direct distinct-owner scalar `DynamicArray<T>` ternaries now materialize a compiler-generated selected
  descriptor owner before computed-loop lowering. Each branch transfers and zeroes the selected source descriptor,
  deallocates and zeroes the unselected descriptor, and joins with both source bindings consumed. This remains limited
  to direct name arms; broader computed shapes stay blocked.
- 2026-10-16 Direct distinct-owner `DynamicArray<T>` ternaries with owned elements now use the established semantic
  element-cleanup authorization. Each branch walks and cleans the unselected descriptor's initialized elements before
  deallocation, joins from the cleanup-loop exit, and leaves selected-element cleanup to the existing post-iteration
  computed-array path. This supersedes the 2026-08-25 branch-returned and switch-returned owner-mismatch fixture
  boundaries; those fixtures are now positive distinct-owner run coverage.
- 2026-10-16 Distinct-owner owned-element ternary iteration now accepts finite record-field projections such as
  `flag ? left.values : right.values`. Both projected descriptor pointers must be available and distinct. The selected
  field is zeroed after transfer, the unselected field receives element cleanup and deallocation, and the synthesized
  owner retains automatic post-iteration cleanup. Static-indexed and runtime-indexed distinct-owner projections remain
  rejected.
- 2026-10-16 Nested member-only distinct-owner projections such as
  `flag ? left.inner.values : right.inner.values` now have production verification. Both source projections become
  consumed after the ternary, independent of the selected branch; dedicated negative fixtures reject later reads of
  either projection. Nested computed arms and indexed projections remain outside this path.
- 2026-10-16 Distinct-owner ternary iteration now accepts finite static-indexed aggregate projections, including
  nested fixed-array paths. The proof rejects any arm containing a runtime index, while the emitter still requires two
  concrete, distinct descriptor pointers. Direct and nested fixtures exercise both branch outcomes, unselected payload
  cleanup, descriptor zeroing, PHI selection, object emission, and executable linking.
- 2026-10-16 Static-indexed distinct-owner ternary transfer now has explicit post-transfer safety coverage for both
  candidate projections in direct and nested fixed-array paths. Every production mode rejects a later owned read with
  the canonical projected use-after-move owner.
- 2026-10-16 Runtime-indexed distinct-owner ternary iteration now accepts matching fixed-array projection paths rooted
  in two different named aggregates of the same type when every runtime index is the same name-only expression. The
  emitter resolves both descriptors inside the selected branch with bounds checks, finalizes both source descriptors,
  and preserves automatic owned-element cleanup. Different index identities and same-root paths remain rejected.
- 2026-10-16 Matching runtime-indexed distinct-root selection now has nested fixed-array production coverage and
  explicit post-transfer safety coverage for both candidate owners at direct and nested paths. Every production mode
  rejects later owned reads with the canonical symbolic runtime-index owner.
- 2026-10-16 Runtime-indexed distinct-root selection now has direct and nested bounds-failure coverage for both
  ternary outcomes. LLVM emission retains fixed-array guards and trap blocks, object and executable production
  succeed, and runtime execution terminates before projecting an out-of-range selected descriptor.
- 2026-10-16 Runtime-indexed distinct-root selection now accepts matching pure computed indexes formed from names,
  scalar literals, casts, and recursively pure unary or binary expressions. Each unique index is lowered once in the
  selected ternary branch and reused for both candidate projections; calls, projections, ternaries, concurrency
  expressions, and `await` remain rejected.
- 2026-10-17 Nested matching pure computed indexes now fill the shared SSA cache lazily during the first aggregate
  projection. This preserves outer bounds-check ordering before inner index evaluation, reuses each row and column
  value for the second root, and keeps mismatched nested expressions rejected.
- 2026-10-17 Reusable runtime-index proofs now require integer-producing expressions. Names and cast targets must
  resolve to integer types, arithmetic and bitwise operators recurse through integer operands, and Boolean names,
  comparisons, calls, projections, ternaries, concurrency expressions, and `await` remain excluded. Volatile
  intrinsics remain excluded through the call boundary.
- 2026-10-17 Reusable runtime-index proofs now accept ternaries with pure Boolean conditions and integer-producing
  result arms. The selected integer is lowered once per reachable outer-selection branch and reused for both aggregate
  roots. Non-Boolean conditions and non-integer result arms remain rejected.
- 2026-10-17 Reusable runtime-index proofs now retain concrete LLVM integer width and signedness. Binary operands,
  comparison operands, and ternary result arms must have matching concrete types; unsuffixed integer literals remain
  contextual and adopt the compatible concrete operand type.
- 2026-10-17 Reusable runtime-index proofs now accept integer record fields reached through member-only paths rooted
  in named bindings. Nested fields retain their concrete integer width and signedness, and each selected branch loads
  one shared index for both aggregate roots. Call-rooted, indexed-rooted, null-safe, and non-integer projections remain
  excluded.
- 2026-10-17 Reusable runtime-index cast proofs now recursively require an integer-producing operand as well as an
  integer target. Nested integer member fields can therefore be widened or narrowed before reuse, while Boolean and
  other non-integer operands remain excluded. General expression lowering now emits the required `zext`, `sext`, or
  `trunc` instruction for non-literal integer width conversions.
- 2026-10-17 Reusable runtime-index proofs now accept integer member fields reached through finite fixed-array paths
  rooted in named bindings. Array path steps require decimal integer literals, optionally cast to known integer types.
  Runtime-indexed, call-rooted, null-safe, and non-integer leaf projections remain excluded.
- 2026-10-17 Reusable runtime-index proofs now accept integer fixed-array elements as direct leaves on the same finite
  named paths. Direct and nested static element projections retain their concrete integer type; dynamic path indexes
  and non-integer element arrays remain excluded.
- 2026-10-18 Reusable runtime-index proofs now accept integer fixed-array elements and member fields reached through
  runtime-indexed named paths when each path index passes the existing typed purity proof. Production lowering emits
  one inner bounds guard and scalar projection per reachable selection branch. Calls, Boolean indexes, call-rooted
  paths, null-safe paths, and non-integer leaves remain excluded.
- 2026-10-18 Nested runtime-indexed integer source paths now have production verification. A composed
  `matrix[row][column]` leaf emits one row guard before one column guard in each reachable selection branch, projects
  the scalar once in that branch, and reuses the resulting outer aggregate index across both candidate roots.
- 2026-10-18 Runtime-indexed record-member source paths now have production verification. A composed
  `groups[group_slot].selected` leaf emits one group bounds guard before the record-member projection in each reachable
  selection branch, then reuses the resulting outer aggregate index across both candidate roots.
- 2026-10-18 Runtime-indexed integer source paths now have bounds-failure production coverage for both ternary
  outcomes. A deepest-path `matrix[row][column]` failure traps at the source projection before lowering reaches the
  outer bucket-owner index guard; object emission and executable construction remain valid for the trapping programs.
- 2026-10-18 Dependent runtime-indexed integer source paths now have production verification. For
  `matrix[indices[slot] as UInt64][column]`, each selected branch emits the slot guard and scalar load before the cast,
  derived row guard and projection, and column guard and projection; every stage is evaluated once before the outer
  owner index.
- 2026-10-18 Dependent runtime-indexed integer source paths now have derived-row bounds-failure coverage for both
  ternary outcomes. An invalid `indices[slot]` value traps at the matrix row guard after the slot load and cast, before
  column evaluation or outer owner projection; object emission and executable construction remain valid.
- 2026-10-18 Dependent runtime-indexed integer source paths now have source-slot bounds-failure coverage for both
  ternary outcomes. An invalid `slot` traps before the `indices` element projection, load, cast, derived row, column,
  or outer owner paths, completing slot, row, and column failure coverage for the dependent source chain.
- 2026-10-18 Dependent runtime-indexed record-member source paths now have semantic and production verification.
  `groups[indices[slot] as UInt64].selected` preserves slot access, dependent group guarding, member projection, and
  scalar widening exactly once per selected branch before outer owner indexing.
- 2026-10-18 Dependent runtime-indexed record-member source paths now have group bounds-failure coverage for both
  ternary outcomes. An invalid derived group index traps after slot projection, load, and widening, before member
  projection or outer owner indexing; object emission and executable construction remain valid.
- 2026-10-19 Reusable runtime-index ternary conditions now accept pure Boolean member and index paths rooted in named
  bindings. Production coverage for `flags[condition_slot]` verifies one ordered bounds guard, Boolean projection and
  load, index-selection PHI, and outer owner guard per selected branch. Call-rooted and null-safe paths remain excluded.
- 2026-10-19 Boolean aggregate-path ternary conditions now have condition-slot bounds-failure coverage for both outer
  branch outcomes. An invalid `condition_slot` traps before the Boolean projection and load, index-selection PHI, or
  outer owner index, while LLVM, object, and executable production remain valid.
- 2026-10-19 Boolean record-member conditions reached through runtime-indexed named paths now have semantic and
  production coverage. `groups[group_slot].enabled` emits one ordered group guard, array projection, member projection,
  Boolean load, index-selection PHI, and outer owner guard per selected branch.
- 2026-10-19 Boolean runtime-indexed record-member conditions now have group-slot bounds-failure coverage for both
  outer branch outcomes. Invalid slots trap before array or member projection, Boolean load, index-selection PHI, or
  outer owner indexing while LLVM, object, and executable production remain valid.
- 2026-10-19 Dependent Boolean record-member conditions now have semantic and production coverage. For
  `groups[indices[slot] as UInt64].enabled`, each selected branch emits the slot guard and source load before widening,
  the derived group guard, Boolean member load, index-selection PHI, and outer owner guard.
- 2026-10-19 Dependent Boolean record-member conditions now have derived-group bounds-failure coverage for both outer
  branch outcomes. Invalid stored group indexes trap after slot projection, load, and widening but before Boolean
  member projection, index selection, or outer owner indexing; object and executable production remain valid.
- 2026-10-19 Dependent Boolean record-member conditions now have source-slot bounds-failure coverage for both outer
  branch outcomes. Invalid slots trap before the `indices` projection, load, widening, derived group access, Boolean
  member access, index selection, or outer owner indexing, completing the dependent condition failure matrix.
- 2026-10-20 Unary `not` composition around Boolean runtime-indexed record-member conditions now has semantic and
  production coverage. Each selected branch guards and loads `groups[group_slot].enabled`, inverts the loaded `i1`,
  then performs index selection and the outer owner guard exactly once.
- 2026-10-20 Boolean `and` and `or` now lower through short-circuit control flow and an `i1` merge PHI instead of
  eager LLVM Boolean instructions. Production coverage for `gate and groups[group_slot].enabled` proves an invalid
  group slot remains unreachable when `gate` is false on either outer owner branch. RHS ownership transfers must
  match the skipped path; path-dependent transfers are rejected.
- 2026-10-20 Runtime-indexed member-path `or` now has production short-circuit coverage. A true left operand skips an
  invalid `groups[group_slot].enabled` access on both outer owner branches, while false-left calls verify ordered RHS
  bounds checks, member loads, true-value merge PHIs, index selection, and outer owner guards.
- 2026-10-20 Nested `gate or (fallback and groups[group_slot].enabled)` conditions now have semantic and production
  coverage. Outer true paths skip the complete nested RHS, inner false paths skip the indexed member access, and
  evaluated paths preserve inner-to-outer merge PHI predecessors before index selection and outer owner guarding.
- 2026-10-20 Symmetric `gate and (fallback or groups[group_slot].enabled)` conditions now have semantic and production
  coverage. Outer false paths skip the complete nested RHS, inner true paths skip the indexed member access, and
  evaluated paths preserve reversed PHI constants and inner-to-outer predecessors before owner selection.
- 2026-10-20 Left-nested `(gate and fallback) or groups[group_slot].enabled` conditions now have semantic and
  production coverage. The outer `or` branches from the inner `and` result and uses the inner merge block as its
  skipped-path PHI predecessor; true composite values suppress invalid indexed member access on both owner branches.
- 2026-10-20 Left-nested `(gate or fallback) and groups[group_slot].enabled` conditions now have symmetric semantic
  and production coverage. The outer `and` branches from the inner `or` result and uses the inner merge block as its
  false-path PHI predecessor; false composite values suppress invalid indexed member access on both owner branches.
- 2026-10-20 Boolean `and` conditions with two distinct runtime-indexed member paths now have semantic and production
  coverage. Each owner branch evaluates the first guard and load once, conditionally evaluates the second once, and
  skips an invalid second index when the first member is false before index selection and outer owner guarding.
- 2026-10-20 Boolean `or` conditions with two distinct runtime-indexed member paths now have symmetric semantic and
  production coverage. Each owner branch evaluates the first guard and load once, conditionally evaluates the second
  once, and skips an invalid second index when the first member is true before index selection and owner guarding.
- 2026-10-20 Nested `first or (second and third)` conditions with three distinct runtime-indexed member paths now have
  semantic and production coverage. Outer true paths skip both nested accesses, inner false paths skip the third
  access, and each owner branch preserves the inner-to-outer PHI relationship before index selection and guarding.
- 2026-10-20 Symmetric `first and (second or third)` conditions with three distinct runtime-indexed member paths now
  have semantic and production coverage. Outer false paths skip both nested accesses, inner true paths skip the third
  access, and each owner branch preserves reversed inner-to-outer PHIs before index selection and guarding.
- 2026-10-20 Left-nested `(first and second) or third` conditions with three distinct runtime-indexed member paths now
  have semantic and production coverage. Inner false paths skip the second access, true inner results skip the third
  access, and each owner branch uses the inner merge as the outer true-value PHI predecessor before owner selection.
- 2026-10-20 Symmetric left-nested `(first or second) and third` conditions with three distinct runtime-indexed member
  paths now have semantic and production coverage. Inner true paths skip the second access, false inner results skip
  the third access, and each owner branch uses the inner merge as the outer false-value PHI predecessor.
- 2026-10-20 Balanced `(first and second) or (third and fourth)` conditions with four distinct runtime-indexed member
  paths now have semantic and production coverage. Each owner branch preserves both inner short-circuit merges before
  the outer PHI, and skipped invalid paths remain unreachable.
- 2026-10-20 Symmetric balanced `(first or second) and (third or fourth)` conditions with four distinct runtime-indexed
  member paths now have semantic and production coverage. Each owner branch preserves both inner true-value merges
  before the outer false-value PHI, and skipped invalid paths remain unreachable.
- 2026-10-20 Short-circuit `and` conditions now compose with dependent runtime-indexed Boolean member paths. A false
  gate suppresses the complete source-slot and derived-group access chain, while true paths preserve ordered guards,
  loads, widening, and false-value PHI merging on both owner branches.
- 2026-10-20 Short-circuit `or` conditions now compose symmetrically with dependent runtime-indexed Boolean member
  paths. A true gate suppresses the complete source-slot and derived-group access chain, while false paths preserve
  ordered guards, loads, widening, and true-value PHI merging on both owner branches.
- 2026-10-21 Short-circuit `and` conditions now support two distinct dependent runtime-indexed Boolean member paths.
  A false first member suppresses the second source chain, while evaluated paths preserve both ordered dependent
  chains and false-value PHI merging on both owner branches.
- 2026-10-21 Short-circuit `or` conditions now symmetrically support two distinct dependent runtime-indexed Boolean
  member paths. A true first member suppresses the second source chain, while evaluated paths preserve both ordered
  dependent chains and true-value PHI merging on both owner branches.
- 2026-10-21 Nested `first or (second and third)` conditions now support three distinct dependent runtime-indexed
  Boolean member paths. Outer true paths suppress both later source chains, inner false paths suppress the third
  source chain, and both owner branches preserve inner-to-outer PHI ordering.
- 2026-10-21 Symmetric `first and (second or third)` conditions now support three distinct dependent runtime-indexed
  Boolean member paths. Outer false paths suppress both later source chains, inner true paths suppress the third
  source chain, and both owner branches preserve reversed inner-to-outer PHI ordering.
- 2026-10-21 Left-nested `(first and second) or third` conditions now support three distinct dependent runtime-indexed
  Boolean member paths. False first members suppress the second source chain, true inner results suppress the third
  source chain, and both owner branches use the inner merge as the outer true-value PHI predecessor.
- 2026-10-21 Symmetric left-nested `(first or second) and third` conditions now support three distinct dependent
  runtime-indexed Boolean member paths. True first members suppress the second source chain, false inner results
  suppress the third source chain, and both owners use the inner merge as the outer false-value PHI predecessor.
- 2026-10-21 Balanced `(first and second) or (third and fourth)` conditions now support four distinct dependent
  runtime-indexed Boolean member paths. Both owners preserve sibling inner false-value PHIs before the outer
  true-value PHI, while short-circuit paths suppress invalid second, third, and fourth source slots.
- 2026-10-22 Symmetric balanced `(first or second) and (third or fourth)` conditions now support four distinct
  dependent runtime-indexed Boolean member paths. Both owners preserve sibling inner true-value PHIs before the
  outer false-value PHI, while short-circuit paths suppress invalid second, third, and fourth source slots.
- 2026-10-22 Distinct-owner runtime indexes now accept scalar integer fields projected from exact record constructor
  temporaries when every constructor operand is a reusable integer expression. Production coverage pins temporary
  spill, field projection, load, bounds checks, owner selection, cleanup, and artifacts; ordinary calls remain rejected.
- 2026-10-22 Distinct-owner runtime indexes now accept member-only paths through nested exact record constructor
  temporaries when every scalar leaf is a reusable integer expression. Both owner branches preserve outer spill,
  nested projection, scalar load, bounds checks, selection, and cleanup; hidden calls and temporary indexes stay rejected.
- 2026-10-22 Distinct-owner runtime indexes now accept member-only paths through inferred generic record constructor
  temporaries when a unique concrete layout exists and every scalar leaf is reusable. Member emission preserves the
  inferred source type through nested SSA extraction; hidden calls and ambiguous layouts remain rejected.
- 2026-10-22 Generic layout discovery now resolves constructor arguments from typed function-local names in statement
  order. Runtime-indexed `for` iterables no longer need an unrelated concrete generic signature to register nested
  constructor layouts; block-local type evidence remains scoped to its block.
- 2026-10-23 Generic layout discovery now infers unannotated local aliases from exact record member projections and
  indexed `Array`, `DynamicArray`, or view elements. Generic record fields substitute concrete type arguments before
  the alias enters the statement-ordered binding environment.
- 2026-10-23 Generic layout discovery now follows unannotated aliases returned by direct source functions. Fixed
  functions require exact source argument types; generic functions reuse the canonical call resolver to substitute
  concrete return types before later constructor discovery.
- 2026-10-23 Generic layout discovery now follows unannotated ternary aliases when both result branches resolve to
  the same exact source type. Incompatible or unresolved branches remain excluded from layout evidence.
- 2026-10-23 Generic layout discovery now follows unannotated aliases returned by uniquely matched source methods.
  Receiver patterns and explicit arguments use exact source-type unification; generic substitutions must be complete.
- 2026-10-23 Generic function specialization discovery now follows unannotated ordinary method-call aliases after
  unique exact receiver, arity, and argument matching. Production coverage carries the method result through a
  ternary and `identity<UInt64>` into nested generic runtime-index construction, linking, and execution.
- 2026-10-23 Unannotated generic method and generic-receiver calls now infer one source-compatible specialization
  without a prior expected LLVM return type. Production coverage chains both forms through generic construction,
  ternary selection, `identity<UInt64>`, runtime-index cleanup, object generation, linking, and execution.
- 2026-10-23 Generic function and method specialization discovery now maintains statement-ordered inferred aliases
  inside copied nested-control environments. Production coverage resolves a generic method result, a constructed
  generic receiver, a receiver-generic method, a generic function, and nested generic records within one `if` arm.
- 2026-10-24 Scoped generic discovery now seeds `for` bindings from fixed-array, dynamic-array, and view element
  source types, and seeds choice-case payload bindings from variant declarations. Production coverage emits and runs
  loop-local generic methods, a generic function, nested generic records, and a switch-payload generic chain.
- 2026-10-24 Generic layout discovery now seeds loop-local bindings from fixed-array, dynamic-array, and view element
  types. Loop and switch production fixtures infer generic method results without explicit result annotations before
  constructing nested generic records, emitting LLVM IR, linking, and running successfully.
- 2026-10-24 Annotation-free loop-local generic chains now have separate `DynamicArray<UInt64>` and `View<UInt32>`
  production fixtures. Dynamic-array coverage executes two iterations; view coverage emits and links the complete
  function body pending a source-level view construction or conversion path.
- 2026-10-24 Computed dynamic-sequence loops now carry exact element types through ordinary function and method
  returns during generic specialization discovery. Direct forwarding calls over `DynamicArray<T>` also use the
  existing parameter-forwarding proof as a single-owner cleanup plan instead of requiring a ternary wrapper.
- 2026-10-24 Generic function source-type inference now selects one concrete specialization from call argument source
  types without requiring an expected LLVM result type. Unannotated calls can therefore dispatch one generic source
  name to multiple concrete return types while duplicate source-compatible candidates remain ambiguous.
- 2026-10-24 Unannotated local bindings now diagnose multiple source-compatible generic specializations before LLVM
  contextual fallback. An enclosing function return type cannot silently select one candidate; explicit local type
  annotations retain contextual specialization selection.
- 2026-10-24 Source-compatible generic ambiguity checks now cover both immutable and mutable local initializers and
  both free-function and method calls. All unannotated local calls reject multiple candidates before LLVM contextual
  fallback, while explicit annotations retain contextual selection.
- 2026-10-24 Unannotated local ambiguity detection now walks complete initializer expression trees in deterministic
  child order. Ambiguous generic calls nested in receivers, call arguments, operands, indexes, or ternary arms are
  diagnosed before outer-expression LLVM contextual fallback.
- 2026-10-24 Expected-type-independent generic ambiguity checks now run before `for` iterable classification in unit,
  value-prefix, and nested-while lowering paths. Direct or nested ambiguous generic calls report their concrete
  specialization symbols instead of falling through to a fixed-array iterable diagnostic.
- 2026-10-24 Standalone call statements now reject source-compatible generic ambiguity before inferring a discarded
  result type. Free-function, nested-argument, and method-call ambiguities report their concrete specialization symbols
  instead of selecting a candidate through incidental result inference.
- 2026-10-24 Switch subjects now reject source-compatible generic ambiguity before subject-type inference in final,
  unit, non-void-prefix, and nested-while paths. The inference-context audit retains destination and Boolean context for
  assignments, returns, and conditions; source-independent locals, iterables, discarded calls, and subjects are guarded.
- 2026-10-25 Generic specialization discovery intentionally retains candidates from source-independent expressions so
  lowering can distinguish one valid specialization from ambiguity. Source declarations prohibit duplicate callable
  names, and discovery deduplicates repeated concrete symbols; provisional collection and pruning are not required.
- 2026-10-25 Generic method discovery now has explicit canonical-symbol coverage parallel to generic functions.
  Repeated binding and discarded calls on the same concrete generic receiver retain one method specialization rather
  than duplicating candidate evidence.
- 2026-10-25 One source module now production-verifies `Box<UInt32>.value_copy` and
  `Box<UInt64>.value_copy` together. Each concrete receiver selects one canonical method symbol through LLVM emission,
  object generation, linking, compiler build, and execution.
- 2026-10-25 A fixed `UInt32` receiver now production-verifies `select<UInt32>` and `select<UInt64>` in one module.
  Method-level substitutions produce distinct return and parameter types, canonical symbols, typed calls, artifacts,
  and successful execution.
- 2026-10-25 Combined receiver-level and method-level substitutions now have crossed same-module production coverage.
  `Box<UInt32>.choose<UInt64>` and `Box<UInt64>.choose<UInt32>` preserve method-then-receiver symbol ordering,
  concrete signatures, typed calls, artifacts, and runtime results.
- 2026-10-25 Generic call validation now checks each inferred concrete type argument against its declared `where`
  requirements before specialization reaches lowering. Function and method constraints use matching `implements`
  declarations, including generic receiver patterns; failed argument unification suppresses secondary constraint errors.
- 2026-10-25 Non-marker `implements` declarations now resolve a known interface and conform to its complete method
  contract before they can satisfy generic constraints. Validation substitutes interface arguments, alpha-maps method
  generics, and compares receiver roles, parameter and return types, and normalized `where` requirements. Missing,
  extra, and incompatible methods are rejected; malformed method declarations retain their root duplicate diagnostic.
- 2026-10-25 Interface parsing now honors the existing optional interface body grammar. Bodyless marker and generic
  interfaces retain visibility and generic metadata, terminate at the declaration newline, and leave the next
  top-level declaration untouched. Declared `Transferable` and `Shareable` markers participate in constraint analysis.
- 2026-10-25 Constrained generic calls now have production driver coverage at the semantic-to-lowering boundary. A
  conforming `Ordered for Value` implementation emits and executes `identity__Value`; missing and signature-incompatible
  implementations report semantic diagnostics without emitting LLVM definitions.
- 2026-10-25 Parameterized constraints now have production driver coverage through generic implementation
  substitution. `Contains<T> for Box<T>` admits and executes `preserve<Box<UInt32>, UInt32>`; an interface-argument
  mismatch and a nonconforming generic method return both stop before LLVM definitions are emitted.
- 2026-10-25 Method-level `where` constraints now have production driver coverage. A conforming `Ordered for Value`
  implementation admits and executes `UInt32.choose<Value>` with its concrete record signature; omitting the
  implementation reports the generic-method constraint diagnostic before LLVM definitions are emitted.
- 2026-10-26 Conjunctive `where` requirements now have production driver coverage. A value implementing both `Ordered`
  and `Identified` emits and executes `retain<Value>`; a value implementing only `Ordered` reports only the unmet
  `Identified` requirement and emits no LLVM definitions.
- 2026-10-26 Independent constraints on multiple generic parameters now have production driver coverage.
  `Left: Ordered` and `Right: Identified` emit and execute `select_left<Left, Right>`; omitting only the `Right`
  implementation reports only the failed `B: Identified` requirement before LLVM emission.
- 2026-10-26 Generic interface methods with method-local constraints now have production driver coverage.
  `Mapper<UInt32> for Box<UInt32>` alpha-renames interface parameter `U` to implementation parameter `V`, emits and
  executes `Box<UInt32>.map<Value>`, and rejects a `Value` without `Ordered` before LLVM emission.
- 2026-10-26 Constrained interface methods on generic implementation receivers now have production driver coverage.
  One `Mapper<T> for Box<T>` declaration emits and executes `map<Value>` for both `Box<UInt32>` and `Box<UInt64>`,
  preserving method-then-receiver specialization order; an unmet `V: Ordered` requirement stops before LLVM emission.
- 2026-10-26 Method constraints that reference a generic receiver parameter now have production driver coverage.
  `Holder<UInt32>.map<Box<UInt32>>` resolves `V: Contains<T>` to `Box<UInt32>: Contains<UInt32>` and executes;
  `Box<UInt64>` reports the concrete `Contains<UInt32>` mismatch before LLVM emission.
- 2026-10-26 Generic implementation conformance now has production coverage for receiver-dependent method constraints.
  An implementation that replaces interface-required `V: Contains<T>` with `V: Contains<UInt64>` is rejected at its
  declaration before LLVM emission, even when no source call reaches the method.
- 2026-10-26 Unannotated constrained interface-method results now have production driver coverage.
  `Holder<UInt32>.map<Box<UInt32>>` infers a `Box<UInt32>` local that drives constrained
  `preserve<Box<UInt32>, UInt32>`, field projection, LLVM emission, linking, and execution.
- 2026-10-26 `where` requirement declarations now resolve before callable analysis and lowering.
  Requirements must name a declared interface with exact generic arity; compiler-known zero-arity `Transferable` and
  `Shareable` remain valid without local declarations. Unknown interface-method requirements stop before LLVM emission.
- 2026-10-26 Every `where` constraint subject must now name a generic parameter in its declaration scope. Interface
  methods include enclosing interface parameters; implementation and extension methods include receiver-pattern
  parameters. Undeclared subjects are rejected before LLVM emission.
- 2026-10-26 Generic arguments nested in `where` requirements now resolve recursively before callable analysis.
  Scoped generics, receiver `This`, built-in and source-declared types, imported bindings, and type-level integer
  arguments are accepted; unknown nested type arguments stop before LLVM emission.
- 2026-10-26 Nested `where` requirement types now enforce declared or built-in generic arity. Scalars, aliases,
  generic parameters, receiver `This`, and integer arguments are zero-arity; malformed nested types stop before LLVM
  emission. Imported type arity remains deferred until import metadata is available.
- 2026-10-26 Nested `where` requirement arguments now enforce built-in argument roles. `Array<T, N>` requires a type
  for `T` and an integer literal for `N`; integer literals in ordinary generic type slots and nonliteral array sizes
  stop before LLVM emission.
- 2026-10-27 Method-local generic parameters may not shadow generic names from an enclosing interface or receiver
  pattern. Interface, implementation, and extension declarations report the method parameter line before ambiguous
  substitutions can reach constraint analysis or lowering.
- 2026-10-27 Callable parameter and return types now receive declaration-time constructor validation. Functions,
  interface methods, implementation methods, extension methods, and foreign callables enforce known built-in and
  source-declared arity plus `Array<T, N>` argument roles. Source and imported bindings take precedence over built-in
  spellings. Unresolved and imported nominal arity remains deferred until module metadata is available.
- 2026-10-27 Record fields and choice payloads now use the same declaration-time type-constructor validation as
  callable signatures. Aggregate generic parameters remain in scope for recursive validation, and malformed arity or
  `Array<T, N>` argument roles stop before aggregate metadata reaches lowering.
- 2026-10-27 Type-alias targets and top-level constant annotations now use declaration-time type-constructor
  validation before constant binding and initializer analysis. Known arity and `Array<T, N>` roles are checked without
  changing deferred handling for unresolved or imported nominal metadata.
- 2026-10-27 Explicit local `let` and `var` annotations now use the same recursive type-constructor validation before
  initializer analysis. Function and method generic parameters plus generic receiver placeholders remain in scope, and
  nested control-flow bindings receive validation through normal statement traversal.
- 2026-10-27 Implementation interface arguments and implementation or extension receiver types now use recursive
  declaration-time type-constructor validation. Generic receiver placeholders remain in scope, invalid implementation
  heads stop before interface conformance, and extension syntax retains its declaration line for precise diagnostics.
- 2026-10-27 Cast target types now use the same recursive type-constructor validation during expression analysis.
  Callable and receiver generic parameters remain in scope, `This` retains its receiver-only rule, and malformed cast
  targets stop LLVM emission without changing cast syntax or lowering representation.
- 2026-10-27 Declared type references now reject unresolved local nominal names across signatures, aggregate members,
  aliases, constants, local annotations, implementation and extension heads, and cast targets. Named imports remain
  valid type references, while their constructor arity stays deferred until package metadata is available.
- 2026-10-28 Semantic analysis now accepts explicit imported-type declaration metadata containing the source package,
  exported declaration name, and generic arity. Import aliases resolve through their original package and name before
  arity validation, and pipeline options carry the metadata through the production semantic stage. Missing metadata
  still defers imported arity; filesystem package discovery remains outside this decision.
- 2026-10-28 A typed package-interface boundary now derives public type aliases, records, choices, and interfaces from
  parsed modules while retaining declaration kind and generic arity. Import consumption matches source package and
  exported declaration identity, then produces semantic imported-type metadata. Package-interface serialization,
  filesystem discovery, and search-path policy remain outside this decision.
- 2026-10-28 Compile-pipeline options now accept available typed package interfaces. The semantic stage resolves named
  imports from those interfaces after parsing and merges the resulting type metadata before analysis. Explicitly
  supplied semantic metadata takes precedence for the same source package and declaration, preserving deterministic
  overrides without introducing package storage or discovery policy.
- 2026-10-28 Typed package interfaces now have a deterministic, dependency-free text encoding with format version 1.
  Serialization orders exported type declarations canonically, while parsing rejects unsupported versions, malformed
  records, unknown declaration kinds, invalid generic arities, and duplicate exported names. Artifact file placement,
  package discovery, and search paths remain outside this decision.
- 2026-10-28 Production compiler commands accept repeatable leading `--package-interface <file>` options. The driver
  reads and validates each explicit artifact before compilation, then supplies its typed package interface to semantic
  import resolution. Automatic discovery and package search paths remain intentionally absent.
- 2026-10-28 The compiler driver can emit a canonical package-interface artifact with
  `--emit-package-interface <source> -o <output>`. Emission requires successful semantic analysis, exports only public
  type declarations, and supports explicit dependency interfaces through the same leading options as compilation.
- 2026-10-28 Package-interface format version 1 extends the initial name-and-arity schema. It preserves generic
  parameter names, alias targets, public record fields in constructor order, choice variants and payloads in tag order,
  and public free-function signatures with constraints and async/unsafe flags. Cross-package semantic consumption of
  the added structure remains follow-up work; imported type arity continues to consume the same typed declarations.
- 2026-10-28 Semantic import resolution now projects version-1 public record fields and complete choice variants under
  each import's local alias. Imported generic record field access, choice construction, payload patterns, and
  exhaustiveness analysis reuse the local aggregate metadata paths. Imported record construction remains rejected:
  version 1 omits private fields and cannot prove a complete constructor shape. Imported free-function resolution
  remains follow-up work.
- 2026-10-29 Semantic import resolution now projects version-1 public free-function signatures under each import's
  local alias. Generic parameter inference, argument validation, constraints, return inference, and async/unsafe call
  rules reuse the local callable analysis. Imported signature types are localized through explicit same-package type
  aliases. Metadata retains the source package, exported name, and local binding separately for later symbol lowering.
  Cross-package call emission and linking remain follow-up work.
- 2026-11-25 Direct local `DynamicArray<T>` final-`if` ownership reconciliation was confirmed as already implemented.
  The retaining arm emits automatic cleanup and marks the owner consumed before the arm states merge. Compile-link-run
  coverage now executes both the consuming and retaining outcomes. The remaining bounded reconciliation gap is an
  aggregate descendant, such as a record-owned DynamicArray field, consumed in only one arm.
- 2026-11-25 Record-owned `DynamicArray<T>` final-`if` reconciliation was also confirmed as already implemented. The
  retaining arm cleans and zeroes the projected descriptor, the consuming arm transfers it, and merged ownership
  suppresses duplicate outer-record cleanup. Compile-link-run coverage executes both outcomes. The remaining bounded
  gate is a non-DynamicArray aggregate descendant whose retaining-arm finalization requires no emitted cleanup.
- 2026-11-25 Final-`if` ownership reconciliation now accepts one-level record fields whose resolved source type is
  recursively trivial to finalize. The retaining arm emits no cleanup, all arm states mark the field consumed, and
  post-merge reuse remains rejected. Final switches, nested paths, DynamicArrays, choices, unknown types, and cleanup-
  bearing descendants retain the ownership-mismatch boundary.
- 2026-11-26 Final-`if` no-op reconciliation now accepts one nested named record path. Resolution is capped at two
  field segments and reuses the recursively trivial terminal-type proof. Compile-link-run coverage executes both
  outcomes for `nested.box.payload`; final switches and deeper, indexed, unknown, choice, DynamicArray, or cleanup-
  bearing paths retain their ownership-mismatch boundary.
- 2026-11-26 Final-`switch` no-op reconciliation now uses the same bounded record-member normalization as final `if`.
  One-level and one nested trivial member paths merge as consumed, later reuse remains invalid, and compile-link-run
  coverage executes both outcomes for each depth. Deeper, indexed, unknown, choice, DynamicArray, and cleanup-bearing
  paths retain their ownership-mismatch boundary.
- 2026-11-26 Final-control no-op reconciliation now accepts arbitrary-depth named record paths. The owner parser
  collects all non-empty field segments, existing record metadata resolves the complete path, and the recursively
  trivial terminal-type proof remains mandatory. Direct and compile-link-run coverage exercises
  `deep.nested.box.payload` through final `if` and final `switch`; indexed and cleanup-bearing boundaries are unchanged.
- 2026-11-26 Final-control no-op reconciliation now accepts in-range constant fixed-array owner segments. Call
  lowering records literal indexed nominal-record arguments, alongside the existing DynamicArray terminal support,
  using canonical `.elementN` names. Reconciliation validates each index against `Array<T, N>` metadata before
  applying the recursive trivial-type proof. Choice terminals retain their established path. Runtime-index owners
  remain bracketed and retain ownership-mismatch diagnostics. Final-if and final-switch compile-link-run coverage
  executes every constant-index outcome and rejects post-merge reuse.
- 2026-11-26 Nested and repeated constant fixed-array ownership behavior is now pinned without a lowering change.
  Mixed paths with two indices reconcile through final `if` and final `switch`, distinct sibling elements remain
  independently consumable, duplicate consumption reports the full canonical owner path, and merged state rejects
  later root reuse. Runtime-index and cleanup-bearing boundaries remain unchanged.
- 2026-11-27 Final-control no-op reconciliation now resolves bracketed runtime-index segments through fixed-array source
  types. This is limited to recursively trivial terminal values: the consuming arm performs the existing checked
  access, while retaining arms only normalize ownership and emit no memory operation. Same-index and root reuse remain
  invalid, distinct siblings remain independent, and cleanup-bearing runtime-index descendants remain blocked.
- 2026-11-27 Existing bracket-path reconciliation also handles multiple nested runtime indices. Direct and production
  coverage now pins `holder.buckets[row].items[column]` through final `if` and final `switch`, including retaining arms
  with two out-of-range values, independent sibling consumption, exact-path reuse rejection, and post-merge root reuse
  rejection. No lowering change was required; cleanup-bearing runtime-index descendants remain outside this proof.
- 2026-11-27 A scalar recurrent exit may now automatically finalize exactly one recurrence-local
  `DynamicArray<UInt32>`. Recur arguments are evaluated first; descriptor deallocation and zeroing then lead directly
  to the shared backedge, whose PHIs name the cleanup exit as their predecessor. Multiple local descriptors and all
  other pending cleanup responsibilities retain the existing rejection.
- 2026-11-28 Scalar recurrent exits now finalize multiple recurrence-local `DynamicArray<UInt32>` descriptors in
  stable cleanup-plan registration order. Each cleanup block deallocates and zeroes its descriptor before branching to
  the next; the last cleanup exit is the shared-backedge PHI predecessor. Mixed element types and other pending cleanup
  responsibilities remain rejected.
- 2026-11-28 Scalar recurrent exits now accept recurrence-local `DynamicArray<T>` descriptors for every scalar or
  non-owning element type recognized by the existing cleanup emitter. Mixed `UInt32` and `UInt64` linked coverage pins
  element-width-independent cleanup, while owned elements and owned parameters retain the automatic-cleanup boundary.
- 2026-11-28 Scalar recurrent exits now route recurrence-local owned-element `DynamicArray<T>` values through the
  existing authorized element-cleanup walk. The final `.drop.done` block deallocates and zeroes the descriptor before
  feeding the shared-backedge PHIs. Owned DynamicArray parameters remain outside scalar recurrence lowering.
- 2026-11-28 Owned DynamicArray recurrence parameters now have replacement semantics. Next arguments are evaluated and
  transferred first; each unconsumed current parameter is then finalized before its replacement descriptor enters the
  backedge. Direct forwarding preserves the descriptor until final function exit. Other owned aggregate parameters
  remain rejected.
- 2026-11-28 Nested final-control recurrence preserves owned DynamicArray parameter state independently for every
  sibling exit. Four-backedge coverage mixes two forwarding edges with two replacement-cleanup edges through nested
  `switch`, `if`, and `switch` control. Existing branch snapshots required no lowering change.
- 2026-11-28 Multiple owned DynamicArray recurrence parameters preserve independent replacement state on the same
  backedge. Linked coverage alternates which of two parameters is replaced; each edge forwards one current descriptor,
  finalizes only the other current descriptor, and supplies both aggregate PHIs. Existing lowering required no change.
- 2026-11-28 Recurrence-local and owned-parameter DynamicArray cleanup compose on one recurrent exit. Argument transfer
  occurs first, local cleanup follows, and replacement-only parameter cleanup runs last; the final cleanup exit feeds
  the backedge PHIs. A forwarding sibling cleans only its local value. Existing lowering required no change.
- 2026-11-28 Recurrence now admits named record parameters when the shared recursive finalization query proves every
  field trivial to finalize. Replacement and forwarding use aggregate PHIs and refreshed parameter storage without
  cleanup IR. Records containing DynamicArray fields retain an explicit unsupported-parameter diagnostic.
- 2026-11-28 Recurrence now admits fixed `Array<T, N>` parameters when the same recursive finalization query proves the
  complete element graph trivial to finalize. Replacement and forwarding use aggregate PHIs and refreshed parameter
  storage without cleanup IR. Arrays whose elements contain DynamicArray fields retain the unsupported diagnostic.
- 2026-11-28 Recurrence now admits choice parameters when every variant payload is recursively trivial to finalize.
  Trivial choices skip the DynamicArray payload cleanup prelude, so replacement and forwarding use aggregate PHIs
  without false pending-cleanup output. Choices with DynamicArray payload descendants remain unsupported.
- 2026-11-29 Recurrence now admits a record parameter with exactly one direct scalar-or-non-owning-element
  `DynamicArray<T>` field. Replacement evaluates and transfers the next value before calling the existing record
  cleanup ABI on the current storage; forwarding emits no edge cleanup; terminating paths finalize the last value.
  Emitted owned-cleanup definitions now request the deallocation runtime declaration even when no function directly
  constructs a DynamicArray. Multiple, nested, fixed-array-contained, owned-element, and choice-payload cleanup fields
  remain unsupported recurrence parameters.
- 2026-11-29 The same one-field record recurrence now accepts named-record-element `DynamicArray<T>`. The existing
  generated record cleanup walks initialized elements through the compiler-authorized element cleanup definition before
  descriptor deallocation and zeroing. Replacement, forwarding, and terminating cleanup retain the established record
  parameter model. Multiple, nested, fixed-array-contained, choice-element, and choice-payload cleanup shapes remain
  unsupported. Recurrent owned-record parameters are registered explicitly in function lowering state; type shape alone
  must not schedule parameter cleanup for ordinary functions.
- 2026-11-30 Record recurrence now accepts two direct supported DynamicArray fields. Recur argument transfer may move
  either current field into the next record independently; lowering zeroes each moved descriptor in current storage
  before invoking the existing whole-record cleanup. Remaining fields finalize in declaration order, including
  compiler-authorized owned-element walks. Records with more than two fields and nested cleanup-bearing fields remain
  unsupported.
- 2026-11-30 Record recurrence now accepts any nonzero finite number of direct supported DynamicArray fields. The
  existing field iteration already zeroed every transferred descriptor and retained declaration-order whole-record
  cleanup; removing the arbitrary two-field admission cap required no new ownership mechanism. Three-field linked and
  IR coverage rotates one replacement while forwarding two fields on each backedge. Nested cleanup-bearing fields
  remain unsupported.
- 2026-11-30 Record recurrence now accepts nested named-record fields when every leaf is a supported DynamicArray.
  Lowering follows consumed ownership paths through nested record storage and zeroes either the transferred descriptor
  leaf or a transferred whole nested record before outer cleanup. Generated record cleanup now emits every field
  category in declaration order rather than grouping DynamicArrays before nested records. Linked and IR coverage rotate
  both nested-leaf and whole-inner-record transfer without changing syntax or ABI.
- 2026-11-30 Fixed `Array<Record, N>` recurrence parameters now use replacement and forwarding semantics when the
  element record has a supported DynamicArray cleanup graph. Array-literal lowering registers static-index ownership
  transfer, recurrent cleanup zeroes transferred elements before calling element cleanup in index order, and final
  exits clean every remaining element. Module emission includes element cleanup definitions only for functions that
  contain recurrence. Linked execution and IR coverage include scalar and owned-record DynamicArray fields.
- 2026-11-30 Choice recurrence parameters now use replacement and forwarding semantics when each payload is trivial or
  has a supported DynamicArray cleanup graph. Existing active-tag cleanup handles direct, record, and fixed-array
  payload graphs. Reconstructed variants suppress cleanup for transferred payload descendants, whole-choice forwarding
  emits no edge cleanup, and final exit cleans the active payload. Choice cleanup LLVM locals are invocation-unique so
  multiple recurrent exits compose in one function. Nested cleanup-bearing choices remain unsupported.
- 2026-11-30 Nested cleanup-bearing choice payloads now recur through recursive tag guards. Each guard projects the
  active nested payload before the existing descriptor cleanup sequence. Consuming an outer payload suppresses cleanup
  for all descendant descriptors, while live local inner-choice bindings finalize before the backedge. Linked and IR
  coverage reconstruct nested variants, replace owned and empty variants, forward the outer choice, and clean the final
  value. Records and fixed arrays containing cleanup-bearing choices remain unsupported recurrence parameters.
- 2026-11-30 Generated record cleanup now traverses cleanup-bearing choice fields through active-variant tag guards.
  Record recurrence uses the existing whole-record replacement model, and fixed-array recurrence composes the same
  cleanup through each record element while preserving moved-element zeroing. Compile-link-run and IR coverage prove
  replacement, forwarding, final cleanup, and fixed-array element transfer. Partial choice-field transfer remains open.
- 2026-11-30 Existing consumed-path lowering already supports partial transfer of cleanup-bearing choice fields during
  record recurrence. The moved choice field is zeroed before whole-record cleanup, so untouched choice siblings retain
  active-tag cleanup. Static fixed-array element paths compose with the same mechanism. Compile-link-run and IR coverage
  now pin both shapes. A casted constant index is not yet normalized to the equivalent static `elementN` identity.
- 2026-11-30 Static fixed-array ownership paths now use the shared decimal-literal query, which unwraps an explicit
  integer cast before forming `elementN`. Casted and uncast constant indices therefore share ownership identity.
  Compile-link-run and IR coverage transfer independent choice fields from elements zero and one on one recurrent edge,
  zero both source fields, and clean each remaining sibling before the backedge. No syntax or ABI changed.
- 2026-11-30 Explicitly typed immutable locals now accept owned projections through compile-time fixed-array indices.
  Lowering consumes the original `elementN` path, binds the projected value locally, and consumes that local when a
  later constructor reconstructs the recurrent aggregate. Named cleanup-bearing choice constructor arguments are now
  marked consumed after cleanup-plan release, preventing duplicate local cleanup. Compile-link-run and IR coverage
  route two independent choice fields through typed locals. No syntax or ABI changed.
- 2026-11-30 Explicitly typed immutable locals now accept runtime-indexed fixed-array owned projections. The local
  transfer reuses the production constructor move gate, active runtime-index scope, bounds check, cleanup-plan
  predecessor retargeting, and source-slot zeroing. Aggregate-path reads honor the active transfer scope while later
  reads of the same owner/index identity report use after move. Linked recurrence and IR coverage reconstruct a
  cleanup-bearing choice and retain sibling cleanup. No syntax or ABI changed.
- 2026-12-01 Runtime-indexed typed-local transfers from two distinct fixed-array roots now have compile-link-run and IR
  coverage on one recurrent edge. Each root retains its own bounds check, selected-field zeroing, typed local,
  replacement cleanup, aggregate PHI, and shared-backedge input. Existing root-qualified ownership identities required
  no compiler, syntax, or ABI change. Multiple runtime indices into one root remain conservatively aliasing.
- 2026-12-01 Same-root runtime-indexed typed-local transfers of the same owned member now require a narrow disjointness
  proof. Immutable integer bindings initialized directly from decimal literals, with optional integer casts, record
  canonical constant values. Unequal values admit independent moves; equal values and unproven parameter-derived
  indices report use after move. Branch scopes preserve and restore these facts. No syntax or ABI changed.
- 2026-12-01 Same-root runtime-index disjointness now folds immutable UInt64 index expressions. Decimal literals,
  previously proven immutable names, UInt64 casts, unary integer operators, arithmetic, bitwise operators, and valid
  shifts produce canonical 64-bit values. Equal folded results, division by zero, invalid shifts, parameter-derived
  values, and other unproven expressions retain conservative alias rejection. No syntax or ABI changed.
- 2026-12-01 Same-root runtime-index disjointness now accepts resolved module-level and imported UInt64 constants.
  Direct index names compare canonical lowered values; local UInt64 folding resolves the same constants transitively.
  Local or parameter shadowing blocks fallback to module facts, and non-UInt64 constants remain unproven. Package-
  interface serialization and runtime ABI are unchanged.
- 2026-12-01 Runtime-index partial-owner metadata now records the resolved UInt64 value of the complete index
  expression. Same-root alias checks compare these values instead of looking up rendered expression text, so direct
  arithmetic over local, module, and imported constants participates without an intermediate binding. Equal or
  unresolvable expressions remain rejected. No syntax or ABI changed.
- 2026-12-01 Runtime-index constant metadata now preserves value, integer width, and signedness. Explicit unsigned
  widening from UInt32 to UInt64 participates in same-root disjointness through direct expressions and immutable
  locals. Signed widening and narrowing remain conservatively unproven, and alias checks still require distinct final
  unsigned 64-bit values. No syntax or ABI changed.
- 2026-12-01 Imported UInt32 constant aliases retain their declared width and signedness through package-interface
  materialization. Unsigned arithmetic over those aliases can widen explicitly to UInt64 and participate in same-root
  disjointness through direct expressions or final UInt64 locals. Existing typed folding required no compiler, syntax,
  package-interface, or ABI change.
- 2026-12-02 Immutable unsigned integer bindings now preserve foldable non-literal facts at their exact lowered width.
  UInt32 arithmetic can therefore bind to an intermediate local and widen explicitly to UInt64 at a later index site.
  Width mismatch, signed arithmetic, narrowing, and unresolved values remain unrecorded. No syntax or ABI changed.
- 2026-12-02 Runtime-index constant folding now contextualizes a bare decimal integer literal from a proven unsigned
  sibling operand. The literal must fit the sibling width. Literals on either side of UInt32 arithmetic now retain a
  narrow immutable fact for later UInt64 widening, while overflow, signed siblings, and two typed operands of different
  widths remain unproven. No syntax or ABI changed.
- 2026-12-02 Recurrent records now admit DynamicArray fields whose element is a recursively trivial choice. Push and
  replacement cleanup gates retain ownership transfer while requiring no element cleanup authorization. Record
  replacement and finalization deallocate the descriptor without an element walk. Scalar-payload choice replacement,
  forwarding, and final cleanup have compile-link-run and IR coverage. Cleanup-bearing choice elements remain blocked.
  No syntax or ABI changed.
- 2026-12-02 Recurrent fixed arrays of records already compose the trivial-choice DynamicArray element rule. Linked
  coverage alternates element-zero replacement with whole-array forwarding. IR coverage verifies element-zero cleanup
  precedes element-one cleanup on terminating and replacement paths, transferred element storage is cleared, each
  Holder cleanup deallocates its descriptor, and no Item cleanup symbol is emitted. No compiler, syntax, or ABI change
  was required.
- 2026-12-03 Compiler-intrinsic cleanup implementations now include declared choices. Standalone choice cleanup
  definitions reuse recursive tag-sensitive pointer cleanup, and dependency ordering emits owned payload cleanup before
  the choice and containing record definitions. Recurrent records now admit DynamicArray elements whose choices pass
  the existing recursive owned-choice proof. Linked and IR coverage exercise replacement, forwarding, per-element Item
  cleanup, active Ready payload deallocation, and outer descriptor deallocation. No syntax or ABI changed.
- 2026-12-03 Fixed-array recurrence already composes records containing DynamicArray fields whose choice elements own
  DynamicArray payloads. Existing lowering cleans live records in index order, clears transferred element storage before
  record cleanup, invokes Item cleanup for initialized outer elements, deallocates active Ready payloads, and then
  deallocates each outer descriptor. Compile-link-run and IR coverage required no compiler, syntax, or ABI change.
- 2026-12-03 Nested recurrent records already compose DynamicArray choice elements with owned DynamicArray payloads.
  Cleanup definitions follow Item, Inner, then Outer dependency order. Replacement edges clear either the transferred
  direct descriptor or the transferred whole nested record before Outer cleanup; active Item payloads, the containing
  items descriptor, and the remaining tail descriptor finalize recursively. No compiler, syntax, or ABI change was
  required.
- 2026-12-03 DynamicArray choice elements already support cleanup-bearing record payloads under record recurrence.
  Cleanup definitions follow Buffer, Item, then Holder dependency order. The active Item tag gates Buffer cleanup,
  Buffer deallocates its values descriptor, and Holder walks initialized Item elements before deallocating the items
  descriptor. Compile-link-run and IR coverage required no compiler, syntax, or ABI change.
- 2026-12-03 DynamicArray choice elements already support cleanup-bearing choice payloads under record recurrence.
  Cleanup definitions follow Payload, Item, then Holder dependency order. Item cleanup checks the outer Ready tag and
  inner Data tag before deallocating the nested values descriptor. Holder then walks initialized Item elements before
  deallocating its items descriptor. Compile-link-run and IR coverage required no compiler, syntax, or ABI change.
- 2026-12-03 DynamicArray choice elements already support multiple cleanup-bearing variants under record recurrence.
  Item cleanup checks Primary and Secondary tags in declaration order and deallocates only the active DynamicArray
  payload. Runtime coverage replaces a Primary holder with a Secondary holder, then finalizes the Secondary holder.
  Compile-link-run and IR coverage required no compiler, syntax, or ABI change.
- 2026-12-03 DynamicArray choice elements already support heterogeneous cleanup-bearing variants under record
  recurrence. The shared Item payload uses the larger 48-byte Bundle layout. Values cleanup deallocates one descriptor;
  Group cleanup invokes Bundle cleanup for two descriptors. Runtime coverage replaces Values with Group before final
  Holder cleanup. Compile-link-run and IR coverage required no compiler, syntax, or ABI change.
- 2026-12-03 One DynamicArray already supports heterogeneous elements in different active owned variants. Runtime
  coverage appends Values, grows the descriptor, appends Group, forwards the Holder through recurrence, and finalizes
  both elements in one indexed walk. Each iteration dispatches through the stored Item tag before outer descriptor
  deallocation. Compile-link-run and IR coverage required no compiler, syntax, or ABI change.
- 2026-12-03 Helper-returned DynamicArray values already preserve heterogeneous owned choice elements across result
  transfer. The helper returns its descriptor without cleanup; main binds and moves it into Holder; terminal recurrence
  walks Values and Group elements before descriptor deallocation. Compile-link-run and IR coverage required no
  compiler, syntax, or ABI change.
- 2026-12-05 Exclusive record methods can receive an addressable DynamicArray element. Lowering reuses descriptor
  loading, length bounds checks, element GEP emission, and ownership state before passing the element pointer. Mutation
  is visible through the owning DynamicArray, and an invalid index traps before method dispatch. No syntax changed.
- 2026-12-05 The same receiver path composes through a record-owned DynamicArray and fixed-array projections inside
  each element. The descriptor check precedes the fixed-array check, the final element pointer reaches the exclusive
  method, and nested owner cleanup remains automatic. Coverage required no compiler or ABI change.
- 2026-12-05 Shared record methods now borrow a checked DynamicArray element pointer rather than copying the record
  value. Ownership-bearing fields remain owned and cleaned by the outer descriptor; shared method bodies retain
  read-only access. Invalid outer indices trap before dispatch. No source syntax changed.
- 2026-12-10 Direct local DynamicArray descriptors now clean at non-value lexical block exit rather than remaining
  pending until function exit. Loop-body locals clean on each successful iteration, nested guard locals clean before
  enclosing loop-body locals on failure returns, and returned descriptors remain caller-owned. Scope membership uses
  descriptor storage identity so aggregate descendant-plan removal cannot invalidate cleanup selection.
- 2026-12-10 Named DynamicArray iteration now has compile-link-run and IR coverage for guard failure ownership cleanup.
  Failure cleans guard-local scratch, body-local scratch, and the function-local iterable before returning a transferred
  result. Exhaustion cleans body scratch before each runtime continue edge and the iterable before fallback return.
- 2026-12-10 Loop-local records containing owned DynamicArray fields now use generated record cleanup at lexical scope
  exit. Explicit active-owner tracking orders guard-local cleanup before body-local cleanup on failure returns and emits
  body cleanup before successful while backedges. Direct descendant deallocation is not emitted. No syntax or ABI
  changed.
- 2026-12-10 Loop-local choices containing owned DynamicArray payloads now participate in the same active aggregate
  lifetime stack. Existing tag-gated choice cleanup runs guard-local before body-local cleanup on failure returns and
  body-local cleanup before successful while backedges. No syntax or ABI changed.
- 2026-12-10 Loop-local `Maybe<T>` values containing owned DynamicArray payloads now participate in the same active
  aggregate lifetime stack. Existing presence-gated cleanup runs guard-local before body-local cleanup on failure
  returns and body-local cleanup before successful while backedges. No syntax or ABI changed.
- 2026-12-11 Loop-local fixed arrays of records containing owned DynamicArray fields now participate in the active
  aggregate lifetime stack. Arrays without generated element cleanup symbols retain direct descendant descriptor
  cleanup, grouped by lexical array owner. Failure returns clean guard-local before body-local arrays, and successful
  iterations clean body arrays before while backedges. No syntax or ABI changed.
- 2026-12-11 Nested loop-local fixed arrays now peel nested Array layers to a cleanup-bearing record leaf when
  registering lexical ownership. Existing descendant descriptor plans clean every nested element under the outer
  array owner, retaining guard-before-body failure ordering and body cleanup before successful while backedges. No
  syntax or ABI changed.
- 2026-12-11 Loop-local fixed arrays with direct choice elements carrying owned DynamicArray payloads now participate
  in lexical aggregate cleanup. Semantic analysis authorizes each element choice, and the fixed-array walker invokes
  the existing tag-sensitive generated choice cleanup before failure returns and successful while backedges. No
  syntax or ABI changed.
- 2026-12-11 Loop-local fixed arrays with direct `Maybe<T>` elements carrying owned DynamicArray payloads now
  participate in lexical aggregate cleanup. The existing presence-gated Maybe cleanup accepts explicit element
  storage, allowing the fixed-array walker to clean each present payload before failure returns and successful while
  backedges while empty elements remain inactive. No syntax or ABI changed.
- 2026-12-11 Function signatures now resolve owned DynamicArray descendants nested under `Maybe<T>` and fixed arrays
  in return positions. A helper can return `Array<Maybe<DynamicArray<T>>, N>` by value without callee cleanup; caller
  materialization transfers ownership into the existing presence-gated lexical cleanup path. Parameter restrictions,
  source syntax, and the established concrete ABI remain unchanged.
- 2026-12-12 Nested fixed arrays with owned choice or `Maybe<T>` leaves now participate in lexical aggregate cleanup.
  Semantic eligibility follows array layers to authorize each choice leaf, and lowering recursively derives element
  storage before invoking existing tag- or presence-gated cleanup. Guard failure and successful loop continuation
  preserve reverse lexical ordering. No syntax or ABI changed.
- 2026-12-12 Recurrent fixed-array parameters may now end in owned choice or `Maybe<T>` leaves. Replacement edges
  recursively finalize retained leaves, clear transferred subarrays, and preserve whole-parameter forwarding without
  cleanup. Terminal paths finalize every active leaf through the existing tag- or presence-gated cleanup. No syntax
  or ABI changed.
- 2026-12-12 Recurrent nested fixed-array parameters may now end in cleanup-bearing record leaves. Cleanup dependency
  discovery follows every array layer, terminal paths finalize every record, and replacement paths finalize retained
  leaves while clearing transferred records and rows. Ordinary nested local-record cleanup remains unchanged. No
  syntax or ABI changed.
- 2026-12-12 Recurrent nested fixed-array record leaves already compose with partial owned-field transfer. The moved
  descriptor is cleared before retained-sibling record cleanup, transferred sibling records and rows are cleared, and
  terminal cleanup finalizes all active leaves. Compile-link-run and IR coverage required no compiler, syntax, or ABI
  change.
- 2026-12-12 Recursive field zeroing already composes through an owned record nested inside a recurrent nested
  fixed-array record leaf. Lowering derives the outer and inner field addresses, clears the moved descriptor before
  outer cleanup, preserves aggregate transfers, and finalizes every terminal leaf. Coverage required no compiler,
  syntax, or ABI change.
- 2026-12-17 Recurrence-local records already finalize direct owned DynamicArray fields before a shared backedge.
  Constructor transfer suppresses the former local descriptor owner; recur arguments evaluate before field
  deallocation and zeroing. Direct IR and a 10,000-iteration linked run required no compiler, syntax, or ABI change.
- 2026-12-17 Final `if` reconciliation now supports a runtime-indexed fixed-array record field that owns a
  `DynamicArray<T>`. Ordinary call arguments use the existing checked owned-projection transfer, zero the selected
  source slot, and discard transfer metadata once concrete aggregate leaf plans own all remaining cleanup. The
  retaining arm does not evaluate its unused index. No syntax, semantic rule, or ABI changed.
- 2026-12-17 Final `switch` already composes with runtime-indexed fixed-array record fields owning
  `DynamicArray<T>`. Both cases use the established reconciliation path; the consuming case performs checked transfer
  and source-slot zeroing, while the retaining case finalizes concrete leaves without evaluating its unused index.
  Direct IR and linked execution required no compiler, syntax, semantic, or ABI change.
- 2026-12-18 Final `if` already composes with a nested owned field after a runtime fixed-array index. A path shaped as
  `holders[index].box.values` performs checked transfer and nested source-slot zeroing before concrete leaf cleanup;
  the retaining arm finalizes all leaves without evaluating its unused out-of-range index. Direct IR and linked
  execution required no compiler, syntax, semantic, or ABI change.
- 2026-12-18 Final `if` already composes with a nested owned field after two runtime fixed-array indices. A path shaped
  as `rows[row][column].box.values` checks both dimensions, zeroes the selected nested source slot, and finalizes all
  concrete leaves. The retaining arm does not evaluate either unused out-of-range index. Direct IR and linked
  execution required no compiler, syntax, semantic, or ABI change.
- 2026-12-18 Final `switch` also composes with a nested owned field after two runtime fixed-array indices. The selected
  case checks both dimensions, zeroes the selected nested source slot, and finalizes all concrete leaves. The retaining
  case does not evaluate either unused out-of-range index. Direct IR and linked execution required no compiler, syntax,
  semantic, or ABI change.
- 2026-12-18 Ownership diagnostics already preserve a nested source path after two runtime fixed-array indices across
  a final-control helper call. Reusing `rows[row][column].box.values` after passing it to a helper whose final `if`
  consumes the parameter reports a line-bearing use-after-move error for the complete source path. Coverage required
  no compiler, syntax, semantic, or ABI change.
- 2026-12-18 Final `switch` has matching ownership-diagnostic behavior for a nested source path after two runtime
  fixed-array indices. Reusing `rows[row][column].box.values` after transfer to the final-switch helper reports the
  same line-bearing complete-path use-after-move error. Coverage required no compiler, syntax, semantic, or ABI change.
- 2026-12-18 Partial-move tracking already preserves a trivial sibling in the same runtime-selected record after two
  fixed-array indices. Transferring `rows[row][column].box.values` zeroes only the owned descriptor; a subsequent read
  of `rows[row][column].marker` remains valid and linked execution returns the expected value. Coverage required no
  compiler, syntax, semantic, or ABI change.
- 2026-12-18 Partial-move tracking also preserves an owned sibling in the same runtime-selected record after two runtime
  fixed-array indices. Sequential transfers of `box.primary` and `box.sibling` emit two selected-descriptor zero stores
  while concrete cleanup retains both field plans for every array leaf. Linked execution required no compiler, syntax,
  semantic, or ABI change.
- 2026-12-23 Enabled runtime-index member cleanup rewrites now fail closed after lowering. When owned sibling cleanup or
  owner deallocation is required, every candidate, composition, staged-apply, module-match, and LLVM verification step
  must complete. Failure emits a stage-specific compiler diagnostic and discards the incomplete module IR. Report-only,
  unrequested, and cleanup-free member plans remain unaffected. No protected syntax, semantic rule, ABI, or artifact
  format changed.
- 2026-12-23 Production-enabled whole-element runtime-index cleanup rewrites now fail closed after lowering. Direct
  single-candidate replacement must pass candidate, target, module-match, and LLVM verification checks; staged
  multi-candidate composition must also complete branch replacement, cleanup-CFG append, and PHI retargeting. Failure
  emits a stage-specific compiler diagnostic and discards the incomplete module IR. Metadata-only member projections
  remain unaffected. No protected syntax, semantic rule, ABI, or artifact format changed.
- 2026-12-23 Enabled runtime-index member cleanup now discards module IR when compiler-derived helper bindings are
  incomplete. The existing source-correlated diagnostic remains the error surface, while a disabled rewrite check
  leaves report-only IR untouched. Focused pipeline coverage pins both outcomes. No protected syntax, semantic rule,
  ABI, or artifact format changed.
- 2026-12-23 LLVM-emission error exits now have an explicit artifact contract. Lowering failures clear production
  module IR before optional report extraction; report collection may then retain a separately verified audit candidate.
  Production rewrite failures discard mutated module IR, while object-emission failures may retain the previously
  verified module IR. Focused pipeline coverage pins lowering failure with audit collection enabled. No protected
  syntax, semantic rule, ABI, or artifact format changed.
- 2026-12-25 A concrete `DynamicArray<T>` used as an owned element receives a compiler-owned cleanup implementation.
  Lowering emits its descriptor cleanup definition from the existing element-walk, deallocation, and finalization
  primitives; owned `T` still requires a proven cleanup definition. Ordinary descriptors retain inline cleanup. This
  enables direct nested dynamic-array insertion and recursive cleanup without a source-level cleanup interface.
