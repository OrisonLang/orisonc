# ADR-0005: Owned Drop Semantics and ABI Gating

## Status
Accepted

## Context

Concurrency cleanup lowering now records planned drop actions for owned aggregate captures, can inspect missing drop ABI
declarations, and has a test-only path that proves cleanup thunk calls are only emitted when every planned action has a
matching emitted declaration. That scaffolding is intentionally not language semantics yet.

Orison still needs a real ownership/drop model before generated cleanup thunks may call `__orison_owned_cleanup.<Type>` in normal
compilation. Enabling calls from metadata alone would hide destruction cost, make ownership incomplete, and risk
inventing semantics outside the spec/tour.

## Decision

- Drop emission remains disabled in normal lowering until source-level ownership/drop semantics are explicitly accepted.
- `Drop` is not accepted as ordinary user-facing syntax in the current language tour. Lowering work should prefer
  automatic cleanup derived from checked ownership/type facts for ordinary writers, with any explicit destructor
  protocol treated as a future language decision.
- A drop ABI declaration is necessary but not sufficient: cleanup calls require both an accepted source-level drop model
  and a proven emitted declaration for every action in the cleanup thunk.
- Every non-empty concurrency cleanup plan now marks semantic authorization as required. The readiness planner
  correlates semantic authorization and emitted declarations independently for each nested cleanup thunk, even when
  one type-level authorization serves matching actions at multiple boundaries.
- Explicitly authorized test lowering now has nested cleanup-thunk IR proof. Boundary-local environment GEPs and calls
  compose without exposing cleanup syntax in Orison source or enabling normal cleanup emission.
- The resulting authorized nested module passes LLVM verification, and each spawn is correlated with its own cleanup
  thunk. This remains test-only proof rather than accepted normal cleanup semantics.
- Paired normal-options proof keeps both nested plans metadata-only, reports both as blocked, and emits neither a
  concrete owned-cleanup definition nor a cleanup call. This closes the nested concurrency cleanup gate audit without
  accepting new source semantics.
- The compiler will treat drop cleanup authorization as all-or-nothing per cleanup thunk. If any captured field lacks an
  emitted declaration, no drop calls are emitted for that thunk.
- Drop planning remains finite and explicit. The compiler will not synthesize variadic, spread-like, or open-ended drop
  dispatch.
- Ordinary value reads of owned aggregate projections remain rejected until explicit borrow/clone/move semantics exist
  for that boundary. Passing the projection to a matching owned parameter is still the explicit transfer path.
- Lowering represents aggregate projection access intent internally as value read, explicit transfer, shared borrow,
  exclusive borrow, or clone value. Only explicit transfer is enabled for owned projections today; borrow and clone
  intents remain future-gated metadata.
- Call-argument ownership transfer and ordinary value-read rejection must use the same aggregate projection access plan
  so future borrow and clone gates have one lowering decision point.
- Aggregate projection diagnostics render from the access plan instead of emitter-local strings, keeping current
  value-read rejection text stable while giving future borrow and clone gates shared wording.
- Aggregate projection access plans have a deterministic internal report line containing intent, status, binding,
  source type, receiver status, and diagnostic text when present. This is debugging/audit metadata only.
- A lowering metadata option can collect aggregate projection access-plan records into function and module emission
  results. Normal compiler output remains unchanged.
- Pipeline smoke coverage preserves access-plan output on lowering failure, so rejection-boundary tests can assert the
  typed blocked plan and diagnostic without changing normal compiler output.
- Pipeline smoke coverage now pins receiver projection access state, including `this.payload` as an allowed owned
  receiver projection.
- Pipeline results now expose typed aggregate projection access-plan state, including function symbols, intents,
  statuses, bindings, source types, diagnostics, receiver flags, and summary counts. Tests and future tooling should
  consume that state instead of parsing report strings.
- The driver aggregate projection access-plan report now renders from the typed pipeline state while preserving the
  previous report text.
- Pipeline results no longer expose aggregate projection access-plan report strings; aggregate projection access
  consumers use typed state at the pipeline boundary.
- Lowering metadata no longer exposes aggregate projection access-plan report strings; lower-level tests and pipeline
  state construction consume typed access-plan records.
- The internal aggregate projection access collection option is named for metadata collection, while the CLI command
  remains the explicit test-only report surface.
- The full DynamicArray cleanup audit now renders cleanup-call insertion readiness from typed pipeline state at the
  driver edge instead of appending the pipeline report vector directly.
- The full DynamicArray cleanup audit now renders inserted cleanup calls and consumed cleanup descriptors from typed
  pipeline state at the driver edge instead of appending those pipeline report vectors directly.
- The full DynamicArray cleanup audit now renders inserted cleanup handoffs from typed pipeline state at the driver edge
  instead of appending the inserted-cleanup transition report vector directly.
- The full DynamicArray cleanup audit now renders inserted cleanup state verification and cleanup-call emission gates
  from typed pipeline state at the driver edge instead of appending those pipeline report vectors directly.
- The full DynamicArray cleanup audit now renders cleanup-call plan and render summaries from typed pipeline state at
  the driver edge instead of appending those pipeline report vectors directly.
- The full DynamicArray cleanup audit now renders consumed descriptor finalization plans and computed descriptor models
  from typed pipeline state at the driver edge instead of appending those report vectors directly.
- The full DynamicArray cleanup audit now renders computed DynamicArray production emission gates and production
  sequences from typed pipeline state at the driver edge instead of appending those report vectors directly.
- The full DynamicArray cleanup audit now renders dynamic-array production readiness from typed pipeline state at the
  driver edge instead of appending the pipeline report vector directly.
- The full DynamicArray cleanup audit now renders computed DynamicArray descriptor and loop-control render sections
  from typed pipeline state at the driver edge instead of appending those report vectors directly.
- The full DynamicArray cleanup audit now renders computed DynamicArray element-address and element-load render sections
  from typed pipeline state at the driver edge instead of appending those report vectors directly.
- The full DynamicArray cleanup audit now renders computed DynamicArray loop-continue and loop-render-sequence sections
  from typed pipeline state at the driver edge instead of appending those report vectors directly.
- The full DynamicArray cleanup audit now renders computed DynamicArray loop-exit-cleanup and cleanup-transition sections
  from typed pipeline state at the driver edge instead of appending those report vectors directly.
- Pipeline results no longer expose raw computed DynamicArray loop-render report strings for descriptor, loop-control,
  element-address, element-load, loop-continue, loop-render-sequence, loop-exit-cleanup, or cleanup-transition sections.
  Pipeline consumers use the typed states for those sections.
- Pipeline results no longer expose raw computed DynamicArray production emission gate or production sequence report
  strings. Pipeline consumers use the typed production states for those sections.
- Pipeline results no longer expose raw computed DynamicArray cleanup-call emission gate, cleanup-call plan,
  cleanup-call render, or cleanup-call insertion readiness report strings. Pipeline consumers use typed cleanup-call
  states for those sections.
- Pipeline results no longer expose raw computed DynamicArray inserted cleanup transition or inserted cleanup state
  verification report strings. Pipeline consumers use typed inserted-cleanup transition and verification states.
- Pipeline results no longer expose raw computed DynamicArray inserted cleanup-call report strings. Pipeline consumers
  use typed inserted cleanup-call state.
- Pipeline results no longer expose raw computed DynamicArray consumed cleanup descriptor or descriptor-model report
  strings. Pipeline consumers use typed consumed cleanup descriptor states.
- Pipeline results no longer expose raw consumed descriptor finalization plan report strings. Pipeline consumers use
  typed consumed descriptor finalization state.
- Pipeline results no longer expose raw DynamicArray cleanup production-readiness report strings. Pipeline consumers use
  typed DynamicArray cleanup production-readiness state.
- Pipeline results no longer expose raw semantic DynamicArray descriptor-origin report strings. Pipeline consumers render
  `SemanticAnalysisResult::dynamic_array_descriptor_origins` at the reporting edge.
- Pipeline results no longer expose raw semantic planned-drop, drop-implementation, drop-resolution, drop-diagnostic,
  drop-lowering-authorization, or drop-summary report strings. Pipeline consumers render from `SemanticDropState`,
  `SemanticAnalysisResult::planned_drop_sites`, and typed lowering authorizations.
- The aggregate projection access-plan CLI report seam is superseded by typed pipeline-state coverage. Real pipeline
  smoke fixtures now cover allowed transfers, blocked owned value reads, and receiver projections, while formatter smoke
  keeps exact report text pinned without exposing a test-only driver command.
- Pipeline results no longer duplicate DynamicArray missing element-drop pairs as a standalone top-level vector.
  Consumers use typed cleanup availability or cleanup emission capability state.
- Pipeline results expose computed DynamicArray production sequence module comment IR through a named artifact state
  instead of a bare top-level string vector.
- DynamicArray allocation call rendered IR snippets live under a named IR artifact state nested in allocation call
  emission state, keeping readiness/count fields separate from artifact text.
- Remaining `CompilePipelineResult` string-vector payloads are classified as metadata identifiers, diagnostics, link
  libraries, or named IR artifacts. Raw report-vector cleanup at the pipeline boundary is complete.
- The complete DynamicArray contract fixture now runs through the canonical pipeline smoke path to pin receiver methods,
  append, replacement, projection, iteration, owned cleanup, and object/link coverage together.
- Generic `DynamicArray<Payload>` parameter specialization now keeps owned descriptor ABI signatures available for
  emission, but function emission still requires source-backed `values.element` Drop proof before the specialization can
  lower. Missing proof remains a diagnostic boundary.
- DynamicArray cleanup emission capability now has typed pipeline state with cleanup pairs, operations, owners,
  element-drop pairs, missing element-drop pairs, metadata availability, and readiness booleans.
- DynamicArray cleanup emission capability typed state now carries function symbols, and the full cleanup audit renders
  capability lines from that typed state at the driver edge.
- Pipeline results no longer expose raw DynamicArray cleanup emission-capability report strings; pipeline consumers use
  typed DynamicArray cleanup emission-capability state.
- Lowering no longer carries emitted DynamicArray cleanup emission-capability lines as formatted strings. Function and
  module emission results retain structured capability records, and pipeline state derives function symbols from those
  records.
- Lowering no longer carries emitted DynamicArray cleanup obligation, sequence-plan, sequence-verification, or
  emission-gate lines as formatted strings. Function and module emission results retain structured cleanup records, and
  pipeline report population performs the audit formatting.
- Pipeline results now expose typed DynamicArray descriptor cleanup-plan and cleanup-obligation state. The driver renders
  those audit sections from typed state instead of appending the pipeline report vectors directly.
- Pipeline results now expose typed DynamicArray cleanup sequence-plan and sequence-verification state. The driver
  renders sequence-plan, sequence-verification, and emission-gate audit sections from typed state instead of appending
  the pipeline report vectors directly.
- Pipeline results now expose typed DynamicArray construction-plan state. Pipeline consumers render construction-plan
  audit text from lowering plan records instead of reading a pre-rendered pipeline report vector.
- Pipeline results now expose typed DynamicArray runtime-request state. Pipeline consumers render runtime request audit
  text from runtime operation records instead of reading a pre-rendered pipeline report vector.
- Pipeline results now expose DynamicArray allocation-call emission state with rendered snippet counts and snippets,
  instead of exposing allocation-call IR as a direct pipeline vector.
- Pipeline results now expose planned drop declarations as typed state. Driver report commands render planned and
  emitted drop declaration reports from the declaration state instead of reading pre-rendered pipeline vectors.
- Pipeline results now expose planned drop actions as typed state. Driver planned-drop action reports render from the
  action state instead of reading a pre-rendered pipeline vector.
- Pipeline results now expose drop cleanup authorization as typed state with cleanup plans and authorization records.
  Driver cleanup authorization reports render from that state instead of reading a pre-rendered pipeline vector.
- Pipeline results expose drop readiness summaries only as typed state. Driver and smoke-test summary reports render at
  the consumer edge instead of reading a pre-rendered pipeline vector.
- Pipeline results expose drop readiness snapshots only as typed state. Driver and smoke-test snapshot reports render at
  the consumer edge instead of reading a pre-rendered pipeline vector.
- Pipeline results expose drop readiness relations through the typed snapshot state. Driver and smoke-test relation
  reports render at the consumer edge instead of reading a pre-rendered pipeline vector.
- Pipeline results expose drop readiness blockers through typed blocker summary state. Driver and smoke-test blocker
  reports render at the consumer edge instead of reading a pre-rendered pipeline vector.
- Pipeline results expose drop readiness source correlations through typed snapshot state. Driver and smoke-test
  source-correlation reports render at the consumer edge instead of reading a pre-rendered pipeline vector.
- The full DynamicArray cleanup audit now includes the typed cleanup proof summary at the driver edge, exposing
  structured proof counters in the aggregate audit path.
- Runtime concurrency cleanup callbacks remain untyped. The compiler owns typed environment layout, field addressing,
  drop ordering, and drop-call emission.
- The existing test-only drop declaration allowlist remains an internal backend seam only. It must not be exposed as CLI
  behavior or source-language surface.
- Module emission now validates planned drop declarations and generated DynamicArray cleanup helper symbols through the
  shared lowering module symbol registry before generated LLVM IR is accepted.
- User-authored `interface Drop` / `implements Drop` declarations are not a source-language cleanup contract. The
  production pipeline derives owned cleanup proof from semantic ownership obligations plus record declarations, then
  emits compiler-owned cleanup bodies as an internal lowering concern. Test-only injected drop candidates remain an
  internal compatibility seam for focused unit coverage.
- Compiler-intrinsic owned cleanup authorization does not depend on the source-drop lowering gate. Source-derived
  cleanup implementations remain gated test seams until an explicit source finalization model is accepted.
- Driver report adapters use owned-cleanup naming internally while existing `--drop-*` diagnostic flags remain report
  compatibility surfaces. Owned cleanup ABI symbols now use `__orison_owned_cleanup.*`.
- Typed lowering and pipeline readiness/authorization state now uses `OwnedCleanup*` names internally. Existing
  report text, CLI flags, and test target names remain compatibility surfaces.
- Concurrency cleanup plan fields now use owned-cleanup names for cleanup candidates and embedded cleanup state.
  Existing report text, CLI flags, test target names, and generated IR labels remain compatibility surfaces.
- Concurrency cleanup call-emission eligibility now uses owned-cleanup typed-state names internally. Existing rendered
  drop-call report text remains compatibility output.
- Concurrency cleanup candidate symbol fields now use owned-cleanup names internally. Runtime-index sibling cleanup
  symbol fields remain compatibility-sensitive typed state until their report and IR-shape seams are migrated together.
- Runtime-index cleanup IR-plan callee state now uses owned-cleanup naming internally. Rendered `drop-callee` and
  drop-call IR-shape text remains compatibility output.
- Runtime-index member sibling cleanup fields and helper-binding typed state now use owned-cleanup symbol,
  definition-readiness, and binding names internally. Existing `helper-drop-bindings`,
  `member-helper-drop-bindings`, and `drop-definitions` report text remains compatibility output.
- DynamicArray cleanup capability and readiness pair fields now use `element_owned_cleanup_pairs` and
  `missing_element_owned_cleanup_pairs` internally. Existing `element-drop-pairs` and `missing-element-drop-pairs`
  report text remains compatibility output.
- DynamicArray element cleanup walk helpers, test-only options, test-only result vectors, and element cleanup symbol
  helpers now use owned-cleanup wording internally. Existing `.drop.*` IR labels and report text remain compatibility
  output.
- DynamicArray bound-parameter cleanup proof fields and invariant readiness fields now use owned-cleanup wording
  internally. Existing `drop-proof` report text remains compatibility output.
- DynamicArray readiness smoke helpers, lowerer helper functions, and local report variables now use owned-cleanup
  wording internally. Existing `.drop.*` IR labels, drop-readiness report helper APIs, report text, CLI flags, and
  fixture names remain compatibility surfaces.
- Semantic cleanup implementation and lowering authorization types now use `OwnedCleanup*` names internally. Existing
  semantic report function names and report text remain unchanged compatibility seams for this migration stage.
- Semantic cleanup helper functions now use `owned_cleanup_*` names internally. Existing `drop` wording remains only in
  compatibility report text, CLI flags, fixture source, and internal semantic model names.
- Planned cleanup site, action, declaration, and pipeline state types now use `OwnedCleanup*` names internally. Report
  text, CLI flags, fixture source, and test target names remain compatibility surfaces.
- Source cleanup lowering gates, authorization vectors, and test-only declaration allowlists now use owned-cleanup names
  internally. Backend helper names and ABI symbols now use owned-cleanup spelling.
- Public owned-element DynamicArray examples no longer declare `interface Drop` or `implements Drop`; they demonstrate
  compiler-derived owned cleanup while tests assert no user-authored `method.Payload.drop` is generated for them.
- Positive owned-parameter DynamicArray forwarding, branch-join, branch-cleanup, and switch-cleanup fixtures no longer
  declare `interface Drop` or `implements Drop`; pipeline smoke pins compiler-derived cleanup emission for this fixture
  group.
- Positive forwarded-parameter owned-computed DynamicArray fixtures no longer declare `interface Drop` or
  `implements Drop`; pipeline smoke pins compiler-derived cleanup emission for direct, multi-hop, `var` alias, and
  `let` alias forwarding.
- Positive final-if/final-switch forwarded-parameter owned-computed DynamicArray fixtures no longer declare
  `interface Drop` or `implements Drop`; pipeline smoke pins compiler-derived cleanup emission for depth-limited,
  final-control, alias, and nested final-control forwarding.
- Positive returned owned-computed DynamicArray fixtures no longer declare `interface Drop` or `implements Drop`;
  pipeline smoke pins compiler-derived cleanup emission for direct return, alias-chain return, helper-call return, and
  returned choice-payload cleanup.
- Positive branch/switch returned owned-computed DynamicArray fixtures no longer declare `interface Drop` or
  `implements Drop`; pipeline smoke pins compiler-derived cleanup emission for returned final-control values.
- Positive returned aggregate-field owned-computed DynamicArray fixtures no longer declare `interface Drop` or
  `implements Drop`; pipeline smoke pins compiler-derived cleanup emission for direct and nested aggregate-field
  returns.
- Positive branch/switch returned aggregate-field owned-computed DynamicArray fixtures no longer declare
  `interface Drop` or `implements Drop`; pipeline smoke pins compiler-derived cleanup emission for final-control
  aggregate-field returns.
- Positive nested returned aggregate-field owned-computed DynamicArray fixtures no longer declare `interface Drop` or
  `implements Drop`; pipeline smoke pins compiler-derived cleanup emission for switch-returned and branch-forwarded
  nested aggregate-field returns.
- Positive forwarded/mixed returned aggregate-field owned-computed DynamicArray fixtures no longer declare
  `interface Drop` or `implements Drop`; pipeline smoke pins compiler-derived cleanup emission for helper, branch,
  switch, and mixed branch aggregate-field returns.
- Positive final nested forwarded/mixed returned aggregate-field owned-computed DynamicArray fixtures no longer declare
  `interface Drop` or `implements Drop`; pipeline smoke pins compiler-derived cleanup emission for helper, switch, and
  mixed branch nested aggregate-field returns.
- Positive choice-payload switch-binding owned-computed DynamicArray fixtures no longer declare `interface Drop` or
  `implements Drop`; pipeline smoke pins compiler-derived cleanup emission for direct, forwarded, final-control, alias,
  and nested alias switch-binding payload cleanup.
- Positive static-indexed aggregate owned-computed DynamicArray fixtures no longer declare `interface Drop` or
  `implements Drop`; pipeline smoke pins compiler-derived cleanup emission for direct, nested, nested-computed, and
  forwarded helper static-indexed aggregate cleanup.
- Static-indexed aggregate owned-computed DynamicArray rejection fixtures no longer declare `interface Drop` or
  `implements Drop`; array CLI smoke coverage pins compiler-derived cleanup while preserving owner-mismatch,
  dynamic-index, and unsupported-helper-shape diagnostics.
- Owned-parameter DynamicArray rejection fixtures no longer declare `interface Drop` or `implements Drop`; array CLI
  and pipeline smoke coverage pin compiler-derived cleanup while preserving second-use, receiver-after-move,
  forwarding, branch, and switch cleanup diagnostics.
- Owned-result ternary DynamicArray rejection fixtures no longer declare `interface Drop` or `implements Drop`; array
  CLI and pipeline smoke coverage pin compiler-derived cleanup while preserving ternary selected-result reuse,
  branch-consumer alias, helper, scratch, and nested-wrapper diagnostics.
- Positive runtime-indexed member-transfer fixtures no longer declare `interface Drop` or `implements Drop`; pipeline
  and driver smoke coverage pins compiler-derived member cleanup bindings for direct, sibling, paired, final-control,
  and choice-payload transfers.
- Positive direct owned DynamicArray receiver fixtures no longer declare `interface Drop` or `implements Drop`; generic
  CLI smoke coverage pins compiler-derived cleanup for direct, forwarded, ternary, append, replace, and count receiver
  calls.
- Positive aggregate DynamicArray receiver fixtures no longer declare `interface Drop` or `implements Drop`; generic CLI
  smoke coverage pins compiler-derived cleanup for returned, static-indexed, nested static-indexed, sibling-field, and
  runtime-indexed aggregate receiver chains.
- Positive choice-payload and generic DynamicArray fixtures no longer declare `interface Drop` or `implements Drop`;
  examples, generic CLI, canonical pipeline, and cleanup-audit smoke coverage pin compiler-derived cleanup for choice
  payloads, generic owned parameters, owned element projections, nested fixed-array projections, the complete contract,
  and the cleanup audit fixture.
- The remaining non-rejected cleanup-stub fixtures no longer declare `interface Drop` or `implements Drop`. Generic
  mismatch diagnostics and runtime-index cleanup candidate/composition fixtures now use compiler-derived cleanup while
  preserving their existing smoke-test contracts.
- Positive local final-control DynamicArray cleanup fixtures no longer declare `interface Drop` or `implements Drop`;
  pipeline smoke pins compiler-derived cleanup emission for final if/switch branch locals and consumed owners.
- Local final-control DynamicArray cleanup smoke sources embedded in C++ no longer declare `interface Drop` or
  `implements Drop`; the tests rely on internal semantic cleanup authorization metadata.
- Compile-pipeline production DynamicArray cleanup smoke sources for same-owner iteration, local cleanup, initialized
  owned-parameter cleanup, forwarding, forwarding-reuse rejection, and branch joins no longer declare `interface Drop`
  or `implements Drop`; they rely on compiler-derived cleanup metadata.
- Compile-pipeline owned-parameter rejection, owned-payload push reuse, owned-field push reuse, owned indexed
  assignment, and indexed assignment RHS-reuse smoke sources no longer declare `interface Drop` or `implements Drop`;
  they rely on compiler-derived cleanup metadata.
- Compile-pipeline and driver parsed-cleanup diagnostic/readiness smoke sources no longer declare `interface Drop` or
  `implements Drop`; the retained report names remain compatibility output while the fixture sources use
  compiler-derived cleanup metadata.
- Parsed-cleanup smoke fixture local identifiers, temp filenames, and package names now use owned-cleanup wording; the
  retained report helper names and rendered output remain compatibility surfaces.
- The source-correlation readiness formatter now has an owned-cleanup-named API while the previous drop-readiness
  formatter name remains as a compatibility delegate.
- Compile-pipeline readiness relation/blocker smoke helpers now use owned-cleanup wording while rendered report text
  remains stable compatibility output.
- Compile-pipeline single and multi readiness fixture local result names now use owned-cleanup wording; fixture
  filenames remain unchanged compatibility inputs.
- Driver readiness report smoke local result/path names now use owned-cleanup wording where they are not CLI helper
  names, fixture filenames, or rendered output contracts.
- Compile-pipeline source-correlation smoke helper/local names now use owned-cleanup readiness wording while the
  compatibility include filename and rendered output remain unchanged.
- Source-correlation readiness reporting now has an owned-cleanup-named forwarding header used by current internal
  includes; the previous header remains as a compatibility include path.
- A dedicated compatibility smoke test now includes the previous source-correlation readiness header directly and calls
  the previous formatter name to keep that compatibility surface intentional.
- Remaining current `drop_readiness` code occurrences are compatibility surfaces: fixture filenames, temp filenames,
  CLI helper names/flags, compatibility header/API names, or calls that intentionally exercise those surfaces.
- Current-facing gap and name-hygiene documentation now uses owned-cleanup wording for compiler-owned symbols and
  cleanup obligations. Historic audit records, CLI flags, test target names, and report text may retain drop wording as
  compatibility output.
- Positive owned scope-cleanup DynamicArray fixtures no longer declare `interface Drop` or `implements Drop`; pipeline
  smoke pins compiler-derived cleanup emission for direct fields, nested fields, indexed fields, and direct indexed
  DynamicArray elements.
- Positive `dynamic_array_*cleanup_run.or` fixtures no longer declare `interface Drop` or `implements Drop`; pipeline
  smoke audits the source fixture set to prevent user-authored cleanup syntax from returning to positive cleanup-run
  coverage.
- Positive run fixtures no longer declare `interface Drop` or `implements Drop`. Runtime-indexed sibling-member
  transfer cleanup now binds helper sibling cleanup through compiler-derived owned cleanup symbols, and pipeline smoke
  audits the full positive run-fixture source set.
- Choice-constructor member-path reuse rejection fixtures no longer declare `interface Drop` or `implements Drop`.
  Generic CLI smoke coverage pins compiler-derived cleanup while preserving direct post-move reuse diagnostics across
  single-payload, multi-payload, multi-variant, indexed, computed-index, and nested paths.
- DynamicArray record-constructor member-path reuse rejection fixtures no longer declare `interface Drop` or
  `implements Drop`. Generic CLI smoke coverage pins compiler-derived cleanup while preserving direct post-move reuse
  diagnostics for direct, indexed, and nested constructor member paths.
- Runtime-indexed record and choice constructor computed-index reuse rejection fixtures no longer declare
  `interface Drop` or `implements Drop`. Generic CLI smoke coverage pins compiler-derived cleanup while preserving the
  direct `use after move: holder.items[index]` diagnostic across emit-LLVM and production paths.
- Runtime-indexed DynamicArray constructor computed-index reuse rejection fixtures no longer declare `interface Drop`
  or `implements Drop`. Generic CLI smoke coverage pins compiler-derived cleanup while preserving direct post-move
  reuse diagnostics for direct, sibling-preserving, computed-expression, and nested sibling paths.
- Forwarded-parameter DynamicArray owned-computed rejection fixtures no longer declare `interface Drop` or
  `implements Drop`. Array CLI smoke coverage pins compiler-derived cleanup while preserving owner-mismatch, cycle,
  depth-limit, alias-extra-statement, and alias-reassignment diagnostics across direct and final-control helper paths.
- Forwarded choice-payload DynamicArray owned-computed rejection fixtures no longer declare `interface Drop` or
  `implements Drop`. Array CLI smoke coverage pins compiler-derived cleanup while preserving switch-binding reuse,
  final-control owner-mismatch, branch-local alias, and alias-reassignment diagnostics.
- Forwarded returned aggregate-field DynamicArray rejection fixtures no longer declare `interface Drop` or
  `implements Drop`. Array CLI and pipeline smoke coverage pin compiler-derived cleanup while preserving returned-field
  post-move reuse, final-control branch-local reuse, helper owner-mismatch, and unsupported-shape diagnostics.
- Returned aggregate-field DynamicArray rejection fixtures no longer declare `interface Drop` or `implements Drop`.
  Array CLI and pipeline smoke coverage pin compiler-derived cleanup while preserving direct, branch-returned,
  switch-returned, nested, final-if, and final-switch reuse diagnostics.
- Receiver/member-chain DynamicArray rejection fixtures no longer declare `interface Drop` or `implements Drop`.
  Generic CLI smoke coverage pins compiler-derived cleanup while preserving named-element, computed-index,
  nested-field, choice-payload, multi-payload, multi-variant, append-statement, and count reuse diagnostics.
- DynamicArray read/projection/push rejection fixtures no longer declare `interface Drop` or `implements Drop`.
  Generic CLI, array CLI, and pipeline smoke coverage pin compiler-derived cleanup while preserving owned-read,
  owned-projection, push-after-transfer, and indexed-assignment RHS reuse diagnostics.
- Residual owned-result and choice-payload DynamicArray rejection fixtures no longer declare `interface Drop` or
  `implements Drop`. Array CLI, generic CLI, and pipeline smoke coverage pin compiler-derived cleanup while preserving
  branch/switch owner-mismatch, returned choice-payload reuse, final switch-binding reuse, helper-return reuse, and
  multi-switch consumed-scratch reuse diagnostics.
- Runtime-indexed choice-payload computed-member boundary fixtures no longer declare `interface Drop` or
  `implements Drop`. Generic CLI smoke coverage pins compiler-derived cleanup while preserving direct and nested
  computed-member cleanup success plus post-move reuse diagnostics.
- The last checked-in `.or` cleanup fixtures no longer declare `interface Drop` or `implements Drop`. Examples and
  generic CLI smoke coverage pin compiler-derived owned parameter, runtime-indexed nested, and runtime-indexed
  choice-payload cleanup emission without source-visible cleanup syntax.
- Lowering now names generated cleanup definition symbols, local cleanup emitters, and fixed-array cleanup temporaries
  as owned cleanup internals instead of source cleanup internals.
- Semantic authorization gates now use semantic-owned-cleanup naming for options, readiness blockers, and reports.
- Semantic cleanup implementation collectors now use semantic-candidate naming internally. Remaining source terminology
  in this area is source-location, source-type, or source-correlation metadata, not user-facing cleanup syntax.
- Pipeline-owned semantic cleanup state now uses `SemanticOwnedCleanup*` naming internally. Existing `semantic-drop`
  report helpers, CLI flags, and test target names remain compatibility surfaces.
- Semantic module owned-cleanup obligations now use `SemanticOwnedCleanupObligation*` names internally. Existing
  rendered `drop obligation` text remains compatibility output.
- Semantic cleanup report orchestration now uses owned-cleanup source filenames and helper names internally. CLI flags,
  rendered report text, and drop-readiness source-correlation naming remain compatibility surfaces.
- Generated owned-cleanup symbols for source modules use
  `__orison_owned_cleanup.<mangled-type>.<package>`. Semantic authorization and lowering plans retain the package
  identity so fixed-array, DynamicArray, aggregate, concurrency, and runtime-indexed cleanup calls use the same symbol
  as the generated definition. Package-neutral symbols remain available only to low-level fixtures without a module.
- Fixed arrays with direct owned choice elements produce per-element semantic cleanup obligations rather than a
  synthetic array-container obligation. Lexical lowering walks each element and calls the existing tag-sensitive
  compiler-owned choice cleanup definition.
- Direct local choices retain their inline tag-sensitive payload cleanup path. Guaranteed scalar tail returns evaluate
  arguments first, branch around payload cleanup for inactive variants, merge the cleanup CFG, and then emit adjacent
  `musttail` and `ret` instructions without exposing cleanup syntax in source.
- Direct local `Maybe<DynamicArray<T>>` values retain their inline presence-sensitive payload cleanup path. Guaranteed
  scalar tail returns evaluate arguments first, branch around payload cleanup for empty values, merge the cleanup CFG,
  and then emit adjacent `musttail` and `ret` instructions without exposing cleanup syntax in source.
- Function-top-level records, choices, and `Maybe<T>` values share reverse-lexical active-owner cleanup. The return
  path consumes owners not covered by nested scope baselines before category fallback passes, which then skip already
  consumed owners and avoid duplicate finalization.
- Direct `DynamicArray<T>` function locals share the same owner order. Return cleanup first replays nested scope plans,
  then consumes the remaining owner stack in reverse lexical order; aggregate and descriptor fallback passes skip
  consumed owners, so interleaving does not duplicate finalization.
- Nested lexical scopes preserve that order for direct arrays interleaved with cleanup-bearing records. Return and
  fallthrough paths dispatch each owner once in reverse declaration order before the return or loop backedge.
- Tag- and presence-gated owners preserve the same nested interleaving. Their conditional cleanup CFGs merge before
  the next earlier owner, so active and empty payloads follow one lexical sequence without duplicate finalization.
- Explicitly typed `let` and `var` initializers treat owned named aggregate projections as ownership transfers, matching
  the established indexed-projection and owned call-argument boundaries. A declared function return type supplies the
  same explicit transfer context for a final projected value. The projected owner is consumed, later parent reuse is
  rejected, and no source-visible move or cleanup syntax is added.
- Simple `=` assignment into an existing mutable owned binding supplies the same explicit transfer context. Lowering
  evaluates the replacement, finalizes the old binding value, marks the source projection consumed, and stores the
  transferred value. Runtime-indexed projections use the same guarded transfer path as typed initialization. Compound
  assignment remains a value-read context.
- Assigning a complete replacement to the exact statically named path of a moved owned projection reinitializes that
  path. Lowering does not finalize the moved-out slot, restores ownership only after the replacement store, and reseeds
  automatic cleanup for the replacement. Replacing a static ancestor of a moved projection selectively finalizes its
  still-live subtrees, skips moved-out subtrees, and restores the complete replacement. A single runtime-indexed whole-
  element move from a fixed array may also replace an ancestor: lowering retains the move-time index operand, runs the
  existing index-sensitive live-element cleanup before the replacement store, and restores complete ownership. One
  runtime-indexed nested-member move from a fixed array may also replace an ancestor when compiler-derived cleanup is
  available for every live sibling in the selected element. The selected-element helper finalizes those siblings while
  index-sensitive cleanup finalizes every non-selected element before the replacement store. Direct `DynamicArray`
  siblings use inline descriptor cleanup in that helper; owned elements are finalized before descriptor deallocation.
  A single runtime-indexed nested-member move from a `DynamicArray` owner supports direct owner replacement and ancestor
  replacement through the same helper. Lowering retains the move-time index, finalizes selected-element siblings and
  every non-selected element, deallocates and clears the old descriptor, continues cleanup of enclosing live siblings,
  stores the replacement, and restores complete ownership. Multiple runtime partial moves remain invalid at this
  boundary except for whole-element or same-member-path moves from one fixed-array owner whose folded unsigned 64-bit
  indices are proven pairwise unequal, or exactly two such moves that select different nested members or one whole
  element and one nested member. Cleanup composes every captured index operand into one cleanup walk. Each member move
  invokes its path-specific selected-element sibling helper before the shared replacement walker skips all moved
  elements. Every supported form finalizes all remaining elements, continues enclosing live-sibling cleanup, and
  restores complete ownership after direct or ancestor replacement. Three or more different-member or mixed moves,
  dynamic-array owners, and indices without a compile-time disjointness proof remain rejected. Static fixed-array
  descendants use canonical `.elementN` ownership paths and participate in the same selective replacement cleanup.
- Moved-path diagnostics compare scalar record-member reads against each exact ownership prefix. Reads from disjoint
  live siblings remain valid, while reads through the moved path and reads of an ancestor containing it remain invalid.

## Consequences

- Planned drop metadata, per-cleanup-site actions, declaration reports, and authorization reports are valid scaffolding
  for future diagnostics and lowering.
- Direct formatter smoke tests own exact planned-drop metadata and semantic-drop report rendering. Pipeline and driver
  smoke tests should verify report wiring, counts, and representative symbols rather than duplicating formatter
  strings.
- Normal `orisonc --emit-llvm`, object emission, build, and run output must remain metadata-only for planned drops until
  this ADR is superseded by accepted source semantics.
- Future source-level drop work must define how a type becomes droppable, where drop bodies live, which values own
  resources, and how move/consume analysis prevents double drops.
- Cleanup thunk call emission can become production behavior only after semantic analysis proves ownership and the module
  prelude emits every required finite drop declaration.
- Ordinary Orison writers do not spell cleanup calls or implement a public `Drop` protocol. Cleanup remains observable
  through diagnostics, audit reports, and generated LLVM/runtime ABI symbols only.
- Separate packages can define the same owned type name and link their generated cleanup definitions without collision.

## Follow-up work

- Decide whether user-defined resource finalization needs any future source syntax. The default answer remains
  compiler-derived automatic cleanup.
- Add semantic ownership/drop analysis that identifies owned values, moved values, and deterministic drop sites.
- Add diagnostics for missing or invalid drop implementations before code generation.
- Replace the test-only declaration allowlist with declarations derived from accepted source-level drop implementations.
