# Lowering Prep

## Status

Started: the lowering library scaffold now emits text LLVM IR for the initial constant-returning `UInt32`
function slice, leading immutable `let` bindings, simple fixed-width integer arithmetic, same-module function calls,
fixed-width integer comparisons returning `Bool`, boolean literals and operators, fixed-width integer function
parameters, ternary expressions, final value-producing `if ... else` statements, and diagnostics for unsupported
shapes. Final scalar value-pattern `switch` statements now lower through LLVM case blocks and merge values too.

## Coroutine planning audit

- The internal planner accepts straight-line scalar bindings and direct
  named task awaits. No plan means unsupported, not safe to omit a frame.
  Unconsumed handles add scope-exit suspension points even without an await.
- Concurrency plan smoke coverage checks sequential awaits, capture timing,
  unused task handles, no-await functions and unsupported expressions.
- Frame planning assigns stable fields to live scalars, task handles, results
  and capture environments. Tests check per-state reuse, target padding,
  empty layouts and missing or incorrect producer plans.
- Runtime continuation registration supports immediate completion or a
  single queued resume after producer cleanup. ABI tests cover one-worker
  progress, duplicate rejection and completion racing registration.
- Parameterless async main returning Int32 supports scalar, plain record, fixed-array and choice
  await bindings, standalone Unit awaits and implicit cleanup. The exit
  code is saved before cleanup. Ready and queued paths share one resume function.
- Both `await name` and `return await name` can supply the exit code from
  a named Int32 task at the end of async main. Tests cover each form alone
  and after a prior await with an unrelated task left for implicit cleanup.
- Final Int32 arithmetic supports nested `+`, `-` and `*` with distinct
  named awaits, literals and Int32 locals. Three- and four-await tests
  cover grouping, left-to-right registration, reversed launch order,
  a live local and implicit cleanup.
- Typed and inferred arithmetic `let` initializers use continuations for
  matching numeric types. IR tests cover Byte, signed and unsigned integers
  including size types, Float32 and Float64. Runtime tests check signed and
  unsigned widening, floating-point recapture, chained initializers and
  ordinary bindings after the last suspension.
- Numeric comparisons in typed and inferred Bool initializers support
  all six comparisons. Tests check signed, unsigned and floating-point
  predicates, arithmetic operands, two awaits, Bool spills and recapture
  after a Unit await. Short-circuit expressions retain their existing path.
- Async main now resumes Bool tasks in `let` initializers with `not`,
  `==` and `!=`. The Boolean fixture checks two awaited operands, a literal,
  a previous binding and recapture after a Unit await.
- Short-circuit `and` and `or` initializers in async main support a Bool
  local and a named Bool task await. The fixture covers both outcomes
  of each operator, capture after suspension and conditional cleanup.
- Unit tasks have no result slot. Tests cover zero-byte storage, producer-local
  array cleanup, mixed scalar and Unit waits, and implicit Unit-only cleanup.
- Driver tests check IR and execute captured and capture-free programs,
  including reverse await order, spawning from earlier results, cleanup
  without an explicit await and mixed explicit and implicit waits.
- All 17 scalar mappings (Bool, Byte, Address, signed and unsigned integers
  including size types, Float32 and Float64) have compile-link-run coverage
  for await, recapture and discarded results. Mixed-width tests check signed
  and unsigned widening after suspension.
- Record results support scalar, fixed-array and nested record fields. Tests
  cover nested layout padding, rejection of pointer and owned fields, a
  record live across a Unit await, recapture, field reads and discarded results.
- Fixed-array tests cover scalar recapture, record elements, live runtime
  indices, bounds failure after resumption and implicit cleanup. Homogeneous
  array literals retain matching element types for concurrency marker checks.
  Nested arrays and records containing arrays survive suspension together.
  Tests check runtime indexing of a resumed record field and reject nested
  pointer, view and owned elements from this path.
- Choices with no payload, scalars, plain records or fixed arrays survive
  a Unit await and recapture by another task. A mixed-layout fixture reads
  both array and record variants after resumption and discards another result.
  Frame tests reject pointer and owned fields inside arrays of records.
- Nested choice tests preserve both tags and scalar or array payloads
  across a Unit await, recapture and implicit task cleanup. Frame tests
  reject unsupported inner layouts and nested pointer, view and owned fields.
- Ordinary immutable record, fixed-array and choice locals can span awaits.
  Tests cover constructor and literal inputs, dead local exclusion, choice
  recapture and field and element reads from reloaded values.
- Other shapes retain their existing lowering. Owned-result cleanup during
  suspension and nested async completion remain open.

## Task scheduling audit (2026-12-31)

- The existing task ABI now queues work on up to four shared workers. Native
  threads retain dedicated pthreads. No source or emitted signature changes.
- Runtime ABI tests cover first-worker startup failure, recovery, nested await
  and implicit child synchronization with only one worker available.
- Worker-assisted waits still use the native stack. Coroutine suspension remains open.

## Fixed-array iteration audit (2026-12-28)

Before the pilot, named fixed-array `for` loops repeated the body in LLVM IR for each element. Sharing worker
definitions does not remove repeated capture writes, launches, joins, or cleanup sites.
An explicit indexed `while` provides a comparison, not a change to compiler behavior.

| Body | Elements | for IR bytes | while IR bytes | for object ms | while object ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Sum | 4 | 1,097 | 1,299 | 55 | 47 |
| Sum | 16 | 3,534 | 1,305 | 52 | 47 |
| Sum | 64 | 13,512 | 1,305 | 60 | 48 |
| Sum | 256 | 54,559 | 1,311 | 117 | 55 |
| Sum | 1,024 | 224,156 | 1,317 | 1,185 | 128 |
| Thread | 4 | 4,722 | 2,663 | 56 | 49 |
| Thread | 16 | 16,295 | 2,669 | 58 | 48 |
| Thread | 64 | 63,473 | 2,669 | 81 | 53 |
| Thread | 256 | 255,886 | 2,675 | 203 | 55 |

Run `build/tools/orisonc/orisonc run tests/fixtures/fixed_array_iteration_audit.or` to check
all three sums at 64 elements. For measurements, isolate each function as `sum` in package
`tests.audit`, without `main`. Vary the array length and matching loop bound. The thread
variant captures a local copy of each item in a thread and adds its joined result.
Count `--emit-llvm` output bytes and take the median wall time of three `--emit-object`
runs. These local timings measure compilation, not execution speed.

The pilot now uses the sequence loop emitter at 64 elements and above for
addressable named arrays and computed fixed arrays of built-in scalars, records, choices, `Maybe<T>` values
or nested fixed arrays that need no cleanup.
The loop checks the unsigned index against the constant length. Immutable bindings
use existing storage. Mutable bindings use one array-sized stack slot per loop,
allocated at function entry and refreshed before each traversal. Writes still
target the original array. Smaller arrays and cleanup-bearing elements retain
unrolling. Direct literals have a separate constant-only path below.

Computed expressions use the same stack space as mutable snapshots. Evaluate the
expression once per traversal and store the result before the first index check.
For a conditional, only the selected branch runs. `fixed_array_computed_runtime_for.or`
checks both branches across repeated traversals and a direct call followed by break.

The cutoff is provisional. The table records the baseline, not pilot timings.
The array CLI core suite checks the boundary, mutable snapshots, deferred actions,
loop exits and thread synchronization in `fixed_array_runtime_for.or`. Two passes
over the same mutable array sum to 2,080 then 2,078 after the first pass clears
the second element.

For records, the finalization query checks declared layouts recursively before
accepting scalar-like names. Each iteration copies the loaded value into one
function-entry slot per loop. Field access uses that copy, not the array element.
`fixed_array_record_runtime_for.or` checks nested fields, continue, break and
the unrolled fallback for records containing an owned DynamicArray.

For choices, every variant payload must pass the recursive finalization check.
Tag-only choices use the scalar path. Payload choices load the complete tagged
value and reuse one function-entry slot per loop. `fixed_array_choice_runtime_for.or`
checks a tag switch with continue, a payload passed to a function and the unrolled
fallback when one variant owns a DynamicArray.

For `Maybe<T>`, the finalization query checks T recursively, independent of the
current presence bit. `fixed_array_maybe_runtime_for.or` distinguishes `Some(0)`
from `Empty`, checks presence-only `Maybe<Unit>` iteration and verifies that
`Maybe<DynamicArray<UInt32>>` retains unrolling.

For nested fixed arrays, each loop applies the cutoff to its own dimension.
The outer loop copies each row into a reusable function-entry slot. The inner
loop reads that copy, not the source array. `fixed_array_nested_runtime_for.or`
checks both loops at 64 elements, the original first-column sum after a write
to a later row, and the unrolled fallback for rows containing owned dynamic arrays.

### Direct literal audit (2026-12-29)

The grammar permits an array literal as the iterable. The spec and tour do not
state when each element expression runs relative to the body. The following
describes current lowering, not a new language rule.

- For nonconstant literals, `lower_array_literal_for_statement` infers the common
  type up front but emits each element in its own block. A continue advances to the next
  expression. A break or return skips all remaining expressions.
- `array_literal_iteration_order.or` checks that a later read observes a body
  write, unvisited calls produce no output, and the integers 1 through 64 sum
  to 2,080. An eager snapshot of the mixed literal would fail these checks.
- At 64 or more elements, uniform integer literals that fit the inferred width
  and signedness use a private LLVM constant and one indexed loop body. This
  requires no stack copy. A direct integer cast or signed negation of a literal
  can qualify. If any element fails the check, the entire loop keeps the
  existing per-element path. No calls, variable reads or arithmetic are hoisted.

The integer control now uses `var sum = 0` in an Int32 function. Lowering
matches semantic analysis: a bare integer initializer for an unannotated
`let` or `var` binds as Int64, independent of the function result. The
fixture also checks arithmetic inside comparisons. A bare integer on either
side of a binary operation adopts the other integer operand's width and
signedness. `limit - 2082 >= 0` uses signed i64 and `4 < 2 + narrow` uses
unsigned i32. The fixture also checks the 63-element fallback, binary and
hexadecimal constants, and continue and break in the indexed unsigned loop.

### Fixed-array ownership audit (2026-12-29)

Keep cleanup-bearing elements off the indexed path. Unrolling avoids the new
snapshot path but does not guarantee cleanup for computed iterables.

- **Named owner:** `fixed_array_owned_iteration.or` binds the result of
  `make_buffers()` to a local, reads the first payload, breaks, then reads
  the second. The executable checks the sum (18). The IR test checks two
  deallocation sites after loop exit, one for each original element.
- **Helper-returned records:** Previously, `for buffer in make_buffers()`
  leaked both dynamic arrays. The unrolled loop now registers the call result
  as an internal owner before binding any items. Continue retains the owner.
  Exhaustion and break share one cleanup block; scalar returns unwind the
  owner directly. The fixture checks both visited and unvisited elements.
- **Loop item:** For fixed arrays of records containing dynamic arrays, the
  analyzer treats the item as a read-only borrow. Scalar projections are
  allowed. Moving the record or its owned fields, writing through the item,
  taking its address and capturing it in a task or thread are rejected.
  Lowering retains a fallback for temporary records without a matching fact.
- **Named or projected source:** While the item is borrowed, the original array
  permits scalar reads and nested iteration, but not writes, transfers,
  address-taking or captures. Shadowed locals are independent. The restriction
  ends at loop exit. For `holder.first.items`, replacing `holder.first` or
  `holder` is also rejected. Sibling fields remain writable.
- **Indexed source:** During iteration over `groups[i].items`, a write to
  `groups[j].items` is rejected unless the indices are provably distinct.
  The analyzer compares integer literals, local and imported constants and
  immutable `let` bindings by value. Imported integer initializers must be
  self-contained after package expansion. It recognizes value-preserving integer casts and
  checked `+`, `-` and `*` within the nonnegative 64-bit index range.
  Mutable bindings, unresolved imports, runtime inputs and unproven arithmetic
  remain unknown. No runtime comparison is emitted. A write to `groups[j].count`
  remains independent. Separate aliases are not tracked.

Audit direct dynamic-array elements, nested arrays, choice tags and Maybe
presence separately. Effectful literal evaluation must still skip unvisited
expressions; it cannot use an eager snapshot.

### Fixed-array storage alias audit

Keep cleanup-bearing records on the unrolled path. The following probes used
`make_buffers()` from `fixed_array_owned_iteration.or` and inspected emitted IR.

- **Transfer control:** `let second = first` transfers ownership, not a second
  independent allocation. The CLI tests check the sum (18), exactly one release
  per element under the destination, and rejection of iteration over the old
  source. Moving `first[0]` also blocks iteration over the parent. A direct
  binding from the array to `View<Buffer>` is rejected as a type mismatch.
- **Moved parents:** Assignment lowering now checks each parent before
  projecting a field or indexing storage. After moving `first`, a write to
  `first[index].data[0]` is rejected. Moving `first[0]` also blocks compound
  writes through that element. A complete replacement of `first` restores
  access without changing the transferred array (ADR-0005). These checks
  do not establish aliasing between different runtime index expressions.
- **By-value arguments:** For fixed arrays of records with owned dynamic arrays,
  lowering transfers cleanup before evaluating the next argument. This rejects
  `read(first, first)` as use after move. The forwarding fixture checks that
  only the final callee releases each field once. A standalone parameter fixture
  also checks cleanup after a loop exits via `break`. Final `recur` functions
  retain their separate parameter cleanup path.
- **Shadowed cleanup:** `fixed_array_owned_shadow.or` checks that each iteration
  releases both fields of its own `first` and leaves the outer array intact.
  Returning inside the loop releases both arrays. The hidden owner's cleanup
  plans use its storage identity until the branch restores the outer bindings.
- **Standalone bounds declaration:** `fixed_array_owned_loop_bounds.or`
  checks that indexing a loop item's dynamic-array field requests exactly one
  bounds failure declaration. A later scalar loop reuses the item name. No
  other function in the fixture performs an indexed access.
- **View indexing and growth:** Iterating `Array<View<UInt32>, 2>` and reading
  `item[0]` requests the bounds helper. Appending to a mutable local moved
  from a dynamic-array parameter requests growth without local construction.
  Appending through a borrowed loop item's owned field remains rejected.
- **View field layout:** Plain, shared, and exclusive view fields use the
  non-owning `{ ptr, i64 }` descriptor (ADR-0006). The standalone
  `fixed_array_record_view_bounds.or` fixture verifies a sized record array,
  checked field indexing in both iterations, and no deallocation.
- **View field access:** Direct `exclusive View<T>` fields on by-value records
  support checked element stores and compound updates without replacing the
  descriptor. Plain and shared view fields reject indexed writes. A record
  containing owned dynamic storage remains borrowed during fixed-array
  iteration, even when the targeted field is an exclusive view.
- **Nested view fields:** Named record member chains preserve the final view
  qualifier. An exclusive receiver can update an exclusive view; a shared
  receiver can read but not write it. Standalone methods request bounds checks
  using the concrete receiver type.
- **Indexed view fields:** For `frames[i].window.data[j]`, lowering checks a
  runtime fixed-array index before loading the descriptor, then checks the
  view index before a store or compound update. Decimal fixed-array literals
  are checked at compile time on this path. Shared fields and shared receivers
  remain read-only. Intermediate dynamic-array indices and pointer dereferences
  are outside this write path.
- **Fixed-array literal bounds (2026-12-30):** Semantic analysis checks integer
  literal indices against each resolved fixed extent before lowering. CLI
  fixtures cover direct reads, record-field writes, nested compound updates,
  indexed view fields, and a valid last-element update. Runtime indices still
  use the existing emitted checks. This audit does not establish coverage for
  unresolved base types or arbitrary constant expressions.
- **Known fixed-array indices:** Semantic bounds checks also use immutable
  integer bindings, value-preserving casts, and nonnegative sums, differences,
  and products that fit the operand and result types. Unknown values, including
  mutable bindings and parameters, retain runtime checks. This is not a
  bounds-check elimination pass. Runtime failure fixtures pass invalid fixed
  indices as parameters or load them from mutable storage so they still test
  the failure branch rather than stopping during semantic analysis.
- **Generic and aliased extents:** Semantic checks retain the inner length
  through alias chains, generic record fields, and generic call results.
  Runtime helper discovery and aggregate indexing resolve aliases before
  inspecting the array type. Standalone CLI cases verify one evaluation of
  the generic call and one bounds check per dimension of a three-by-two array.
- **Indexed writes:** CLI cases run a generic element replacement and a
  compound update through an aliased row in a generic record. Each index
  runs once, with the outer bounds check before the inner index. For an
  alias chain naming a fixed array of records with dynamic storage, cleanup
  follows moves into a local and then a by-value parameter. The former owner
  rejects indexed writes and the callee releases each buffer once.
- **Fixed-array compatibility:** Typed bindings and assignments accept a
  concrete array and an alias chain to that array in either direction.
  The semantic check resolves array aliases at each dimension, compares
  extents, and preserves the existing leaf type rules. Mismatch diagnostics
  retain the written type names. CLI cases check both bounds of a three-by-two
  matrix and reject a mismatched inner extent. For a two-by-two matrix of
  owning records, the callee releases all four buffers once and the caller
  cannot write through the moved binding.
- **Aliased matrix fields:** Record constructors accept concrete matrices
  matching the field's aliased dimensions and reject a wrong inner extent.
  CLI cases construct, read and replace the field. For a two-by-two matrix
  of owning records, IR checks cover four releases before the replacement
  store and four at scope exit. The replacement source is moved.
- **Aliased matrix arguments and returns:** Named and composed calls pass
  an owning matrix through alias and concrete parameters, an explicit return,
  and a final expression. CLI checks require one call per function and four
  releases by the final owner only. Negative cases reject a moved intermediate
  and wrong inner extents at argument and return sites.
- **Generic matrix calls:** Local function specialization follows aliases
  for each explicit array dimension in the parameter pattern. A bare type
  parameter retains the row alias, even when the same function also receives
  concrete rows. CLI cases check distinct row specializations, scalar lookup
  bounds, an inner extent mismatch, and ownership transfer through a generic
  return. The final owner releases four buffers; the source cannot be reused.
- **Generic matrix methods:** Local method discovery and call selection
  use the original parameter pattern after the receiver. CLI cases check
  separate lookups and bounds for two concrete receiver types, aliased and
  concrete row specializations on one receiver, and a wrong inner extent.
  Forwarding an owning matrix transfers all four buffers to the result.
- **Imported matrix functions:** The two-package matrix build plan imports
  a renamed grid and lookup function. The provider's row alias resolves
  independently of a same-named consumer alias. Artifact tests check the
  scalar and record specialization requests, both bounds, wrong inner
  extents, and transfer of four buffers to the consumer's result.
- **Transitive matrix aliases:** A facade exports a matrix of rows from
  another package. The client renames the provider's record and declares
  an unrelated alias under its original name. The linked three-package
  test checks the relay specialization uses the provider's record identity,
  rejects reuse after transfer, and releases four buffers only in the client.
  The same client runs against prebuilt provider and facade interfaces and
  objects. The facade object is compiled with the client's specialization
  request. Source and prebuilt plans report the same use-after-move error.
  A facade object built without the requested relay specialization stops
  before linking. The artifact test checks the diagnostic and reruns the
  same plan after rebuilding the facade with the client request.
  With a warm client cache, replacing only the facade object with an
  unspecialized build produces the same diagnostic and no executable.
  Restoring the specialization lets the client run again without adding
  or rewriting cache entries.
- **Partial prebuilt specializations:** A client requests both `choose<UInt32>`
  and `choose<UInt64>`. With either definition omitted, the driver names
  only the missing specialization and produces no executable. Rebuilding
  the producer with both requests lets the same cached client link and run.

### Pilot comparison (2026-12-28)

Each pair shows the unrolled baseline (`b5cb9827`) then the pilot (`1e75260a`) on
identical source. Unlike the earlier comparison, both use `for`, not an explicit `while`.

| Body | Elements | IR bytes | Object ms | Run ms |
| --- | ---: | ---: | ---: | ---: |
| Sum | 4 | 1,097 / 1,097 | 50 / 50 | 14 / 13 |
| Sum | 16 | 3,534 / 3,534 | 51 / 52 | 22 / 22 |
| Sum | 63 | 13,302 / 13,302 | 63 / 69 | 41 / 41 |
| Sum | 64 | 13,512 / 1,021 | 61 / 54 | 38 / 39 |
| Sum | 256 | 54,559 / 1,025 | 121 / 59 | 40 / 40 |
| Sum | 1,024 | 224,156 / 1,029 | 1,248 / 137 | 45 / 44 |
| Thread | 4 | 4,722 / 4,722 | 54 / 54 | 60 / 60 |
| Thread | 16 | 16,295 / 16,295 | 59 / 61 | 59 / 60 |
| Thread | 64 | 63,473 / 2,375 | 82 / 56 | 60 / 59 |
| Thread | 256 | 255,886 / 2,379 | 224 / 64 | 63 / 59 |

IR and object measurements use the isolated functions above. For execution, add
`main` with an array containing 1 through N. Call the function floor(16,777,216 / N)
times for Sum or floor(1,024 / N) times for Thread. Check every result against
N(N+1)/2. Build once per variant with `--build`; report median wall time over five
process runs, alternating baseline and pilot. Run time includes startup and checks,
not compilation. All checks passed.

Keep 64 provisionally. IR shrank by over 90% at the boundary for both bodies.
Execution showed no consistent slowdown, but startup and thread scheduling limit
precision. Below 64 both compilers unroll, so these controls cannot establish
whether a lower cutoff would help. Do not gate tests on local timings.

### Below-cutoff comparison (2026-12-28)

Each pair shows unrolled / indexed. Compare the production CLI at `ad84a5a3`
with a separate build changing only `runtime_iteration_threshold` from 64 to 16.
Use the pilot workloads above, alternating which variant runs first. Report
medians of seven object emissions and nine process runs. IR checks found N
element extractions versus one loop index PHI in each pair. All sums passed.

| Body | Elements | IR bytes | Object ms | Run ms |
| --- | ---: | ---: | ---: | ---: |
| Sum | 16 | 3,534 / 1,021 | 48 / 47 | 22 / 23 |
| Sum | 32 | 6,798 / 1,021 | 51 / 49 | 38 / 29 |
| Sum | 48 | 10,152 / 1,021 | 53 / 47 | 35 / 38 |
| Thread | 16 | 16,295 / 2,375 | 54 / 49 | 59 / 60 |
| Thread | 32 | 32,017 / 2,375 | 61 / 49 | 58 / 59 |
| Thread | 48 | 47,745 / 2,375 | 67 / 47 | 57 / 57 |

Repeating the scalar runs with eight times as many calls gave 178 / 190 ms
at 16, 294 / 211 ms at 32 and 260 / 285 ms at 48. Keep 64 for now.
Indexing consistently reduced IR size, but lowering the cutoff to 32 would
also include the slower 48-element case. The thread compilation savings
justify measuring other large loop bodies separately before changing policy.

## Aggregate-context closure

The aggregate expected-context smoke matrix is now broad enough to stop expanding it by default. Current semantic and CLI coverage pins expected-type propagation through:

- annotated bindings and ordinary aggregate literals
- assignments
- function and receiver-method arguments
- explicit returns and implicit final expressions
- final `if ... else` branch containers
- direct nested arrays, choice-payload nested arrays, and holder-wrapped record fields
- generic `Maybe<T>` record fields, generic `Pointer<T>` record fields, and generic choice-constructor ternary arms

Additional aggregate smoke tests should now be added only for regressions or newly introduced frontend constructs.

## First LLVM IR emission target

The smallest useful lowering milestone should avoid records, choices, generics, arrays, ownership, and unsafe operations at first. A practical first target is:

```text
package demo.lowering

function main() -> UInt32
    1 as UInt32
```

That milestone needs only:

- module-level function discovery from the parsed `ModuleSyntax`
- function signature lowering for `Unit`, `Bool`, and fixed-width integer return types
- integer literal and same-width cast expression lowering
- explicit `return` and implicit final-expression return lowering
- a diagnostic or unsupported-node path for declarations and expressions not included in the milestone

The first scaffold covers that slice through `orison_lowering`: it consumes a parsed `ModuleSyntax` plus a
successful semantic result, emits `define i32 @main() { ... ret i32 1 }` for `1 as UInt32`, and keeps unsupported
function shapes or return expressions diagnostic-only rather than silently generating partial IR.

The next slice adds a narrow symbol-to-IR value map for leading immutable bindings, so:

```text
function main() -> UInt32
    let value = 1 as UInt32
    value
```

emits `%value = add i32 0, 1` followed by `ret i32 %value`.

Simple binary `+`, `-`, `*`, and `/` now lower through that same value map, emitting temporaries such as
`%tmp0 = add i32 %left, %right`, `sub`, `mul`, unsigned `udiv`, and signed `sdiv` before the final return.

Integer comparisons now lower to `Bool`/`i1` via LLVM `icmp`. Lowered values preserve fixed-width integer
signedness, so `UInt*` ordering uses `ult`/`ule`/`ugt`/`uge`, `Int*` ordering uses `slt`/`sle`/`sgt`/`sge`,
and equality uses `eq`/`ne`.

Boolean literals lower to `i1 1`/`i1 0`; `not` emits `xor i1 ..., true`; and `and`/`or` emit LLVM `i1`
operations. Boolean operands can include nested integer comparisons and same-module calls.

Ternary expressions lower through conditional branches into labeled then/else blocks and merge with an LLVM
`phi` value. The lowering state tracks each arm's actual exit block so nested ternaries produce valid predecessor
labels in outer `phi` nodes.

Final `if ... else` statements now reuse the same branch/merge model when each arm contains one value-producing
expression or explicit value return. Arms may begin with branch-local immutable bindings; lexical bindings are
restored between arms while function-wide SSA name counters keep repeated source names unique. Arm exit-block
tracking supports both ternaries and recursively nested final `if ... else` statements inside an arm.

Final scalar `switch` statements lower through LLVM's `switch` terminator, one block per value arm, and a merge
`phi`. Integer and boolean literal patterns are supported, including same-width integer cast patterns. Case-local
immutable bindings are isolated between arms, and exhaustive switches without `default` use an `unreachable`
fallback block. Final `if` and `switch` containers can recursively appear inside either kind of branch arm.

The compiler driver now exposes this lowering slice through `orisonc --emit-llvm <file>`. Successful emission
writes textual LLVM IR to stdout; source loading, parse, semantic, and lowering failures return path-aware
diagnostics on stderr without emitting partial IR.

`orison_lowering` now parses every generated module with LLVM's assembly parser and runs LLVM module verification
before publishing `ir_text`. Parser or verifier failures become lowering diagnostics, so both library callers and
`orisonc --emit-llvm` reject malformed backend output instead of forwarding it.
The current development environment supplies LLVM as a monolithic shared library; release builds still require
static LLVM archives to satisfy the toolchain's static-distribution requirement.

The first native code-generation boundary is now available through
`orisonc --emit-object <file> -o <output>`. It reparses the verified module, selects the host LLVM target,
assigns the target triple and data layout, runs the target object-emission pipeline, and writes the resulting
native object bytes only after code generation succeeds.

Host executables can now be produced with `orisonc --build <file> -o <executable>`. The compiler keeps linking
behind a separate `orison_link` library, writes a unique temporary object, invokes the CMake-discovered Clang/C
driver with `posix_spawn` argument vectors, and removes temporary or failed output artifacts. This is an initial
POSIX host-link path, not yet the final cross-platform or cross-target linker design.

Source loading, parsing, semantic analysis, verified IR emission, and native object emission now compose through
the reusable `orison_pipeline` library. `--parse`, `--emit-llvm`, `--emit-object`, and `--build` share those stage
boundaries rather than maintaining separate copies of the compiler flow. `examples/minimal.or` is the stable
zero-exit demo input for repeatedly exercising the end-to-end path.

`orisonc run <file>` now extends that shared path through temporary host linking and direct process execution.
The numbered `examples/tour_*.or` files are frontend-validated tour slices. The C `printf` hello-world example now
also lowers and runs: C imports become LLVM declarations, string literal arguments become immutable null-terminated
globals, and `Pointer<Byte>` lowers to LLVM `ptr` at this boundary. Host objects use PIC relocation for PIE linking.
Explicit C library clauses now flow through the shared pipeline into host linking as deduplicated `-lname` arguments;
the linker smoke test resolves and executes a real `cos` call through `libm`.

Zero-argument same-module calls now use a precomputed function signature map and emit temporaries such as
`%tmp0 = call i32 @one()`, including when the call result is used as a `+` operand.

Fixed-width integer parameters now lower into function signatures and the local value map, so
`function increment(value: UInt32) -> UInt32` emits `define i32 @increment(i32 %value)` and calls emit
typed operands such as `call i32 @increment(i32 41)`. Multi-parameter calls are covered by the same vector path,
for example `define i32 @add(i32 %left, i32 %right)` and `call i32 @add(i32 40, i32 2)`.

## Required semantic facts

The current semantic pass primarily validates and diagnoses. First lowering should either consume or introduce a compact checked representation with:

- each function's declared return type
- the final value-producing statement selected for non-`Unit` functions
- inferred expression type names for literals, casts, names, calls, constructors, and low-level intrinsics used by lowering
- symbol resolution for local bindings and parameters
- a clear unsupported-feature boundary for aggregates, generics, choices, records, methods, concurrency, and unsafe operations

## Suggested implementation order

1. Extend constant integer lowering across the fixed-width integer types already mapped by the scaffold.
2. Introduce a checked lowering representation once expression type facts need to survive beyond the current narrow AST walk.
3. Define choice representation before lowering constructor-pattern `switch` arms.
4. Replace the provisional host-link driver with explicit target selection and a cross-platform linker strategy.
