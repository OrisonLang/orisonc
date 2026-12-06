# Orison Examples

`minimal.or` is the stable backend demo and must compile, link, and run with exit status `0`.
`recur_scalar_if_main.or` demonstrates scalar `recur(...)` through a final `if` and runs with exit status `0`.
`recur_scalar_multiple_main.or` demonstrates multiple scalar `recur(...)` exits sharing one backedge.
`recur_scalar_nested_main.or` demonstrates nested final-control recurrence sharing the function backedge.
`recur_scalar_multistatement_main.or` demonstrates scalar prefix statements before recurrence and return.
`recur_scalar_deep_nested_main.or` demonstrates recursively nested final-control recurrence.
`recur_dynamic_array_cleanup_main.or` demonstrates automatic recurrence-local DynamicArray cleanup.
`recur_multiple_dynamic_array_cleanup_main.or` demonstrates ordered cleanup of mixed scalar recurrence-local arrays.
`recur_owned_dynamic_array_cleanup_main.or` demonstrates recurrence-local owned-element array cleanup.
`recur_owned_parameter_replacement_main.or` demonstrates owned-parameter replacement and forwarding across recurrence.
`recur_owned_parameter_nested_edges_main.or` demonstrates mixed owned-parameter recurrence across nested final control.
`recur_multiple_owned_parameters_main.or` demonstrates independent replacement and forwarding of two owned parameters.
`recur_local_and_parameter_cleanup_main.or` demonstrates local cleanup composed with owned-parameter recurrence.
`recur_trivial_record_parameter_main.or` demonstrates replacement and forwarding of a trivial owned record parameter.
`recur_owned_record_parameter_main.or` demonstrates automatic cleanup when replacing or finishing a recurrent record
parameter with one direct scalar-element DynamicArray field.
`recur_owned_element_record_parameter_main.or` demonstrates the same record replacement model with automatic cleanup
for every initialized owned record element before descriptor deallocation.
`recur_trivial_choice_element_record_parameter_main.or` demonstrates recurrent record replacement and forwarding for a
DynamicArray whose scalar-payload choice elements require no element cleanup walk.
`recur_trivial_choice_element_record_fixed_array_parameter_main.or` composes the same descriptor-only cleanup through
fixed-array element replacement and forwarding.
`recur_owned_choice_element_record_parameter_main.or` demonstrates tag-sensitive per-element cleanup for a recurrent
record containing DynamicArray choice elements with owned DynamicArray payloads.
`recur_owned_record_payload_choice_element_main.or` demonstrates DynamicArray choice elements whose active payload is
a cleanup-bearing record, with recursive Buffer, Item, and Holder finalization.
`recur_owned_choice_payload_choice_element_main.or` demonstrates nested tag-sensitive cleanup when a DynamicArray
choice element carries another cleanup-bearing choice.
`recur_multiple_owned_choice_variants_element_main.or` demonstrates cleanup for two owned DynamicArray payload variants
through recurrent holder replacement and finalization.
`recur_heterogeneous_owned_choice_variants_element_main.or` demonstrates shared choice payload storage and cleanup for
a direct DynamicArray variant and a larger two-array record variant.
`recur_mixed_active_choice_elements_main.or` demonstrates one DynamicArray holding both heterogeneous active variants,
including descriptor growth and per-element cleanup dispatch after recurrent forwarding.
`recur_returned_mixed_choice_elements_main.or` demonstrates helper-result ownership transfer for a mixed choice array
into a recurrent Holder, with final cleanup deferred to the caller.
`recur_owned_choice_element_record_fixed_array_parameter_main.or` composes that nested cleanup through fixed-array
element replacement, transfer, forwarding, and index-order finalization.
`recur_two_owned_record_fields_main.or` demonstrates independent field transfer and deterministic cleanup for two
direct DynamicArray fields during record recurrence.
`recur_three_owned_record_fields_main.or` demonstrates that the same transfer and cleanup model scales without a
field-count limit.
`recur_nested_owned_record_fields_main.or` demonstrates nested field transfer and recursive record cleanup during
record recurrence.
`recur_nested_owned_choice_element_record_fields_main.or` composes nested record transfer with tag-sensitive cleanup
for DynamicArray choice elements that own DynamicArray payloads.
`recur_trivial_fixed_array_parameter_main.or` demonstrates replacement and forwarding of a trivial fixed-array parameter.
`recur_owned_fixed_array_parameter_main.or` demonstrates partial element transfer and recursive cleanup for an owned
fixed-array recurrence parameter.
`recur_owned_choice_parameter_main.or` demonstrates replacement, forwarding, and active-variant cleanup for a choice
with an owned dynamic-array payload.
`recur_nested_owned_choice_parameter_main.or` demonstrates the same ownership model through two choice tag levels.
`recur_owned_choice_record_parameter_main.or` demonstrates tag-sensitive cleanup through a recurrent record field.
`recur_owned_choice_record_fixed_array_parameter_main.or` composes that cleanup with fixed-array element transfer.
`recur_owned_choice_record_field_transfer_main.or` alternates partial choice-field transfer and sibling cleanup.
`recur_owned_choice_record_fixed_array_field_transfer_main.or` transfers fields through runtime and constant array
indices, explicitly typed immutable locals, and recurrent reconstruction.
`runtime_indexed_typed_local_distinct_roots_main.or` transfers owned projections through runtime indices from two
independent fixed-array roots and cleans both replaced roots before recurrence.
`runtime_indexed_typed_local_same_root_disjoint_main.or` transfers the same owned field from one fixed-array root
through two immutable indices whose compile-time values are provably unequal.
`runtime_indexed_typed_local_same_root_folded_main.or` derives those unequal indices through immutable UInt64
arithmetic before transferring the owned fields.
`runtime_indexed_typed_local_same_root_module_constants_main.or` uses resolved module UInt64 constants directly as
the two proven-disjoint runtime indices.
`runtime_indexed_typed_local_same_root_direct_folded_main.or` proves disjointness for two direct UInt64 arithmetic
index expressions without intermediate local bindings.
`runtime_indexed_typed_local_same_root_widened_constants_main.or` widens two UInt32 module constants explicitly to
UInt64 before proving the same-root indices disjoint.
`runtime_indexed_typed_local_same_root_narrow_local_arithmetic_main.or` preserves UInt32 arithmetic through immutable
locals before explicitly widening the proven-disjoint indices to UInt64.
`runtime_indexed_typed_local_same_root_contextual_literals_main.or` folds bare integer literals at a proven UInt32
sibling width before widening the resulting immutable indices to UInt64.
`recur_trivial_choice_parameter_main.or` demonstrates replacement and forwarding of a trivial choice parameter.
`dynamic_array_parameter_reads.or` demonstrates scalar `DynamicArray<UInt32>` parameter descriptor `.length()`,
checked indexing, iteration, and parameter cleanup on the default compiler path.
`dynamic_array_owned_parameter.or` demonstrates owned-element `DynamicArray<Payload>` parameter transfer,
descriptor `.length()`, descriptor `for` iteration with record-field reads, and compiler-derived element cleanup on the
default compiler path.
`ffi_fixed_parameters.or` demonstrates a finite C FFI contract with two explicit `Pointer<Byte>` parameters.
`ffi_aggregate_scalar_parameters.or` demonstrates a finite C FFI contract with an aggregate-derived scalar parameter.
`nested_pointer_aggregate_assignment.or` demonstrates nested pointer-backed aggregate assignment on records and fixed arrays.
`pointer_array_nested_assignment.or` demonstrates pointer-backed nested fixed-array assignment.
`pointer_record_field_assignment.or` demonstrates pointer-backed array-of-record field assignment.
`pointer_record_nested_addressing.or` demonstrates pointer-backed nested record and fixed-array addressing.
`local_record_aggregate_reassignment.or` demonstrates local record and fixed-array whole-value reassignment.
`local_record_field_assignment.or` demonstrates local array-of-record field assignment.
`local_record_nested_addressing.or` demonstrates record-value-backed nested field and index addressing.
`local_record_nested_record_addressing.or` demonstrates nested record-field addressing on local values.
`local_record_nested_record_assignment.or` demonstrates nested record-field and fixed-array assignment on a local value.
`local_aggregate_let.or` demonstrates immutable aggregate `let` bindings for records and fixed arrays.
`local_inferred_record_let.or` demonstrates an immutable record `let` inferred from a constructor and read through a field.
`local_inferred_nested_record_let.or` demonstrates nested immutable record field access from an inferred constructor binding.
`local_inferred_record_array_let.or` demonstrates array-field index access from an inferred record constructor binding.
`local_inferred_array_let.or` demonstrates an immutable fixed-array `let` whose type is inferred from explicit elements.
`local_dynamic_array_append.or` demonstrates local `DynamicArray<UInt32>` construction, append/grow, index read,
iteration, and cleanup on the default compiler path.
`local_dynamic_array_computed_for.or` demonstrates a computed same-owner `DynamicArray<UInt32>` `for` iterable with
final-use deallocation and descriptor finalization on the default compiler path.
`local_dynamic_array_nested_computed_for.or` demonstrates nested computed same-owner `DynamicArray<UInt32>` iteration
with append/grow, final-use deallocation, descriptor finalization, and executable `run` coverage.
`local_dynamic_array_owned_computed_for.or` demonstrates a computed same-owner `DynamicArray<Payload>` `for` iterable
with compiler-derived initialized-element cleanup before final-use deallocation and descriptor finalization.
`local_dynamic_array_owned_nested_computed_for.or` demonstrates the same owned-element cleanup proof over a nested
computed same-owner iterable.
`local_dynamic_array_owned_replacement.or` demonstrates local `DynamicArray<Payload>` indexed replacement with a
compiler-derived old-element cleanup before the new owned value is stored.
`local_null_safe_generic_aggregate.or` demonstrates null-safe access through a concrete generic record method returning
an aggregate, followed by explicit `switch` consumption of the resulting `Maybe<UInt32>`.
`local_result_choice_switch.or` demonstrates generic `Result<UInt32>` choice construction and explicit backend
`switch` payload consumption.
`local_result_distinct_choice_switch.or` demonstrates generic `Result<UInt32, Bool>` construction and explicit backend
`switch` payload consumption when variant payloads use distinct lowered LLVM types.
`local_result_distinct_record_choice_switch.or` demonstrates the same distinct-payload tagged buffer ABI for concrete
record payload variants.
`local_result_array_payload_choice_switch.or` demonstrates distinct-payload tagged buffer recovery for fixed-array
payloads containing records.
`local_result_multi_payload_choice_switch.or` demonstrates a fixed-arity choice variant payload aggregate recovered
through explicit `switch` payload bindings.
`local_result_multi_payload_choice_function_flow.or` demonstrates the same multi-payload choice ABI across function
returns, parameters, calls, and downstream `switch` payload recovery.
`local_result_multi_payload_choice_branch_flow.or` demonstrates multi-payload choice values produced by final
ternary and `switch` branches, then consumed through function calls and payload-pattern `switch` recovery.
`local_result_multi_payload_choice_reassignment.or` demonstrates mutable multi-payload choice reassignment across
`if` and `switch` branches before payload-pattern recovery.
`local_result_multi_payload_choice_record_field.or` demonstrates multi-payload choice values stored in record fields,
including record construction, field reassignment, and payload-pattern recovery through field access.
`local_result_multi_payload_choice_array_element.or` demonstrates multi-payload choice values stored in fixed-array
elements, including array literals, indexed assignment, calls, and payload-pattern recovery after indexed reads.
`local_result_multi_payload_choice_record_array.or` demonstrates multi-payload choice values in a record field that
contains a fixed array, including nested indexed field assignment and recovery after nested indexed reads.
`local_result_multi_payload_choice_array_record.or` demonstrates multi-payload choice values in fixed-array record
elements, including indexed record-field assignment and recovery through indexed field reads.
`local_result_multi_payload_choice_nested_array_record.or` demonstrates multi-payload choice values in nested
fixed-array record elements, including multi-level indexed field assignment and recovery through indexed field reads.
`local_inferred_nested_array_let.or` demonstrates a nested immutable fixed-array `let` inferred from explicit elements.
`local_inferred_array_record_let.or` demonstrates record-field access from an inferred fixed array of records.
`local_inferred_nested_mixed_let.or` demonstrates record-field access through an inferred record's fixed-array field.
`local_inferred_aggregate_reassignment.or` demonstrates whole-value reassignment of an inferred mutable aggregate.
`local_branch_aggregate_reassignment.or` demonstrates branch-local whole-value reassignment of a mutable aggregate.
`local_switch_aggregate_reassignment.or` demonstrates switch-local whole-value reassignment of a mutable aggregate.
`local_mutable_aggregate_path_read.or` demonstrates address-backed reads from mutable aggregate storage.
`local_branch_aggregate_field_assignment.or` demonstrates branch-local nested field assignment on a mutable aggregate.
`local_switch_aggregate_field_assignment.or` demonstrates switch-local nested field assignment on a mutable aggregate.
`local_branch_nested_array_assignment.or` demonstrates branch-local nested fixed-array element assignment.
`local_switch_nested_array_assignment.or` demonstrates switch-local nested fixed-array element assignment.
`local_helper_aggregate_access.or` demonstrates field and index access from helper-returned aggregates.
`local_aggregate_parameter_access.or` demonstrates field and index access from aggregate parameters.
`local_call_argument_aggregate_scalar.or` demonstrates aggregate-derived scalar operands passed as call arguments.
`local_return_container_aggregate_scalar.or` demonstrates aggregate-derived scalar operands used to build returned containers.
`local_nested_return_container_aggregate_scalar.or` demonstrates aggregate-derived scalar operands used to build nested returned containers.
`local_branch_return_container_aggregate_scalar.or` demonstrates branch-local returned containers built from aggregate-derived scalars.
`local_loop_return_container_aggregate_scalar.or` demonstrates loop-built returned containers from aggregate-derived scalars.
`local_control_flow_aggregate_scalar.or` demonstrates aggregate-derived scalar operands through final control flow.
`local_loop_aggregate_scalar.or` demonstrates aggregate-derived scalar operands through loop accumulation.
`local_guard_aggregate_scalar.or` demonstrates aggregate-derived scalar operands through guard early returns.
`local_defer_aggregate_scalar.or` demonstrates aggregate-derived scalar operands through deferred cleanup and returns.
`local_unsafe_aggregate_scalar.or` demonstrates aggregate-derived scalar operands from pointer-backed unsafe reads.
`local_method_aggregate_access.or` demonstrates field and index access from method-returned aggregates.
`local_record_method_aggregate_access.or` demonstrates field and index access from record-method-returned aggregates.
`local_member_receiver_method_aggregate_access.or` demonstrates aggregate access from member/index receiver methods.
`local_branch_inferred_aggregate_let.or` demonstrates branch-local inferred aggregate bindings in final `if` arms.
`local_nested_aggregate_let.or` demonstrates immutable aggregate `let` bindings for nested records and arrays.
`local_array_for.or` demonstrates non-literal fixed-array iteration over a local array value.
`local_record_array_for.or` demonstrates non-literal fixed-array iteration over a nested record-backed array.
`local_record_index_for.or` demonstrates non-literal fixed-array iteration over an indexed nested array source.
`local_record_index_field_for.or` demonstrates non-literal fixed-array iteration over an array in an indexed record field.
`view_descriptor_reads.or` demonstrates View descriptor `.length()`, checked indexing, exclusive indexed assignment,
named iteration, computed helper-returned View iteration, and method-returned View iteration through scalar and
member-derived receivers.
`local_ternary_array_for.or` demonstrates fixed-array iteration over a ternary-selected array.
`local_ternary_array_literal_for.or` demonstrates fixed-array iteration over ternary-selected array literals.
`local_ternary_record_array_literal_for.or` demonstrates fixed-array iteration over ternary-selected record array literals.
`local_generic_record_array_literal_for.or` demonstrates fixed-array iteration over inline generic-record constructor array literals.
`local_helper_array_for.or` demonstrates non-literal fixed-array iteration over an array returned by a helper function.
`local_method_array_for.or` demonstrates non-literal fixed-array iteration over an array returned by a method.
`local_record_method_array_for.or` demonstrates non-literal fixed-array iteration over an array returned by a record method.
`local_member_receiver_method_array_for.or` demonstrates method-returned array iteration through member and index receivers.
`concurrency_task_main.or` demonstrates a runnable `async main` that spawns and awaits a scalar task.
`concurrency_thread_main.or` demonstrates a runnable `main` that spawns and joins a scalar thread.
`concurrency_array_task_main.or` demonstrates a fixed-array value returned by a task.
`concurrency_array_thread_main.or` demonstrates a fixed-array value returned by a thread.
`concurrency_nested_array_task_main.or` demonstrates a nested fixed-array value returned by a task.
`concurrency_nested_array_thread_main.or` demonstrates a nested fixed-array value returned by a thread.
`concurrency_record_array_task_main.or` demonstrates a fixed array of records returned by a task.
`concurrency_record_array_thread_main.or` demonstrates a fixed array of records returned by a thread.
`concurrency_array_field_record_task_main.or` demonstrates an array-containing record returned by a task.
`concurrency_array_field_record_thread_main.or` demonstrates an array-containing record returned by a thread.
`concurrency_array_choice_task_main.or` demonstrates a fixed-array choice payload returned by a task.
`concurrency_array_choice_thread_main.or` demonstrates a fixed-array choice payload returned by a thread.
`concurrency_record_choice_task_main.or` demonstrates a named-record choice payload returned by a task.
`concurrency_record_choice_thread_main.or` demonstrates a named-record choice payload returned by a thread.
`concurrency_multi_payload_choice_task_main.or` demonstrates a fixed-arity multi-payload choice returned by a task.
`concurrency_multi_payload_choice_thread_main.or` demonstrates a fixed-arity multi-payload choice returned by a thread.
`concurrency_mixed_payload_choice_task_main.or` demonstrates a mixed-layout multi-payload choice returned by a task.
`concurrency_mixed_payload_choice_thread_main.or` demonstrates a mixed-layout multi-payload choice returned by a thread.
`concurrency_aggregate_scalar_choice_task_main.or` demonstrates aggregate-plus-scalar choice payloads returned by a task.
`concurrency_aggregate_scalar_choice_thread_main.or` demonstrates aggregate-plus-scalar choice payloads returned by a thread.
`concurrency_record_scalar_choice_task_main.or` demonstrates record-plus-scalar choice payloads returned by a task.
`concurrency_record_scalar_choice_thread_main.or` demonstrates record-plus-scalar choice payloads returned by a thread.
`concurrency_generic_choice_task_main.or` demonstrates a concrete generic multi-payload choice returned by a task.
`concurrency_generic_choice_thread_main.or` demonstrates a concrete generic multi-payload choice returned by a thread.
`concurrency_generic_aggregate_choice_task_main.or` demonstrates concrete generic record payloads returned by a task.
`concurrency_generic_aggregate_choice_thread_main.or` demonstrates concrete generic record payloads returned by a thread.
`concurrency_generic_array_choice_task_main.or` demonstrates concrete generic fixed-array payloads returned by a task.
`concurrency_generic_array_choice_thread_main.or` demonstrates concrete generic fixed-array payloads returned by a thread.
`concurrency_generic_nested_array_choice_task_main.or` demonstrates concrete generic nested-array payloads returned by a task.
`concurrency_generic_nested_array_choice_thread_main.or` demonstrates concrete generic nested-array payloads returned by a thread.
`concurrency_generic_array_field_record_choice_task_main.or` demonstrates concrete generic record payloads containing fixed arrays returned by a task.
`concurrency_generic_array_field_record_choice_thread_main.or` demonstrates concrete generic record payloads containing fixed arrays returned by a thread.
`concurrency_generic_record_array_choice_task_main.or` demonstrates concrete generic record-array payloads returned by a task.
`concurrency_generic_record_array_choice_thread_main.or` demonstrates concrete generic record-array payloads returned by a thread.
`concurrency_generic_record_array_field_record_choice_task_main.or` demonstrates concrete generic record payloads containing fixed arrays of records returned by a task.
`concurrency_generic_record_array_field_record_choice_thread_main.or` demonstrates concrete generic record payloads containing fixed arrays of records returned by a thread.
`concurrency_generic_nested_record_array_field_record_choice_task_main.or` demonstrates concrete generic record payloads containing nested fixed arrays of records returned by a task.
`concurrency_generic_nested_record_array_field_record_choice_thread_main.or` demonstrates concrete generic record payloads containing nested fixed arrays of records returned by a thread.
`concurrency_choice_task_main.or` demonstrates a scalar-payload choice returned by a task.
`concurrency_choice_thread_main.or` demonstrates a scalar-payload choice returned by a thread.
`concurrency_distinct_choice_task_main.or` demonstrates distinct scalar choice payload layouts returned by a task.
`concurrency_distinct_choice_thread_main.or` demonstrates distinct scalar choice payload layouts returned by a thread.
`concurrency_repeated_capture_task_main.or` demonstrates one outer binding reused by a task without duplicate capture storage.
`concurrency_repeated_capture_thread_main.or` demonstrates one outer binding reused by a thread without duplicate capture storage.
`concurrency_statement_body_task_main.or` demonstrates straight-line local statements inside a task body.
`concurrency_statement_body_thread_main.or` demonstrates straight-line local statements inside a thread body.
`concurrency_nested_task_main.or` demonstrates nested scalar tasks with transitive immutable capture and await.
`concurrency_nested_thread_main.or` demonstrates nested scalar threads with transitive immutable capture and join.
`concurrency_nested_local_capture_task_main.or` demonstrates an inner task capturing an outer-task local binding.
`concurrency_nested_local_capture_thread_main.or` demonstrates an inner thread capturing an outer-thread local binding.
`concurrency_mixed_task_in_thread_main.or` demonstrates a scalar task nested inside a thread.
`concurrency_mixed_thread_in_task_main.or` demonstrates a scalar thread nested inside a task.
`concurrency_nested_array_result_task_main.or` demonstrates a fixed-array result crossing two nested task boundaries.
`concurrency_nested_array_result_thread_main.or` demonstrates a fixed-array result crossing two nested thread boundaries.
`concurrency_nested_record_result_task_main.or` demonstrates a named-record result crossing two nested task boundaries.
`concurrency_nested_record_result_thread_main.or` demonstrates a named-record result crossing two nested thread boundaries.
`concurrency_nested_choice_result_task_main.or` demonstrates a scalar-payload choice crossing two nested task boundaries.
`concurrency_nested_choice_result_thread_main.or` demonstrates a scalar-payload choice crossing two nested thread boundaries.
`concurrency_nested_distinct_choice_result_task_main.or` demonstrates an erased distinct-layout choice crossing two nested task boundaries.
`concurrency_nested_distinct_choice_result_thread_main.or` demonstrates an erased distinct-layout choice crossing two nested thread boundaries.

The numbered `tour_*.or` files split `ORISON_TOUR.md` into focused examples:

| Example | Demonstrates | Current validation |
| --- | --- | --- |
| `dynamic_array_parameter_reads.or` | scalar `DynamicArray<UInt32>` parameter descriptor length, checked index reads, iteration, and cleanup | backend |
| `dynamic_array_owned_parameter.or` | owned-element `DynamicArray<Payload>` parameter transfer, descriptor `.length()`, descriptor `for` iteration with record-field reads, and compiler-derived element cleanup | backend |
| `ffi_aggregate_scalar_parameters.or` | C FFI with an aggregate-derived scalar fixed parameter | backend |
| `tour_01_packages_imports.or` | `package`, `import`, `from`, `as`, `type` | backend |
| `tour_02_records_choices.or` | visibility, `record`, `choice`, constructors, generics | backend |
| `tour_03_interfaces_methods.or` | `interface`, `implements`, `extend`, `this`, `This` | backend |
| `tour_04_generics_ownership.or` | generics, `where`, `shared`, `exclusive` | backend |
| `tour_05_bindings_operators.or` | `let`, `var`, assignment, arithmetic/modulo, negation, boolean, ternary, bitwise, shifts | backend |
| `tour_06_control_flow.or` | `guard`, `else`, `if`, `switch`, `default`, loops, `break`, `continue`, `defer` | backend |
| `tour_07_recursion.or` | recursion, explicit and implicit `return`, guaranteed tail calls, final-switch `recur` | backend |
| `tour_08_collections.or` | arrays, views, dynamic arrays, indexing | backend |
| `tour_09_ffi_printf.or` | C FFI, explicit `library "m"`, and `printf("Hello world from Orison!\\n")` | backend |
| `tour_10_unsafe_memory.or` | `const`, `unsafe`, pointers, raw and volatile access | backend |
| `tour_11_concurrency.or` | `async`, `await`, `task`, `thread` | backend |
| `concurrency_task_main.or` | runnable `async main`, `task`, and `await` | backend |
| `concurrency_thread_main.or` | runnable `main`, `thread`, and `.join()` | backend |
| `nested_pointer_aggregate_assignment.or` | nested pointer-backed aggregate assignment | backend |
| `pointer_array_nested_assignment.or` | pointer-backed nested fixed-array assignment | backend |
| `pointer_record_field_assignment.or` | pointer-backed array-of-record field assignment | backend |
| `pointer_record_nested_addressing.or` | pointer-backed nested record and array addressing | backend |
| `local_record_aggregate_reassignment.or` | local record and fixed-array reassignment | backend |
| `local_record_field_assignment.or` | local array-of-record field assignment | backend |
| `local_record_nested_addressing.or` | record-value-backed nested addressing | backend |
| `local_record_nested_record_addressing.or` | nested record-field addressing | backend |
| `local_record_nested_record_assignment.or` | nested record-field and array assignment | backend |
| `local_aggregate_let.or` | immutable aggregate `let` bindings | backend |
| `local_inferred_record_let.or` | inferred immutable record `let` field access | backend |
| `local_inferred_nested_record_let.or` | inferred nested immutable record `let` field access | backend |
| `local_inferred_record_array_let.or` | inferred immutable record array-field index access | backend |
| `local_inferred_array_let.or` | inferred immutable fixed-array `let` binding | backend |
| `local_dynamic_array_append.or` | local `DynamicArray<UInt32>` construction, append/grow, checked index read, iteration, and cleanup | backend |
| `local_dynamic_array_computed_for.or` | local computed same-owner `DynamicArray<UInt32>` `for` iteration with final-use cleanup | backend |
| `local_dynamic_array_nested_computed_for.or` | local nested computed same-owner `DynamicArray<UInt32>` iteration with append/grow and final-use cleanup | backend |
| `local_dynamic_array_owned_computed_for.or` | local computed same-owner `DynamicArray<Payload>` iteration with compiler-derived final-use element cleanup | backend |
| `local_dynamic_array_owned_nested_computed_for.or` | local nested computed same-owner `DynamicArray<Payload>` iteration with compiler-derived final-use element cleanup | backend |
| `local_dynamic_array_owned_replacement.or` | local `DynamicArray<Payload>` indexed replacement with compiler-derived old-element cleanup ordering | backend |
| `local_null_safe_generic_aggregate.or` | concrete generic null-safe aggregate-return method call plus explicit `Maybe<UInt32>` switch consumption | backend |
| `local_result_choice_switch.or` | generic `Result<UInt32>` construction plus explicit `switch` payload consumption | backend |
| `local_result_distinct_choice_switch.or` | generic `Result<UInt32, Bool>` construction plus distinct-payload `switch` consumption | backend |
| `local_result_distinct_record_choice_switch.or` | generic `Result<Payload, Flag>` construction plus distinct record-payload `switch` consumption | backend |
| `local_result_array_payload_choice_switch.or` | generic `Result<Array<Payload, 2>, Payload>` construction plus array-payload `switch` consumption | backend |
| `local_result_multi_payload_choice_switch.or` | generic `Result<UInt32>` construction plus fixed-arity multi-payload `switch` consumption | backend |
| `local_result_multi_payload_choice_function_flow.or` | generic `Result<UInt32>` multi-payload return/parameter flow plus downstream `switch` consumption | backend |
| `local_result_multi_payload_choice_branch_flow.or` | generic `Result<UInt32>` multi-payload ternary/switch branch production plus downstream consumption | backend |
| `local_result_multi_payload_choice_reassignment.or` | mutable generic `Result<UInt32>` multi-payload reassignment across `if`/`switch` branches plus downstream consumption | backend |
| `local_result_multi_payload_choice_record_field.or` | generic `Result<UInt32>` multi-payload record-field construction, field reassignment, and downstream field `switch` consumption | backend |
| `local_result_multi_payload_choice_array_element.or` | generic `Result<UInt32>` multi-payload fixed-array literals, indexed assignment, calls, and downstream indexed consumption | backend |
| `local_result_multi_payload_choice_record_array.or` | generic `Result<UInt32>` multi-payload record-held fixed arrays, nested indexed assignment, and downstream nested indexed consumption | backend |
| `local_result_multi_payload_choice_array_record.or` | generic `Result<UInt32>` multi-payload fixed-array record elements, indexed field assignment, and downstream indexed field consumption | backend |
| `local_result_multi_payload_choice_nested_array_record.or` | generic `Result<UInt32>` multi-payload nested fixed-array record elements, multi-level indexed field assignment, and downstream indexed field consumption | backend |
| `local_inferred_nested_array_let.or` | inferred nested immutable fixed-array `let` binding | backend |
| `local_inferred_array_record_let.or` | inferred immutable array-of-record field access | backend |
| `local_inferred_nested_mixed_let.or` | inferred immutable record-field/array-index/record-field access | backend |
| `local_inferred_aggregate_reassignment.or` | inferred mutable aggregate reassignment followed by field/index access | backend |
| `local_branch_aggregate_reassignment.or` | branch-local mutable aggregate reassignment followed by field/index access | backend |
| `local_switch_aggregate_reassignment.or` | switch-local mutable aggregate reassignment followed by field/index access | backend |
| `local_mutable_aggregate_path_read.or` | address-backed reads from mutable aggregate storage | backend |
| `local_branch_aggregate_field_assignment.or` | branch-local mutable aggregate field assignment followed by field/index access | backend |
| `local_switch_aggregate_field_assignment.or` | switch-local mutable aggregate field assignment followed by field/index access | backend |
| `local_branch_nested_array_assignment.or` | branch-local nested fixed-array element assignment followed by index access | backend |
| `local_switch_nested_array_assignment.or` | switch-local nested fixed-array element assignment followed by index access | backend |
| `local_helper_aggregate_access.or` | helper-returned aggregate field/index access | backend |
| `local_aggregate_parameter_access.or` | aggregate parameter field/index access | backend |
| `local_call_argument_aggregate_scalar.or` | aggregate-derived scalar operands passed as call arguments | backend |
| `local_return_container_aggregate_scalar.or` | aggregate-derived scalar operands used to build returned containers | backend |
| `local_nested_return_container_aggregate_scalar.or` | aggregate-derived scalar operands used to build nested returned containers | backend |
| `local_branch_return_container_aggregate_scalar.or` | branch-local returned containers built from aggregate-derived scalars | backend |
| `local_loop_return_container_aggregate_scalar.or` | loop-built returned containers from aggregate-derived scalars | backend |
| `local_control_flow_aggregate_scalar.or` | aggregate-derived scalar operands through final control flow | backend |
| `local_loop_aggregate_scalar.or` | aggregate-derived scalar operands through loop accumulation | backend |
| `local_guard_aggregate_scalar.or` | aggregate-derived scalar operands through guard early returns | backend |
| `local_defer_aggregate_scalar.or` | aggregate-derived scalar operands through deferred cleanup and returns | backend |
| `local_unsafe_aggregate_scalar.or` | aggregate-derived scalar operands from pointer-backed unsafe reads | backend |
| `local_method_aggregate_access.or` | method-returned aggregate field/index access | backend |
| `local_record_method_aggregate_access.or` | record-method-returned aggregate field/index access | backend |
| `local_member_receiver_method_aggregate_access.or` | member/index receiver method-returned aggregate access | backend |
| `exclusive_receiver_field_assignment_main.or` | caller-visible record field mutation through `exclusive This` | backend |
| `exclusive_receiver_projection_assignment_main.or` | exclusive receiver mutation through member/fixed-array projections | backend |
| `exclusive_receiver_dynamic_array_element_main.or` | exclusive receiver mutation through a checked DynamicArray element projection | backend |
| `exclusive_receiver_dynamic_array_element_out_of_bounds_main.or` | DynamicArray exclusive receiver bounds failure | backend |
| `exclusive_receiver_nested_dynamic_array_projection_main.or` | exclusive receiver mutation through nested DynamicArray and fixed-array projections | backend |
| `exclusive_receiver_nested_dynamic_array_outer_out_of_bounds_main.or` | nested exclusive receiver DynamicArray bounds failure | backend |
| `exclusive_receiver_nested_dynamic_array_inner_out_of_bounds_main.or` | nested exclusive receiver fixed-array bounds failure | backend |
| `shared_receiver_dynamic_array_element_main.or` | shared pointer borrow from an owned DynamicArray element and a temporary record | backend |
| `shared_receiver_dynamic_array_element_out_of_bounds_main.or` | shared DynamicArray element receiver bounds failure | backend |
| `local_branch_inferred_aggregate_let.or` | branch-local inferred immutable aggregate `let` bindings | backend |
| `local_nested_aggregate_let.or` | immutable nested aggregate `let` bindings | backend |
| `local_array_for.or` | non-literal fixed-array iteration | backend |
| `local_record_array_for.or` | nested record-backed fixed-array iteration | backend |
| `local_record_index_for.or` | indexed nested fixed-array iteration | backend |
| `local_record_index_field_for.or` | indexed record-field fixed-array iteration | backend |
| `view_descriptor_reads.or` | `shared.View<T>`/`exclusive.View<T>` descriptor length, checked index reads, exclusive indexed assignment, named iteration, computed helper-returned View iteration, and method-returned View iteration through scalar and member-derived receivers | backend |
| `local_ternary_array_for.or` | ternary-selected fixed-array iteration | backend |
| `local_ternary_array_literal_for.or` | ternary-selected fixed-array literal iteration | backend |
| `local_ternary_record_array_literal_for.or` | ternary-selected record array literal iteration | backend |
| `local_generic_record_array_literal_for.or` | inline generic-record constructor array literal iteration | backend |
| `local_helper_array_for.or` | helper-returned fixed-array iteration | backend |
| `local_method_array_for.or` | method-returned fixed-array iteration | backend |
| `local_record_method_array_for.or` | record-method-returned fixed-array iteration | backend |
| `local_member_receiver_method_array_for.or` | member/index receiver method-returned fixed-array iteration | backend |

"Frontend" means the source must parse and pass the current semantic checks. It does not imply LLVM lowering support.
"Backend" means object emission succeeds, which also exercises parsing and semantic checks. The example smoke test
enforces these levels so an example cannot silently drift out of sync with the compiler.

## Canonical Compiler Pipeline Demos

Use `minimal.or` for the smallest compile/link/run demonstration.

Use `local_record_field_assignment.or` and `pointer_record_field_assignment.or` for aggregate-assignment pipeline
coverage. Use `local_dynamic_array_append.or` for the local growable-sequence pipeline. Use
`local_dynamic_array_computed_for.or` and `local_dynamic_array_nested_computed_for.or` for computed same-owner
growable-sequence iteration with final-use cleanup. Use
`local_dynamic_array_owned_computed_for.or` and `local_dynamic_array_owned_nested_computed_for.or` for owned-element
computed-loop final-use cleanup ordering. Use
`local_dynamic_array_owned_replacement.or` for owned-element replacement cleanup ordering. Use
`dynamic_array_parameter_reads.or` for scalar growable-sequence parameter descriptor coverage. Use
`dynamic_array_owned_parameter.or` for owned growable-sequence parameter length, descriptor iteration with
record-field reads, transfer, and callee cleanup coverage. Use
`local_null_safe_generic_aggregate.or` for concrete generic null-safe aggregate-return lowering through explicit
`Maybe` consumption. Use `concurrency_task_main.or` and `concurrency_thread_main.or` for task/thread pipeline
coverage. The canonical pipeline smoke pins those files through `--emit-llvm`, `--emit-object`, `run`, and retained
`--build` executable paths. The focused minimal demo smoke owns the full `minimal.or` compile/link/run workflow.

Run only these canonical pipeline demos with:

```sh
ctest --test-dir build -j 16 --output-on-failure -L canonical_pipeline
```

Run the backend demo with:

```sh
build/tools/orisonc/orisonc run examples/minimal.or
```

Run the concurrency runtime demo with:

```sh
build/tools/orisonc/orisonc run examples/concurrency_task_main.or
build/tools/orisonc/orisonc run examples/concurrency_thread_main.or
```

The task example spawns and awaits a scalar runtime task. The thread example spawns and joins a scalar OS thread.
Both exit with status `0`.

Run the C FFI demo with:

```sh
build/tools/orisonc/orisonc run examples/tour_09_ffi_printf.or
```

It prints `Hello world from Orison!`. Its exit status is the value returned by `printf`.

Run the fixed-parameter FFI demo with:

```sh
build/tools/orisonc/orisonc run examples/ffi_fixed_parameters.or
```

It calls `strcmp` with exactly two statically checked arguments and exits with status `0`.

Run the aggregate-derived scalar FFI demo with:

```sh
build/tools/orisonc/orisonc run examples/ffi_aggregate_scalar_parameters.or
```

It calls a fixed-parameter `printf` adapter where the value argument comes from an aggregate.

Run the View descriptor read demo with:

```sh
build/tools/orisonc/orisonc --emit-object examples/view_descriptor_reads.or -o build/view_descriptor_reads.o
build/tools/orisonc/orisonc --build examples/view_descriptor_reads.or -o build/view_descriptor_reads
```

It validates `shared.View<T>`/`exclusive.View<T>` descriptor `.length()`, checked indexing, exclusive indexed
assignment, and iteration.

Run the local DynamicArray demo with:

```sh
build/tools/orisonc/orisonc run examples/local_dynamic_array_append.or
```

It validates local `DynamicArray<UInt32>` construction, append/grow, checked indexing, iteration, and cleanup on the
default compiler path.

Run the scalar DynamicArray parameter demo with:

```sh
build/tools/orisonc/orisonc --emit-llvm examples/dynamic_array_parameter_reads.or
```

It validates scalar `DynamicArray<UInt32>` parameter descriptors, cleanup, `.length()`, checked indexing, and
descriptor iteration on the default compiler path.

Run the nested aggregate assignment demo with:

```sh
build/tools/orisonc/orisonc run examples/nested_pointer_aggregate_assignment.or
```

It returns `0` after exercising nested pointer-backed aggregate assignment through a small local record demo.

Run the pointer-backed nested fixed-array assignment demo with:

```sh
build/tools/orisonc/orisonc run examples/pointer_array_nested_assignment.or
```

It returns `0` after lowering `pointer.rows[index][inner] = value` through a pointer-backed aggregate path.

Run the pointer-backed array-of-record field assignment demo with:

```sh
build/tools/orisonc/orisonc run examples/pointer_record_field_assignment.or
```

It returns `0` after lowering `pointer.entries[index].status = value` through a pointer-backed aggregate path.

Run the pointer-backed nested addressing demo with:

```sh
build/tools/orisonc/orisonc run examples/pointer_record_nested_addressing.or
```

It returns `0` after lowering `address_of(pointer.entries[index].status)` and
`address_of(pointer.rows[index][inner])` through pointer-backed aggregate paths.

Run the local aggregate reassignment demo with:

```sh
build/tools/orisonc/orisonc run examples/local_record_aggregate_reassignment.or
```

It returns `0` after exercising whole-value record and fixed-array reassignment.

Run the local array-of-record field assignment demo with:

```sh
build/tools/orisonc/orisonc run examples/local_record_field_assignment.or
```

It returns `0` after lowering `local.entries[index].status = value` through a mutable-local aggregate path.

Run the local nested addressing demo with:

```sh
build/tools/orisonc/orisonc run examples/local_record_nested_addressing.or
```

It returns `0` after compiling local record-backed nested address calculations.

Run the local nested record demo with:

```sh
build/tools/orisonc/orisonc run examples/local_record_nested_record_addressing.or
```

It returns `0` after compiling local nested record-field addresses.

Run the local nested record assignment demo with:

```sh
build/tools/orisonc/orisonc run examples/local_record_nested_record_assignment.or
```

It returns `0` after exercising nested record-field and fixed-array assignment on a local value.

Run the immutable aggregate `let` demo with:

```sh
build/tools/orisonc/orisonc run examples/local_aggregate_let.or
```

It returns `0` after lowering immutable aggregate bindings for a record and a fixed array.

Run the inferred immutable record `let` field-access demo with:

```sh
build/tools/orisonc/orisonc run examples/local_inferred_record_let.or
```

It returns `0` after lowering an unannotated record-constructor `let` and extracting one of its fields.

Run the inferred nested immutable record `let` field-access demo with:

```sh
build/tools/orisonc/orisonc run examples/local_inferred_nested_record_let.or
```

It returns `0` after lowering an unannotated nested record-constructor `let` and extracting a nested field.

Run the inferred immutable record array-field index demo with:

```sh
build/tools/orisonc/orisonc run examples/local_inferred_record_array_let.or
```

It returns `0` after lowering an unannotated record-constructor `let` and extracting an indexed array field element.

Run the inferred immutable fixed-array `let` demo with:

```sh
build/tools/orisonc/orisonc run examples/local_inferred_array_let.or
```

It returns `0` after lowering an unannotated fixed-array `let` whose element types are explicit.

Run the inferred nested immutable fixed-array `let` demo with:

```sh
build/tools/orisonc/orisonc run examples/local_inferred_nested_array_let.or
```

It returns `0` after lowering an unannotated nested fixed-array `let` whose leaf element types are explicit.

Run the inferred immutable array-of-record field-access demo with:

```sh
build/tools/orisonc/orisonc run examples/local_inferred_array_record_let.or
```

It returns `0` after lowering an unannotated fixed array of records and extracting a field from an indexed element.

Run the inferred nested mixed aggregate `let` demo with:

```sh
build/tools/orisonc/orisonc run examples/local_inferred_nested_mixed_let.or
```

It returns `0` after lowering an unannotated record with a fixed array of records and extracting a nested field.

Run the inferred mutable aggregate reassignment demo with:

```sh
build/tools/orisonc/orisonc run examples/local_inferred_aggregate_reassignment.or
```

It returns `0` after whole-value reassignment of an inferred mutable aggregate and later nested field/index access.

Run the branch-local mutable aggregate reassignment demo with:

```sh
build/tools/orisonc/orisonc run examples/local_branch_aggregate_reassignment.or
```

It returns `0` after branch-local whole-value reassignment and later nested field/index access.

Run the switch-local mutable aggregate reassignment demo with:

```sh
build/tools/orisonc/orisonc run examples/local_switch_aggregate_reassignment.or
```

It returns `0` after switch-local whole-value reassignment and later nested field/index access.

Run the mutable aggregate path-read demo with:

```sh
build/tools/orisonc/orisonc run examples/local_mutable_aggregate_path_read.or
```

It returns `0` after lowering nested mutable aggregate reads through storage-derived element addresses.

Run the branch-local mutable aggregate field-assignment demo with:

```sh
build/tools/orisonc/orisonc run examples/local_branch_aggregate_field_assignment.or
```

It returns `0` after branch-local nested field assignment and later nested field/index access.

Run the switch-local mutable aggregate field-assignment demo with:

```sh
build/tools/orisonc/orisonc run examples/local_switch_aggregate_field_assignment.or
```

It returns `0` after switch-local nested field assignment and later nested field/index access.

Run the branch-local nested fixed-array assignment demo with:

```sh
build/tools/orisonc/orisonc run examples/local_branch_nested_array_assignment.or
```

It returns `0` after branch-local nested fixed-array element assignment and later nested index access.

Run the switch-local nested fixed-array assignment demo with:

```sh
build/tools/orisonc/orisonc run examples/local_switch_nested_array_assignment.or
```

It returns `0` after switch-local nested fixed-array element assignment and later nested index access.

Run the helper-returned aggregate access demo with:

```sh
build/tools/orisonc/orisonc run examples/local_helper_aggregate_access.or
```

It returns `0` after field and index access from helper-returned aggregates.

Run the aggregate parameter access demo with:

```sh
build/tools/orisonc/orisonc run examples/local_aggregate_parameter_access.or
```

It returns `0` after field and index access from aggregate parameters in functions and methods.

Run the aggregate-derived scalar call-argument demo with:

```sh
build/tools/orisonc/orisonc run examples/local_call_argument_aggregate_scalar.or
```

It returns `0` after passing aggregate-derived scalar operands directly to plain and member calls.

Run the aggregate-derived scalar return-container demo with:

```sh
build/tools/orisonc/orisonc run examples/local_return_container_aggregate_scalar.or
```

It returns `0` after building returned record and fixed-array containers from aggregate-derived scalar operands.

Run the aggregate-derived scalar nested return-container demo with:

```sh
build/tools/orisonc/orisonc run examples/local_nested_return_container_aggregate_scalar.or
```

It returns `0` after building returned record-with-array and nested fixed-array containers from aggregate-derived scalars.

Run the aggregate-derived scalar branch return-container demo with:

```sh
build/tools/orisonc/orisonc run examples/local_branch_return_container_aggregate_scalar.or
```

It returns `0` after final `if` and `switch` arms build returned containers from aggregate-derived scalars.

Run the aggregate-derived scalar loop return-container demo with:

```sh
build/tools/orisonc/orisonc run examples/local_loop_return_container_aggregate_scalar.or
```

It returns `0` after dynamic-index `while` and `for` accumulation feed returned record and fixed-array containers.

Run the aggregate-derived scalar control-flow demo with:

```sh
build/tools/orisonc/orisonc run examples/local_control_flow_aggregate_scalar.or
```

It returns `0` after merging aggregate-derived scalar arithmetic through final `if` and `switch` expressions.

Run the aggregate-derived scalar loop demo with:

```sh
build/tools/orisonc/orisonc run examples/local_loop_aggregate_scalar.or
```

It returns `0` after accumulating aggregate-derived scalar values through `while` and `for` loop bodies.

Run the aggregate-derived scalar guard demo with:

```sh
build/tools/orisonc/orisonc run examples/local_guard_aggregate_scalar.or
```

It returns `0` after using aggregate-derived scalar values in guard conditions, early returns, and the final expression.

Run the aggregate-derived scalar defer demo with:

```sh
build/tools/orisonc/orisonc run examples/local_defer_aggregate_scalar.or
```

It returns `0` after replaying deferred cleanup that consumes aggregate-derived scalar values before returns.

Run the aggregate-derived scalar unsafe-read demo with:

```sh
build/tools/orisonc/orisonc run examples/local_unsafe_aggregate_scalar.or
```

It returns `0` after an `unsafe` block reads pointer-backed aggregate fields and combines the scalar values.

Run the method-returned aggregate access demo with:

```sh
build/tools/orisonc/orisonc run examples/local_method_aggregate_access.or
```

It returns `0` after field and index access from method-returned aggregates.

Run the record-method-returned aggregate access demo with:

```sh
build/tools/orisonc/orisonc run examples/local_record_method_aggregate_access.or
```

It returns `0` after field and index access from record-method-returned aggregates.

Run the member/index receiver method-returned aggregate access demo with:

```sh
build/tools/orisonc/orisonc run examples/local_member_receiver_method_aggregate_access.or
```

It returns `0` after aggregate access from methods called through member and index receivers.

Run the branch-local inferred aggregate `let` demo with:

```sh
build/tools/orisonc/orisonc run examples/local_branch_inferred_aggregate_let.or
```

It returns `0` after lowering branch-local inferred aggregate bindings in final `if` arms.

Run the nested immutable aggregate `let` demo with:

```sh
build/tools/orisonc/orisonc run examples/local_nested_aggregate_let.or
```

It returns `0` after lowering immutable aggregate bindings for nested records and arrays.

Run the named-array `for` demo with:

```sh
build/tools/orisonc/orisonc run examples/local_array_for.or
```

It returns `0` after lowering a `for` loop over a local fixed-size array value.

Run the nested record-backed array `for` demo with:

```sh
build/tools/orisonc/orisonc run examples/local_record_array_for.or
```

It returns `0` after lowering a `for` loop over a fixed-size array stored inside a local record value.

Run the indexed nested array `for` demo with:

```sh
build/tools/orisonc/orisonc run examples/local_record_index_for.or
```

It returns `0` after lowering a `for` loop over a fixed-size array reached through an array index.

Run the indexed record-field `for` demo with:

```sh
build/tools/orisonc/orisonc run examples/local_record_index_field_for.or
```

It returns `0` after lowering a `for` loop over a fixed-size array reached through an indexed record field.

Run the inline generic-record constructor array literal `for` demo with:

```sh
build/tools/orisonc/orisonc run examples/local_generic_record_array_literal_for.or
```

It returns `0` after lowering a `for` loop over an inline fixed-size array of `Box<UInt32>` constructor values.

Run the helper-returned array `for` demo with:

```sh
build/tools/orisonc/orisonc run examples/local_helper_array_for.or
```

It returns `0` after lowering a `for` loop over a fixed-size array returned by a helper function.

Run the method-returned array `for` demo with:

```sh
build/tools/orisonc/orisonc run examples/local_method_array_for.or
```

It returns `0` after lowering a `for` loop over a fixed-size array returned by a method.

Run the record-method-returned array `for` demo with:

```sh
build/tools/orisonc/orisonc run examples/local_record_method_array_for.or
```

It returns `0` after lowering a `for` loop over a fixed-size array returned by a record receiver method.

Run the member/index receiver method-returned array `for` demo with:

```sh
build/tools/orisonc/orisonc run examples/local_member_receiver_method_array_for.or
```

It returns `0` after lowering `for` loops over fixed-size arrays returned by methods called through member and index receivers.
