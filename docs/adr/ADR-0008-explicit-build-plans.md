# ADR-0008: Explicit Build Plans

## Status
Accepted

## Context

Separate package compilation required callers to emit package interfaces, collect generic specialization requests,
route those requests to producer compilation, select object images, and invoke the linker manually. Implicit filesystem
discovery would hide dependency selection and make package resolution sensitive to ambient directory state.

## Decision

The compiler driver accepts a versioned text build plan through `orisonc --build-plan <plan> -o <executable>`. Version 1
starts with `orison-build-plan 1`, names one entry package, and maps each package to one source file. Relative source
paths resolve from the build plan directory; the remaining path text may contain spaces.

A package may instead map to a prebuilt package-interface artifact and object artifact through separate `interface`
and `object` records. Prebuilt transitive package requirements use `depends` records, and required host libraries use
`library` records. These records keep dependency and linker inputs explicit without extending package-interface
artifacts or inspecting ambient directories. A package cannot mix source and prebuilt mappings.

The driver parses only modules reachable through named imports from the entry package. Every reachable import must map
to a plan package, and each source package declaration must match its mapping. The driver builds typed package
interfaces for the reachable graph, compiles the graph until the canonical generic-specialization request set is
stable, merges link libraries, and links only reachable object images. This is build metadata, not Orison syntax.
Prebuilt packages contribute their parsed interface, object image, declared dependencies, and declared host libraries;
they are not recompiled.

Once requests stabilize, the driver checks each requested prebuilt specialization against the defining
package's object symbols before linking. Missing definitions identify the package, object and concrete
function. Rebuild that object with the client's specialization requests or map the package to source.
No additional plan records or interface metadata are required.

All reachable source-package interfaces are available during specialization rounds. A generic producer may therefore
lower a requested specialization over a public type declared by a consumer package without importing that package in
source. The type layout is materialized only inside lowering under a compiler-reserved name. Ordinary producer source
analysis remains limited to its declared imports, so specialization scheduling does not create a source dependency
cycle or expose undeclared names. Materialization follows public record fields and choice payloads recursively within
the type's package interface. Version-1 field and payload identities may direct that traversal into another explicitly
available package interface without adding a source import to the generic producer. Public aliases expand through
their canonical target identities during this traversal. All compiler-owned artifacts remain version 1 during
pre-release development.

ADR-0009 defines opt-in object caching for source packages in a build plan.

## Consequences

Multi-package generic programs can build and link through one deterministic driver command without implicit package
search. Unreachable plan modules do not contribute interfaces, objects, entry points, or diagnostics. The initial
implementation recompiles reachable modules while specialization requests grow; it does not cache intermediate objects.
Each source package currently maps to one source file, and every reachable package dependency must be present in the
plan. A prebuilt generic object must already contain every specialization required by its consumers.
Consumer-local public records can serve as concrete arguments to source-built generic producers. Non-public types and
types absent from explicit package-interface inputs cannot be materialized by the producer. Nested same-package public
records and choices retain their complete ABI layout in producer specializations, including public aggregate members
whose canonical declarations come from another reachable package.
Public aliases may name those aggregate members without changing the materialized ABI layout.
Imported alias metadata also carries a cycle-safe, fully expanded lowering target when the target is a scalar, fixed
array, or concrete `Maybe<T>`. Consumer lowering preserves the local import name for semantic identity while using the
expanded target for function ABI types. Ordinary record and choice aliases continue to use projected imported layouts.
Producer-owned aliases of `Maybe<Unit>` can drive concrete generic specialization requests. The request retains the
producer alias identity, producer and consumer symbols agree on the package-qualified specialization name, and the
specialized parameter and return ABI remains tag-only `i1`. Build-plan fixed-point discovery produces the same result
as explicit package-interface and specialization-request routing.
Prebuilt producer and facade packages preserve a public concrete alias whose generic argument is a package-qualified
owned aggregate. The serialized facade interface reconstructs the concrete layout for a source-built consumer, while
the explicit facade dependency selects the producer object. Linked execution retains automatic nested dynamic-array
cleanup without adding an alias-specific cleanup ABI.
The same artifact path preserves concrete generic choice aliases, including payload and payload-free variants. The
source-built consumer reconstructs the choice layout from the serialized facade interface and retains tag-gated
automatic payload cleanup while linking the explicit prebuilt dependency graph.
The prebuilt facade path also preserves public alias chains. A source-built consumer can import the outer alias, call a
facade function returning it, and retain automatic cleanup through the inner alias, concrete generic record, and owned
dynamic-array field.
Choice alias chains follow the same prebuilt path. The source-built consumer reconstructs both alias layers and retains
tag-gated cleanup for active owned payloads without applying payload cleanup to payload-free variants.
A source-built generic producer can specialize over an outer alias imported by the consumer from a prebuilt facade.
Fixed-point scheduling retains the outer alias identity in the request while producer lowering expands the chain from
the explicit interfaces. Linked execution finalizes the unselected owned argument in the producer and the selected
result in the consumer.
The same fixed-point path supports an outer alias to a concrete cleanup-bearing generic choice. Active and payload-free
selected results retain tag-gated consumer cleanup, while unselected active arguments are finalized by the generic
producer.

## Follow-up work

- Support multiple source files per package after package-level semantic merging is defined.
