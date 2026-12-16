# ADR-0003: C FFI String Literal Lowering

## Status
Accepted

## Context

The first runnable foreign-function example passes a string literal to a C function declared with a
`Pointer<Byte>` parameter. The backend needs a representation that is linkable without a runtime or heap allocation.

## Decision

- A string literal used as a `Pointer<Byte>` argument to a `foreign "c"` call lowers to a private, immutable,
  null-terminated LLVM byte-array global.
- Local and imported aliases that resolve cycle-safely to `Pointer<Byte>` receive the same foreign-call-only string
  conversion. Aliases to other pointer element types remain rejected.
- The call passes the global address as LLVM `ptr`.
- This conversion is limited to C foreign-call arguments. Ordinary `Pointer<Byte>` parameters still require explicit
  pointer-like expressions.
- Supported C foreign imports lower to LLVM external declarations.
- Foreign declarations expose only finite, explicitly named parameters. Calls must match the declared arity and types.
- Orison does not expose C-style variadic parameters, spread syntax, or implicit extra arguments.
- A backend may adapt a fixed Orison declaration to a target ABI entry point that is variadic, but that adaptation must
  preserve the finite source contract and apply target-specific calling convention rules.
- Backend adapter metadata is keyed by the external ABI symbol. The initial `printf` adapter requires an `Int32` return
  and a leading `Pointer<Byte>` parameter, emits the LLVM `ptr, ...` ABI declaration, and applies C integer promotions
  only to explicitly declared trailing parameters.
- Explicit trailing pointers and 64-bit integers retain their LLVM `ptr` and `i64` representations; only C's required
  narrow integer promotions alter an explicitly declared Orison argument type at the ABI boundary.
- Explicit trailing `Float32` arguments promote from LLVM `float` to `double`; `Float64` arguments remain `double`.
- Adapter declarations reject trailing parameters without a supported scalar C variadic ABI representation before
  function lowering. The current accepted LLVM representations are pointers, integer widths through 64 bits, `float`,
  and `double`.
- Adapter lookup, signature validation, and promotion classification live in a dedicated lowering component; the LLVM
  emitter consumes those decisions and remains responsible only for emitting signed/unsigned extension instructions.
- Orison-to-LLVM scalar type mapping, integer signedness, and parameter-vector lowering live in a shared lowering type
  component used by both ordinary function lowering and C ABI adapter validation.
- Lowered function signatures are a shared structured model built once from syntax and then optionally adapted for a
  foreign ABI, avoiding parallel return-type, parameter-type, signedness, symbol, and adapter state construction.
- Foreign signatures resolve local and imported aliases before LLVM type mapping and adapter validation while retaining
  declared source names for nominal call checking and diagnostics.
- Module-wide callable collection, ordered foreign declarations, ABI filtering, adapter application, and adapter
  diagnostics live in a dedicated lowering-context builder; LLVM emission adds only IR-specific string-global state.
- String literal decoding, null termination, first-occurrence deduplication, module traversal, and LLVM byte encoding
  live in a dedicated string-constant component; the emitter consumes the ordered encoded table.
- LLVM string-global and foreign-declaration formatting live in a dedicated module-prelude component that consumes
  only lowered string and signature models; function and expression lowering do not own module declaration syntax.
- Explicit foreign library names are deduplicated in source order and passed to the host linker as direct `-lname`
  arguments without shell command construction.
- Host object generation uses position-independent relocation so global addresses link with default PIE toolchains.
- Fixed non-generic `public foreign "c"` functions lower through the ordinary function emitter under either their
  source name or explicit external name. Export bodies participate in the same string-global collection as ordinary
  functions, and emitted symbols use the module-wide collision registry.

## Consequences

- C string calls require no runtime allocation and have static storage duration.
- Embedded null bytes are representable, but C callees observe the first null as the string terminator.
- C variadic source declarations are intentionally excluded. The initial adapter table is deliberately narrow;
  non-C ABIs, nonstandard library search paths, additional reviewed adapters, and general `Text` representation remain
  future work.
- The validated export slice is fixed and non-generic. Broader aggregate ABI classification and generic export
  instantiation remain outside this decision.
- Default and explicitly aliased scalar export symbols link from separately compiled C++ `extern "C"` callers without
  an Orison-defined entry point in the producer object.
- Host-call coverage validates signed and unsigned 8-, 16-, 32-, 64-, and 128-bit integers, pointer-sized integers,
  `Float32`, and `Float64`. The 128-bit integer types use LLVM `i128` and the host compiler's matching C ABI extension.
- Host-call coverage also validates `Bool`, `Byte`, `Address`, `Pointer<T>`, and `Unit` as LLVM `i1`, `i8`, `i64`,
  `ptr`, and `void`. `Char` exports remain rejected until the language defines their width and C ABI representation.
- Unsafe fixed exports accept typed pointer parameters. Separately compiled host coverage validates `raw_read` and
  `raw_write` through LLVM load/store emission and host-visible mutation.
- Fixed exports resolve chained local aliases to supported scalar and pointer ABI representations while retaining
  nominal source typing in function bodies. Host coverage validates identity, raw read, and raw write operations.
- Fixed exports also resolve renamed scalar and pointer aliases loaded from version-1 package interfaces. Interface
  emission, consumer lowering, and separately compiled host calls preserve the same nominal typing and C ABI mapping.
- Fixed exports reuse ordinary scalar control-flow lowering. Host coverage executes both final-`if` arms and explicit
  plus default value-pattern `switch` arms.
- Fixed exports also reuse guard failure return lowering. Host coverage executes the early fallback return and the
  successful final-value path.
- Fixed exports reuse bounded scalar loop lowering. Host coverage executes zero-iteration, exhaustion, `continue`, and
  `break` paths through a finite `while` loop.
- Fixed exports also reuse post-test scalar loop lowering. Host coverage executes mandatory first-entry, exhaustion,
  `continue`, and `break` paths through a finite `repeat` loop.
- Scalar exports reuse inline fixed-array `for` lowering. Host coverage executes every selected element plus
  `continue` and `break` paths without exposing an aggregate through the C ABI.
- Scalar exports also reuse early-return lowering from inline fixed-array `for` bodies. Host coverage executes first-
  and final-element returns plus the exhausted-loop fallback.
- Scalar exports compose with helper-returned fixed arrays. Host coverage validates internal aggregate construction,
  return, call, and iteration while the foreign ABI remains scalar-only.
- Unsafe scalar exports reuse deferred function-return cleanup. Host coverage proves return-value loads precede a
  deferred pointer write on explicit and implicit return paths.
- Scalar exports compose with local record construction and field projection. Host coverage validates declaration-
  order construction and both field indexes while the foreign ABI remains scalar-only.
- Scalar exports compose with local choice construction and constructor-pattern switching. Host coverage validates
  payload and payload-free variants while the foreign ABI remains scalar-only.
- Scalar exports compose with runtime-indexed local fixed arrays. Runtime-operation discovery includes foreign export
  bodies so bounds-failure declarations accompany generated checks while the foreign ABI remains scalar-only.
- Scalar exports compose with helper-returned records and local field projection. Host coverage validates the internal
  aggregate return call and both field indexes while the foreign ABI remains scalar-only.
- Scalar exports compose with helper-returned choices and constructor-pattern switching. Host coverage validates the
  internal choice return call plus payload and payload-free results while the foreign ABI remains scalar-only.
- Scalar exports compose with runtime indexing of helper-returned fixed arrays. Host coverage validates the internal
  aggregate return call, temporary bounds check, and every valid index while the foreign ABI remains scalar-only.

## Follow-up work

- Add reviewed adapter entries only when their fixed ABI prefix, promotions, and safety constraints are testable.
- Define target-aware library naming and search paths for cross-compilation.
