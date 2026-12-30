# ADR-0007: Typed Semantic Module Summary

## Status
Accepted

## Context

Lowering currently re-derives many module-level facts from syntax and small semantic side tables. That makes each new
lowering path carry its own discovery logic for functions, methods, records, choices, and foreign declarations.

## Decision

Semantic analysis publishes an internal C++ `SemanticModuleSummary` as part of `SemanticAnalysisResult`. The summary
records checked function signatures, method owners, foreign import/export markers, record fields, choice variants,
visited expression facts, ownership facts, drop obligations, and aggregate paths. Expression facts include inferred type
names and callable targets when the analyzer can resolve them. Ownership facts classify declared owners and mark whether
they need cleanup. Drop obligations mirror planned cleanup calls. Aggregate paths describe checked member/index
projections rooted at named owners. DynamicArray descriptor facts include descriptor owner, descriptor source type,
element source type, origin kind, and source line. This is not public Orison syntax and does not alter the grammar.
Imported function summaries preserve the local binding, source package, exported declaration name, checked parameters,
return type, generic parameters, and async/unsafe classification. Imported direct-call expression facts preserve the
same source identity for lowering.
Public top-level Orison functions use deterministic LLVM symbols in the form
`__orison_fn.<package>.<declaration>`. Imported fixed calls derive the same symbol from their preserved source identity.
Non-generic implementation and extension methods use deterministic LLVM symbols in the form
`__orison_method.<package>.<receiver>.<method>`. Generic method specializations use the same package-qualified base with
specialization suffixes: `__orison_method.<package>.<receiver>.<method>__<specialization-types>`.
The host entry point `main` and programmer-declared C ABI symbols retain their required external names.

## Consequences

Fixed-array loop items of record types containing dynamic arrays are recorded as
`borrowed_iteration_item`. The item keeps its concrete type but is not a second
cleanup owner. Semantic analysis checks scalar reads, transfers, writes, address
requests and captures. Lowering uses the checked line, binding name and type
when available and retains its temporary-array guard for unchecked input.
For a named array or a record field such as `holder.items`, the analyzer tracks
active member and index paths on the resolved root binding. The source, its ancestors
and its elements are protected; disjoint sibling fields remain available.
Unequal known integer indices select disjoint elements. Semantic analysis
resolves module constants in dependency order and records immutable local
values at declaration, before a new binding can shadow its initializer.
Imported integers use the same materialized package initializer as lowering.
Only self-contained initializers supply known values. Unresolved producer
names must not bind to consumer declarations when proving disjointness.
Only nonnegative, representable values participate in the proof. An unknown index
may match any element, so comparison continues through later path segments.
No index expression is evaluated again to check a borrow.
Concurrency captures still use the entire root binding.
The entry snapshot restores the prior borrow state at exit,
so nested iteration cannot end an outer borrow. This temporary restriction
does not change the array's ownership or cleanup facts.

Lowering can migrate from repeated syntax walking to shared checked facts incrementally. The first slices cover
module-level declarations, visited expression facts, declared-owner facts, planned drop obligations, and checked
aggregate paths. Semantic planned-drop reports, semantic drop authorization, and semantic drop resolution reports now
consume the drop-obligation summary rather than the compatibility planned-drop vector. DynamicArray descriptor cleanup
planning now consumes semantic summary descriptor facts rather than the compatibility descriptor-origin vector.
DynamicArray lifetime planning, lowering cleanup matching, pipeline readiness reports, and CLI descriptor reports now
consume semantic summary descriptor facts directly. Direct lowering fixtures now construct semantic summary descriptor facts.
`SemanticAnalysisResult` no longer exposes the mirrored compatibility planned-drop or descriptor-origin vectors.
Semantic descriptor report helpers now use descriptor-summary terminology. The DynamicArray descriptor projection helper
and runtime origin overloads have been removed. Internal DynamicArray descriptor boundary fields and blockers now use
descriptor-summary binding terminology in typed C++ state.
Lowering consumes imported function summaries as external LLVM declarations. Calls continue to use the local binding
for lookup and emit the exported declaration symbol. Generic calls infer concrete substitutions through the existing
monomorphization path and declare
`__orison_fn.<source-package>.<source-declaration>__<specialization-types>` without emitting a consumer-side definition.
Producer and consumer modules can now emit separate object images and link them in one host-link invocation. This
proves the fixed imported-call ABI through execution while keeping dependency discovery and object selection outside
the language syntax.
Lowering also consumes reconstructed imported record and choice declarations when forming external function ABI
signatures. Fixed imported functions can pass and return records and choices across separately compiled objects.
Imported generic specialization requests may carry concrete record types; the producer uses its local aggregate layout
to emit the requested specialization, while the consumer uses the matching imported layout. These paths reuse existing
aggregate lowering and do not add source syntax.
Imported type metadata retains the consumer-local binding alongside source package and declaration identity. Generic
specialization requests canonicalize aggregate aliases from the target function's package back to their source
declaration names. Consumer declarations therefore keep local LLVM layout names while their external specialization
symbols and producer requests use producer-visible type names.
Distinct packages can export the same public function name and link into one executable without a symbol collision.
Public concrete generic specializations use the same package qualification. A consumer can link an imported generic
call when the concrete signature uses supported lowered ABI types. Consumer lowering publishes typed specialization
requests containing source package, exported declaration, and ordered concrete type arguments. Producer compilation
accepts those requests and emits each matching public generic specialization once, without requiring a local source
call to seed monomorphization. Specialization requests use a separate deterministic, versioned text artifact headed by
`orison-specialization-requests 1`; they are not source syntax and are not serialized into package-interface artifacts.
Version 1 stores each lowering type together with a recursive package-qualified type identity. Third-party aggregate
types can therefore use different aliases in producer and consumer modules while selecting one specialization symbol.
The generic producer uses an explicit source import when one exists. Otherwise, lowering may materialize a requested
public aggregate under a compiler-reserved local name from an available package interface. This materialization is
limited to specialization lowering and does not make the type visible to ordinary producer source analysis. Public
record fields and choice payloads recursively materialize same-package public aggregate dependencies, with every copied
type reference rewritten to its compiler-reserved local name. Package-interface format version 1 stores a recursive
package-qualified type identity beside each public record field and choice payload. Imported aliases therefore retain
their source package and declaration while recursive materialization crosses into explicitly available third-party
interfaces. Public alias declarations retain the same identity beside their target. Specialization-only layout
materialization expands alias chains before materializing the target record or choice, and ordinary imported aliases
project the resolved aggregate layout under the consumer-local name. When an alias target supplies concrete generic
arguments, reconstruction substitutes them recursively into record fields, choice payloads, and package-qualified type
identities; the projected alias layout is concrete and retains no target generic parameters. Alias cycles terminate
without recursive materialization. All compiler-owned artifact formats remain version 1 before the first release;
their schemas may change in place during this phase.
Lowering records local type-alias targets and resolves them cycle-safely when forming function signatures, aggregate
fields, choice payloads, casts, and expression types. Aggregate aliases project the existing record or choice layout
under the source alias while retaining the target LLVM representation. Local and imported function parameters and
returns can therefore use distinct source aliases across separately compiled package objects without changing the
external calling convention.
Explicit Float casts currently cover floating literals assigned an explicit width and representation-preserving casts
between a Float type and aliases of that same type. They emit no numeric conversion instruction. Float width changes
and integer/Float conversions remain unsupported until source semantics define rounding, overflow, NaN, infinity, and
out-of-range behavior. Lowering reports the source and target types instead of selecting LLVM conversion policy.
Semantic choice-shape queries expand local alias chains with cycle detection. This permits variant construction,
payload binding, and exhaustiveness analysis through an alias while preserving nominal alias identity for ordinary
value compatibility and explicit conversions.
Semantic index validation and element-type inference expand local and imported alias chains with cycle detection.
Lowering applies the same resolution before fixed-array and view element queries, so alias-typed indexed expressions
retain their element type through LLVM emission. Ordinary assignability remains nominal.
Semantic member lookup expands local and imported alias chains before record and null-safe `Maybe` inspection.
Imported alias targets localize nested package types to the consumer's explicit import names. Lowering applies the
same cycle-safe resolution before record-layout lookup and throughout null-safe access planning. Alias identity remains
nominal for assignment and conversion.
An explicit alias-typed constructor context may select the resolved record or choice layout. This permits an underlying
record constructor or choice variant to initialize the declared alias directly, including nested constructor payloads
and renamed imported choice aliases. Values constructed outside that context still require explicit conversion before
entering the alias type, so ordinary compatibility remains nominal.
Semantic and lowering method lookup resolve the receiver through cycle-safe local and imported alias chains. Null-safe
calls expand the outer alias, unwrap `Maybe`, then resolve the payload alias. The selected method and emitted symbol
remain owned by the declared concrete receiver; alias identity remains unchanged for assignment and conversion.
Scalar operator inference expands cycle-safe local and imported aliases before checking integer, signed, or boolean
requirements. Value-producing integer operators retain the operand alias, including unannotated intermediate bindings;
comparisons and logical operators produce `Bool`. LLVM lowering selects the resolved representation and signedness.
Unary plus follows the grammar as a typed integer or Float identity. Parsing accepts the existing `+` token in prefix
position, semantic and lowering type queries preserve the operand type, constant evaluation preserves the operand
value, and LLVM emission forwards the lowered operand without introducing an instruction. Unary minus accepts signed
integers and Float operands; Float lowering uses `fneg`, preserving IEEE sign behavior including negative zero.
Semantic scalar validation rejects ordered comparisons containing Boolean operands. Unary validation requires integer
operands for `bit_not`, integer or Float operands for `+`, signed integer or Float operands for `-`, and Boolean
operands for `not`. Diagnostics retain source alias names and run before LLVM lowering. Accepted unary integer, Float,
and Boolean operations lower through their type-specific paths. Lowering retains defensive guards for malformed
internal trees.
Binary bitwise, remainder, and shift operators require compatible integer operands under the existing contextual
literal and equal-width compatibility rules. Binary `+`, `-`, `*`, and `/` also accept compatible `Float32` or
`Float64` operands; a bare floating literal adopts the other operand's concrete Float type. LLVM lowering emits the
matching `fadd`, `fsub`, `fmul`, or `fdiv` instruction. Binary `and` and `or` require Boolean operands. Constant
`Address + integer` remains a separate documented path. Operand diagnostics retain source alias names, while lowering
keeps defensive checks for malformed internal trees. Unresolved generic operand types defer to specialization or the
primary type diagnostic rather than masking that diagnostic with a scalar error.
Equality accepts compatible Boolean, integer, or Float operands. Ordered comparisons accept compatible integer or
Float operands and continue to reject Boolean ordering. Bare numeric literals adopt a compatible concrete operand
type; unresolved generic operands continue to defer. Text, Unit, aggregate, pointer, and address comparison remain
unavailable without an approved comparison protocol or lowering path. Float equality and ordering use IEEE-style
partial comparison semantics: `==` is ordered equal, `!=` is unordered not equal, and relational predicates are
ordered. A NaN operand therefore makes `==` and every relational comparison false while making `!=` true. Runtime
LLVM emission and constant evaluation use the same policy.
Compound `+=`, `-=`, `*=`, and `/=` assignment accepts compatible integer or Float target and value operands under the
same contextual-literal and equal-width rules as their binary operators. Float lowering emits `fadd`, `fsub`, `fmul`,
or `fdiv`; `%=` remains integer-only and emits signed or unsigned remainder. Diagnostics retain source alias names,
unresolved generic operands defer, and successful compound assignment preserves the target binding's type and value
origin. Plain `=` assignment retains its existing compatibility and binding-update behavior.
Direct-name assignment requires a reassignable local binding. Mutable `var` locals remain writable; fixed `let`
locals, parameters, and module constants now fail during semantic analysis before assignment compatibility or compound
operand checks. The right side is still analyzed for independent errors. Member and index target access remains a
separate path-classification concern.
Member and index assignment resolves a named root through the current binding and declared parameter type. Roots with
`shared` access fail as read-only, including shared receivers and shared views; constant roots fail as non-writable
storage. Exclusive receivers, exclusive views, mutable locals, owned roots, and pointer-backed unsafe paths remain
eligible for their existing semantic and lowering checks. A fixed `let` binding is not treated as deep immutability.
Float record fields and fixed-array elements use these same aggregate paths without a separate ABI. Construction,
field projection, constant and runtime indexing, plain assignment, and compound assignment preserve `Float32` and
`Float64` LLVM representations; runtime indexes retain the existing fixed-array bounds checks.
Lowering passes exclusive record receivers by pointer, binds `this` to that addressable caller storage, and permits the
semantically approved member assignment path to store through it. Shared record receiver ABI and rejection are
unchanged. Addressable member and fixed-array index receiver projections use the same pointer ABI; computed fixed-array
indices remain bounds checked before the method call.
Control-flow condition validation expands cycle-safe aliases and requires the resolved type to be `Bool` for `if`,
`guard`, `while`, and trailing `repeat while` conditions. Scalar switch value-pattern compatibility and Boolean
exhaustiveness use resolved aliases, while diagnostics retain source alias names. Switch literal casts lower through
the resolved representation. Alias identity remains nominal outside these type-directed operations.
Unsafe low-level validation expands cycle-safe aliases when identifying `Address`, `Pointer<T>`, pointer element types,
integer offsets, and raw or volatile write compatibility. Lowering resolves aliased pointer and pointee representations
before emitting address conversion, loads, stores, and pointer offsets. A read result still needs an explicit conversion
when it enters a distinct alias type, and ordinary assignment and return compatibility remain nominal.
Foreign-call validation expands local and imported aliases only to recognize the approved `Pointer<Byte>` string-literal
conversion. Foreign signature lowering resolves aliases before LLVM ABI mapping and C adapter validation while retaining
the declared source names for nominal argument checking. Other pointer element types do not receive string conversion.
Constant initializer validation resolves local and imported aliases for scalar literals and array, record, or choice
constructor contexts. Alias-preserving compile-time scalar operators can initialize the same alias. References to values
of an underlying type remain nominal and require an explicit conversion before initializing a distinct alias.
The root initializer of a `Pointer<T>` constant may use the protected generic constructor form `Pointer<T>(Address)`.
The explicit constructor element type must match the declared pointer element type. Pointer construction elsewhere
retains its unsafe-context requirement, and nested runtime construction remains invalid in constant aggregates.
Imported pointer constants localize their declared pointee and constructor type arguments through explicit type imports,
including renamed register-block types, before the consumer repeats semantic validation and constant lowering.
Lowering source-type queries represent `address_of(value)` as `Pointer<ValueType>`, preserving the semantic destination
type needed to lower unannotated raw or volatile write values without weakening write compatibility checks.
The driver emits request artifacts with `--emit-specialization-requests` and accepts repeatable
`--specialization-requests` inputs, allowing build orchestration to aggregate consumer requests for producer
compilation. ADR-0008 defines explicit dependency scheduling and object selection through driver build plans.
Distinct packages can define the same non-generic receiver method and link into one executable without a symbol
collision. The compiler-reserved `__orison_` prefix prevents source and foreign declarations from claiming generated
method symbols. Generated owned-cleanup symbols use
`__orison_owned_cleanup.<mangled-type>.<package>`, so same-named record types from different packages can link in one
executable.
Distinct packages can also emit the same receiver and generic method specialization without a symbol collision.
Module-free synthetic lowering fixtures retain package-neutral generic method symbols.
Exclusive record receiver calls preserve the resolved receiver type while lowering addressable DynamicArray elements
through the descriptor ABI. The checked element pointer is passed to the existing exclusive receiver method ABI; no
source-level pointer or cleanup operation is exposed.
Shared record receiver calls also use an addressable pointer ABI. Named and projected values borrow existing storage;
temporary or pre-lowered aggregate values use call-duration temporary storage. Shared semantic access remains
read-only, and no copied record acquires cleanup responsibility.
Concrete imported aliases with package-qualified owned aggregate arguments retain their recursively materialized
layouts across producer, facade, and consumer modules. Inline structural cleanup follows those layouts without adding
an alias-specific cleanup ABI. Runtime dependency discovery also follows lowered aliases, records, and choices, so a
module declares dynamic-array deallocation whenever an available aggregate layout can emit that cleanup call.
Concrete generic choice aliases use the same model. Active payload cleanup remains guarded by the reconstructed choice
tag, payload-free variants perform no nested cleanup, and neither path introduces an alias-specific cleanup symbol.
Public alias chains also retain the recursively materialized aggregate layout. A consumer may import an alias whose
facade target is another public alias to a concrete owned generic record; package-interface reconstruction follows both
nominal layers, while automatic cleanup still traverses the underlying record and nested dynamic array.
The same reconstruction applies when the inner alias names a concrete generic choice. Automatic cleanup reads the
choice tag through the outer alias, finalizes an active owned payload, and skips payload cleanup for a payload-free
variant.
Specialization-only type materialization also expands a concrete public alias chain supplied as a generic function type
argument. The producer lowers the concrete target layout from explicit package interfaces while specialization symbol
identity remains anchored to the consumer-requested outer alias. Generic layout discovery includes that localized alias
target, so owned arguments and returned values retain structural cleanup across the producer and consumer boundary.
Concrete generic choice targets follow the same specialization-only alias expansion. Producer cleanup reads the
materialized tag for unselected arguments, and consumer cleanup reads the returned tag for selected active or
payload-free results.

## Follow-up work

- Migrate the remaining report command/helper names away from descriptor-origin terminology only when the pinned CLI
  text can change intentionally.
- Use the explicit build-plan orchestration defined by ADR-0008 for dependency scheduling and object selection.
