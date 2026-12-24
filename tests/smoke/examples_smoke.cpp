#include "computed_dynamic_array_audit_expectations.hpp"

#include "orison/pipeline/compile_pipeline.hpp"
#include "orison/lowering/llvm_object_emitter.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <unistd.h>

namespace smoke = orison::tests::smoke;

namespace {

auto find_owned_cleanup_ir(
    std::string const& ir,
    std::string_view operation,
    std::string_view source_type_name,
    std::string_view arguments,
    std::size_t after = 0
) -> std::size_t {
    auto const symbol = std::string {operation} + " @__orison_owned_cleanup." +
        std::string {source_type_name} + ".";
    auto candidate = ir.find(symbol, after);
    while (candidate != std::string::npos) {
        auto const actual_arguments = ir.find("(ptr ", candidate + symbol.size());
        if (actual_arguments != std::string::npos &&
            ir.compare(actual_arguments, arguments.size(), arguments) == 0) {
            return candidate;
        }
        candidate = ir.find(symbol, candidate + 1);
    }
    return std::string::npos;
}

}

auto main() -> int {
    auto original_temp_root = std::filesystem::temp_directory_path();
    auto smoke_temp_root =
        original_temp_root / ("orison_examples_smoke_" + std::to_string(static_cast<long long>(::getpid())));
    std::filesystem::remove_all(smoke_temp_root);
    std::filesystem::create_directories(smoke_temp_root);
    auto smoke_temp_root_text = smoke_temp_root.string();
    assert(::setenv("TMPDIR", smoke_temp_root_text.c_str(), 1) == 0);

    auto examples = std::filesystem::path(ORISON_SOURCE_DIR) / "examples";
    orison::pipeline::CompilePipeline pipeline;
    constexpr auto backend_examples = std::array<std::string_view, 199> {
        "concurrency_array_choice_task_main.or",
        "concurrency_array_choice_thread_main.or",
        "concurrency_array_task_main.or",
        "concurrency_array_thread_main.or",
        "concurrency_array_field_record_task_main.or",
        "concurrency_array_field_record_thread_main.or",
        "concurrency_nested_array_task_main.or",
        "concurrency_nested_array_thread_main.or",
        "concurrency_nested_array_result_task_main.or",
        "concurrency_nested_array_result_thread_main.or",
        "concurrency_nested_choice_result_task_main.or",
        "concurrency_nested_choice_result_thread_main.or",
        "concurrency_nested_distinct_choice_result_task_main.or",
        "concurrency_nested_distinct_choice_result_thread_main.or",
        "concurrency_nested_local_capture_task_main.or",
        "concurrency_nested_local_capture_thread_main.or",
        "concurrency_nested_record_result_task_main.or",
        "concurrency_nested_record_result_thread_main.or",
        "concurrency_nested_task_main.or",
        "concurrency_nested_thread_main.or",
        "concurrency_record_array_task_main.or",
        "concurrency_record_array_thread_main.or",
        "concurrency_record_choice_task_main.or",
        "concurrency_record_choice_thread_main.or",
        "concurrency_multi_payload_choice_task_main.or",
        "concurrency_multi_payload_choice_thread_main.or",
        "concurrency_mixed_payload_choice_task_main.or",
        "concurrency_mixed_payload_choice_thread_main.or",
        "concurrency_mixed_task_in_thread_main.or",
        "concurrency_mixed_thread_in_task_main.or",
        "concurrency_aggregate_scalar_choice_task_main.or",
        "concurrency_aggregate_scalar_choice_thread_main.or",
        "concurrency_record_scalar_choice_task_main.or",
        "concurrency_record_scalar_choice_thread_main.or",
        "concurrency_generic_choice_task_main.or",
        "concurrency_generic_choice_thread_main.or",
        "concurrency_generic_aggregate_choice_task_main.or",
        "concurrency_generic_aggregate_choice_thread_main.or",
        "concurrency_generic_array_choice_task_main.or",
        "concurrency_generic_array_choice_thread_main.or",
        "concurrency_generic_nested_array_choice_task_main.or",
        "concurrency_generic_nested_array_choice_thread_main.or",
        "concurrency_generic_array_field_record_choice_task_main.or",
        "concurrency_generic_array_field_record_choice_thread_main.or",
        "concurrency_generic_record_array_choice_task_main.or",
        "concurrency_generic_record_array_choice_thread_main.or",
        "concurrency_generic_record_array_field_record_choice_task_main.or",
        "concurrency_generic_record_array_field_record_choice_thread_main.or",
        "concurrency_generic_nested_record_array_field_record_choice_task_main.or",
        "concurrency_generic_nested_record_array_field_record_choice_thread_main.or",
        "concurrency_choice_task_main.or",
        "concurrency_choice_thread_main.or",
        "concurrency_distinct_choice_task_main.or",
        "concurrency_distinct_choice_thread_main.or",
        "concurrency_record_task_main.or",
        "concurrency_record_thread_main.or",
        "concurrency_repeated_capture_task_main.or",
        "concurrency_repeated_capture_thread_main.or",
        "concurrency_statement_body_task_main.or",
        "concurrency_statement_body_thread_main.or",
        "concurrency_task_main.or",
        "concurrency_thread_main.or",
        "dynamic_array_owned_parameter.or",
        "dynamic_array_parameter_reads.or",
        "ffi_aggregate_scalar_parameters.or",
        "ffi_fixed_parameters.or",
        "local_helper_array_for.or",
        "local_ternary_array_for.or",
        "local_ternary_array_literal_for.or",
        "local_ternary_record_array_literal_for.or",
        "local_array_for.or",
        "local_aggregate_let.or",
        "local_inferred_record_let.or",
        "local_inferred_nested_record_let.or",
        "local_inferred_record_array_let.or",
        "local_inferred_array_let.or",
        "local_dynamic_array_append.or",
        "local_dynamic_array_computed_for.or",
        "local_dynamic_array_nested_computed_for.or",
        "local_dynamic_array_owned_computed_for.or",
        "local_dynamic_array_owned_nested_computed_for.or",
        "local_null_safe_generic_aggregate.or",
        "local_result_choice_switch.or",
        "local_result_distinct_choice_switch.or",
        "local_result_distinct_record_choice_switch.or",
        "local_result_array_payload_choice_switch.or",
        "local_result_multi_payload_choice_switch.or",
        "local_result_multi_payload_choice_function_flow.or",
        "local_result_multi_payload_choice_branch_flow.or",
        "local_result_multi_payload_choice_reassignment.or",
        "local_result_multi_payload_choice_record_field.or",
        "local_result_multi_payload_choice_array_element.or",
        "local_result_multi_payload_choice_record_array.or",
        "local_result_multi_payload_choice_array_record.or",
        "local_result_multi_payload_choice_nested_array_record.or",
        "local_inferred_nested_array_let.or",
        "local_inferred_array_record_let.or",
        "local_inferred_nested_mixed_let.or",
        "local_inferred_aggregate_reassignment.or",
        "local_branch_aggregate_reassignment.or",
        "local_switch_aggregate_reassignment.or",
        "local_mutable_aggregate_path_read.or",
        "local_branch_aggregate_field_assignment.or",
        "local_switch_aggregate_field_assignment.or",
        "local_branch_nested_array_assignment.or",
        "local_switch_nested_array_assignment.or",
        "exclusive_receiver_field_assignment_main.or",
        "exclusive_receiver_projection_assignment_main.or",
        "exclusive_receiver_dynamic_array_element_main.or",
        "exclusive_receiver_dynamic_array_element_out_of_bounds_main.or",
        "exclusive_receiver_nested_dynamic_array_projection_main.or",
        "exclusive_receiver_nested_dynamic_array_outer_out_of_bounds_main.or",
        "exclusive_receiver_nested_dynamic_array_inner_out_of_bounds_main.or",
        "shared_receiver_dynamic_array_element_main.or",
        "shared_receiver_dynamic_array_element_out_of_bounds_main.or",
        "local_helper_aggregate_access.or",
        "local_aggregate_parameter_access.or",
        "local_call_argument_aggregate_scalar.or",
        "local_return_container_aggregate_scalar.or",
        "local_nested_return_container_aggregate_scalar.or",
        "local_branch_return_container_aggregate_scalar.or",
        "local_loop_return_container_aggregate_scalar.or",
        "local_control_flow_aggregate_scalar.or",
        "local_loop_aggregate_scalar.or",
        "local_guard_aggregate_scalar.or",
        "local_defer_aggregate_scalar.or",
        "local_unsafe_aggregate_scalar.or",
        "local_method_aggregate_access.or",
        "local_record_method_aggregate_access.or",
        "local_member_receiver_method_aggregate_access.or",
        "local_branch_inferred_aggregate_let.or",
        "local_nested_aggregate_let.or",
        "local_record_array_for.or",
        "local_record_aggregate_reassignment.or",
        "local_record_field_assignment.or",
        "local_record_index_for.or",
        "local_record_index_field_for.or",
        "local_member_receiver_method_array_for.or",
        "local_method_array_for.or",
        "local_record_method_array_for.or",
        "local_record_nested_addressing.or",
        "local_record_nested_record_addressing.or",
        "local_record_nested_record_assignment.or",
        "recur_dynamic_array_cleanup_main.or",
        "recur_local_and_parameter_cleanup_main.or",
        "recur_multiple_dynamic_array_cleanup_main.or",
        "recur_multiple_owned_parameters_main.or",
        "recur_nested_owned_choice_element_record_fields_main.or",
        "recur_nested_owned_choice_parameter_main.or",
        "recur_owned_choice_element_record_fixed_array_parameter_main.or",
        "recur_owned_choice_element_record_parameter_main.or",
        "recur_owned_dynamic_array_cleanup_main.or",
        "recur_owned_choice_parameter_main.or",
        "recur_owned_choice_record_field_transfer_main.or",
        "recur_owned_choice_record_fixed_array_field_transfer_main.or",
        "runtime_indexed_typed_local_distinct_roots_main.or",
        "runtime_indexed_typed_local_same_root_disjoint_main.or",
        "runtime_indexed_typed_local_same_root_contextual_literals_main.or",
        "runtime_indexed_typed_local_same_root_direct_folded_main.or",
        "runtime_indexed_typed_local_same_root_folded_main.or",
        "runtime_indexed_typed_local_same_root_module_constants_main.or",
        "runtime_indexed_typed_local_same_root_narrow_local_arithmetic_main.or",
        "runtime_indexed_typed_local_same_root_widened_constants_main.or",
        "recur_heterogeneous_owned_choice_variants_element_main.or",
        "recur_mixed_active_choice_elements_main.or",
        "recur_multiple_owned_choice_variants_element_main.or",
        "recur_owned_choice_record_fixed_array_parameter_main.or",
        "recur_owned_choice_record_parameter_main.or",
        "recur_owned_parameter_nested_edges_main.or",
        "recur_owned_parameter_replacement_main.or",
        "recur_owned_choice_payload_choice_element_main.or",
        "recur_owned_record_payload_choice_element_main.or",
        "recur_returned_mixed_choice_elements_main.or",
        "recur_trivial_choice_element_record_fixed_array_parameter_main.or",
        "recur_trivial_choice_element_record_parameter_main.or",
        "recur_trivial_choice_parameter_main.or",
        "recur_trivial_fixed_array_parameter_main.or",
        "recur_trivial_record_parameter_main.or",
        "recur_scalar_deep_nested_main.or",
        "recur_scalar_if_main.or",
        "recur_scalar_main.or",
        "recur_scalar_multistatement_main.or",
        "recur_scalar_multiple_main.or",
        "recur_scalar_nested_main.or",
        "tour_01_packages_imports.or",
        "tour_02_records_choices.or",
        "tour_03_interfaces_methods.or",
        "tour_04_generics_ownership.or",
        "tour_05_bindings_operators.or",
        "tour_06_control_flow.or",
        "tour_07_recursion.or",
        "tour_08_collections.or",
        "tour_10_unsafe_memory.or",
        "nested_pointer_aggregate_assignment.or",
        "pointer_array_nested_assignment.or",
        "pointer_record_field_assignment.or",
        "pointer_record_nested_addressing.or",
        "tour_09_ffi_printf.or",
        "tour_11_concurrency.or",
    };
    for (auto name : backend_examples) {
        auto options = orison::pipeline::production_compile_pipeline_options();
        if (name == "tour_01_packages_imports.or") {
            options.available_package_interfaces = {
                {
                    .package_name = "io",
                    .exported_functions = {
                        {.name = "console", .return_type = {.name = "Unit"}},
                    },
                },
                {
                    .package_name = "diagnostics.logger",
                    .exported_type_declarations = {{.name = "Logger"}},
                },
            };
        }
        auto backend = pipeline.emit_object(examples / name, options);
        if (backend.has_errors()) {
            std::cerr << "example backend failure: " << name << "\n" << backend.error_text;
        }
        assert(!backend.has_errors());
        assert(!backend.object_bytes.empty());
    }

    auto dynamic_array_receiver_ir = pipeline.emit_llvm(
        examples / "exclusive_receiver_dynamic_array_element_main.or"
    );
    assert(!dynamic_array_receiver_ir.has_errors());
    assert(
        dynamic_array_receiver_ir.ir_text.find(
            "getelementptr %record.Counter, ptr %addressable_receiver.dynamic_array"
        ) != std::string::npos
    );
    assert(
        dynamic_array_receiver_ir.ir_text.find(
            "call void @__orison_method.examples.methods.Counter.reset(ptr "
            "%addressable_receiver.dynamic_array"
        ) != std::string::npos
    );

    auto dynamic_array_receiver_out_of_bounds_ir = pipeline.emit_llvm(
        examples / "exclusive_receiver_dynamic_array_element_out_of_bounds_main.or"
    );
    assert(!dynamic_array_receiver_out_of_bounds_ir.has_errors());
    assert(
        dynamic_array_receiver_out_of_bounds_ir.ir_text.find(
            "addressable_receiver.dynamic_array.out_of_bounds"
        ) != std::string::npos
    );
    assert(
        dynamic_array_receiver_out_of_bounds_ir.ir_text.find(
            "call void @__orison_dynamic_array_bounds_failed()\n  unreachable"
        ) != std::string::npos
    );

    auto nested_dynamic_array_receiver_ir = pipeline.emit_llvm(
        examples / "exclusive_receiver_nested_dynamic_array_projection_main.or"
    );
    assert(!nested_dynamic_array_receiver_ir.has_errors());
    assert(
        nested_dynamic_array_receiver_ir.ir_text.find(
            "addressable_receiver.dynamic_array.in_bounds"
        ) != std::string::npos
    );
    assert(
        nested_dynamic_array_receiver_ir.ir_text.find(
            "fixed_array.index.in_bounds"
        ) != std::string::npos
    );
    assert(
        nested_dynamic_array_receiver_ir.ir_text.find(
            "call void @__orison_method.examples.methods.Counter.reset(ptr "
        ) != std::string::npos
    );

    auto nested_dynamic_array_outer_bounds_ir = pipeline.emit_llvm(
        examples / "exclusive_receiver_nested_dynamic_array_outer_out_of_bounds_main.or"
    );
    assert(!nested_dynamic_array_outer_bounds_ir.has_errors());
    assert(
        nested_dynamic_array_outer_bounds_ir.ir_text.find(
            "addressable_receiver.dynamic_array.out_of_bounds"
        ) != std::string::npos
    );

    auto nested_dynamic_array_inner_bounds_ir = pipeline.emit_llvm(
        examples / "exclusive_receiver_nested_dynamic_array_inner_out_of_bounds_main.or"
    );
    assert(!nested_dynamic_array_inner_bounds_ir.has_errors());
    assert(
        nested_dynamic_array_inner_bounds_ir.ir_text.find(
            "fixed_array.index.out_of_bounds"
        ) != std::string::npos
    );

    auto shared_dynamic_array_receiver_ir = pipeline.emit_llvm(
        examples / "shared_receiver_dynamic_array_element_main.or"
    );
    assert(!shared_dynamic_array_receiver_ir.has_errors());
    assert(
        shared_dynamic_array_receiver_ir.ir_text.find(
            "define i32 @__orison_method.examples.methods.Buffer.first(ptr %this)"
        ) != std::string::npos
    );
    assert(
        shared_dynamic_array_receiver_ir.ir_text.find(
            "call i32 @__orison_method.examples.methods.Buffer.first(ptr "
            "%addressable_receiver.dynamic_array"
        ) != std::string::npos
    );
    assert(
        shared_dynamic_array_receiver_ir.ir_text.find(
            "call i32 @__orison_method.examples.methods.Counter.current(ptr %tmp"
        ) != std::string::npos
    );

    auto shared_dynamic_array_receiver_out_of_bounds_ir = pipeline.emit_llvm(
        examples / "shared_receiver_dynamic_array_element_out_of_bounds_main.or"
    );
    assert(!shared_dynamic_array_receiver_out_of_bounds_ir.has_errors());
    assert(
        shared_dynamic_array_receiver_out_of_bounds_ir.ir_text.find(
            "addressable_receiver.dynamic_array.out_of_bounds"
        ) != std::string::npos
    );
    assert(
        shared_dynamic_array_receiver_out_of_bounds_ir.ir_text.find(
            "call void @__orison_dynamic_array_bounds_failed()\n  unreachable"
        ) != std::string::npos
    );

    auto tail_call_ir = pipeline.emit_llvm(examples / "tour_07_recursion.or");
    assert(!tail_call_ir.has_errors());
    assert(
        tail_call_ir.ir_text.find(
            "call i64 @__orison_fn.examples.recursion.factorial(i64 %tmp0)"
        ) != std::string::npos
    );
    assert(
        tail_call_ir.ir_text.find(
            "phi i64 [1, %switch.case.0.0], [%tmp2, %switch.default.0]"
        ) != std::string::npos
    );
    assert(
        tail_call_ir.ir_text.find(
            "musttail call i64 @__orison_fn.examples.recursion.explicit_return(i64 %value)"
        ) !=
        std::string::npos
    );
    assert(tail_call_ir.ir_text.find("value.recur.current = phi i64") != std::string::npos);
    assert(tail_call_ir.ir_text.find("acc.recur.current = phi i64") != std::string::npos);
    assert(tail_call_ir.ir_text.find("switch i64 %value.recur.current") != std::string::npos);
    assert(tail_call_ir.ir_text.find("ret i64 %acc.recur.current") != std::string::npos);
    assert(tail_call_ir.ir_text.find("br label %recur.backedge") != std::string::npos);
    assert(tail_call_ir.ir_text.find("br label %recur.header") != std::string::npos);

    auto recur_if_ir = pipeline.emit_llvm(examples / "recur_scalar_if_main.or");
    assert(!recur_if_ir.has_errors());
    assert(recur_if_ir.ir_text.find("value.recur.current = phi i32") != std::string::npos);
    assert(recur_if_ir.ir_text.find("br i1 %tmp0, label %if.then.0, label %if.else.0") != std::string::npos);
    assert(recur_if_ir.ir_text.find("ret i32 %acc.recur.current") != std::string::npos);
    assert(recur_if_ir.ir_text.find("br label %recur.backedge") != std::string::npos);

    auto multiple_recur_ir = pipeline.emit_llvm(examples / "recur_scalar_multiple_main.or");
    assert(!multiple_recur_ir.has_errors());
    assert(multiple_recur_ir.ir_text.find("value.recur.next = phi i32") != std::string::npos);
    assert(multiple_recur_ir.ir_text.find("%switch.case.0.1 ]") != std::string::npos);
    assert(multiple_recur_ir.ir_text.find("%switch.default.0 ]") != std::string::npos);

    auto nested_recur_ir = pipeline.emit_llvm(examples / "recur_scalar_nested_main.or");
    assert(!nested_recur_ir.has_errors());
    assert(nested_recur_ir.ir_text.find("value.recur.next = phi i32") != std::string::npos);
    assert(nested_recur_ir.ir_text.find("%if.then.1 ]") != std::string::npos);
    assert(nested_recur_ir.ir_text.find("%if.else.1 ]") != std::string::npos);

    auto multistatement_recur_ir = pipeline.emit_llvm(examples / "recur_scalar_multistatement_main.or");
    assert(!multistatement_recur_ir.has_errors());
    assert(multistatement_recur_ir.ir_text.find("value.recur.next = phi i32") != std::string::npos);
    assert(multistatement_recur_ir.ir_text.find("sub i32 %value.recur.current, 1") != std::string::npos);

    auto deep_nested_recur_ir = pipeline.emit_llvm(examples / "recur_scalar_deep_nested_main.or");
    assert(!deep_nested_recur_ir.has_errors());
    assert(deep_nested_recur_ir.ir_text.find("value.recur.next = phi i32") != std::string::npos);
    assert(deep_nested_recur_ir.ir_text.find("%switch.default.2 ]") != std::string::npos);

    auto recur_cleanup_ir = pipeline.emit_llvm(examples / "recur_dynamic_array_cleanup_main.or");
    assert(!recur_cleanup_ir.has_errors());
    auto recur_argument_position = recur_cleanup_ir.ir_text.find(
        "add i32 %acc.recur.current, %value.recur.current"
    );
    auto recur_cleanup_position = recur_cleanup_ir.ir_text.find("call void @__orison_dynamic_array_deallocate");
    assert(recur_argument_position != std::string::npos);
    assert(recur_cleanup_position != std::string::npos);
    assert(recur_argument_position < recur_cleanup_position);
    assert(
        recur_cleanup_ir.ir_text.find(
            "store { ptr, i64, i64 } zeroinitializer, ptr %values.addr"
        ) != std::string::npos
    );
    assert(recur_cleanup_ir.ir_text.find("%values.dynamic_array_cleanup3.cleanup.entry ]") != std::string::npos);

    auto multiple_recur_cleanup_ir = pipeline.emit_llvm(
        examples / "recur_multiple_dynamic_array_cleanup_main.or"
    );
    assert(!multiple_recur_cleanup_ir.has_errors());
    auto first_recur_cleanup_position = multiple_recur_cleanup_ir.ir_text.find(
        "%first.dynamic_array_cleanup"
    );
    auto second_recur_cleanup_position = multiple_recur_cleanup_ir.ir_text.find(
        "%second.dynamic_array_cleanup"
    );
    assert(first_recur_cleanup_position != std::string::npos);
    assert(second_recur_cleanup_position != std::string::npos);
    assert(first_recur_cleanup_position < second_recur_cleanup_position);
    assert(
        multiple_recur_cleanup_ir.ir_text.find(
            "call void @__orison_dynamic_array_deallocate(ptr %first.dynamic_array_cleanup",
            first_recur_cleanup_position
        ) != std::string::npos
    );
    assert(
        multiple_recur_cleanup_ir.ir_text.find(
            ".cleanup.data, i64 4, i64 %first.dynamic_array_cleanup",
            first_recur_cleanup_position
        ) != std::string::npos
    );
    assert(
        multiple_recur_cleanup_ir.ir_text.find(
            ".cleanup.data, i64 8, i64 %second.dynamic_array_cleanup",
            second_recur_cleanup_position
        ) != std::string::npos
    );
    auto multiple_recur_phi_position = multiple_recur_cleanup_ir.ir_text.find(
        "value.recur.next = phi i32"
    );
    assert(multiple_recur_phi_position != std::string::npos);
    assert(
        multiple_recur_cleanup_ir.ir_text.find(
            "%second.dynamic_array_cleanup",
            multiple_recur_phi_position
        ) != std::string::npos
    );

    auto owned_recur_cleanup_ir = pipeline.emit_llvm(
        examples / "recur_owned_dynamic_array_cleanup_main.or"
    );
    assert(!owned_recur_cleanup_ir.has_errors());
    assert(
        owned_recur_cleanup_ir.ir_text.find(
            "call void @__orison_owned_cleanup.Payload.examples.recurowneddynamicarraycleanupmain"
        ) != std::string::npos
    );
    assert(
        owned_recur_cleanup_ir.ir_text.find(
            ".drop.done:\n  call void @__orison_dynamic_array_deallocate"
        ) != std::string::npos
    );
    auto owned_recur_phi_position = owned_recur_cleanup_ir.ir_text.find("value.recur.next = phi i32");
    assert(owned_recur_phi_position != std::string::npos);
    assert(
        owned_recur_cleanup_ir.ir_text.find(
            ".drop.done ]",
            owned_recur_phi_position
        ) != std::string::npos
    );

    auto owned_parameter_recur_ir = pipeline.emit_llvm(
        examples / "recur_owned_parameter_replacement_main.or"
    );
    assert(!owned_parameter_recur_ir.has_errors());
    assert(
        owned_parameter_recur_ir.ir_text.find(
            "%items.recur.current = phi { ptr, i64, i64 }"
        ) != std::string::npos
    );
    assert(
        owned_parameter_recur_ir.ir_text.find(
            "store { ptr, i64, i64 } %items.recur.current, ptr %items.addr"
        ) != std::string::npos
    );
    auto replacement_function = owned_parameter_recur_ir.ir_text.find("define i32 @replace_countdown");
    auto forwarding_function = owned_parameter_recur_ir.ir_text.find("define i32 @forward_countdown");
    assert(replacement_function != std::string::npos);
    assert(forwarding_function != std::string::npos);
    auto replacement_backedge = owned_parameter_recur_ir.ir_text.find("recur.backedge:", replacement_function);
    auto forwarding_backedge = owned_parameter_recur_ir.ir_text.find("recur.backedge:", forwarding_function);
    assert(replacement_backedge != std::string::npos);
    assert(forwarding_backedge != std::string::npos);
    auto replacement_recur_block = owned_parameter_recur_ir.ir_text.rfind(
        "switch.default.",
        replacement_backedge
    );
    auto forwarding_recur_block = owned_parameter_recur_ir.ir_text.rfind(
        "switch.default.",
        forwarding_backedge
    );
    assert(replacement_recur_block > replacement_function);
    assert(forwarding_recur_block > forwarding_function);
    assert(
        owned_parameter_recur_ir.ir_text.find(
            "call void @__orison_dynamic_array_deallocate",
            replacement_recur_block
        ) < replacement_backedge
    );
    assert(
        owned_parameter_recur_ir.ir_text.find(
            "items.recur.next = phi { ptr, i64, i64 }",
            replacement_backedge
        ) != std::string::npos
    );
    assert(
        owned_parameter_recur_ir.ir_text.find(
            "call void @__orison_dynamic_array_deallocate",
            forwarding_recur_block
        ) > forwarding_backedge
    );

    auto nested_owned_parameter_recur_ir = pipeline.emit_llvm(
        examples / "recur_owned_parameter_nested_edges_main.or"
    );
    assert(!nested_owned_parameter_recur_ir.has_errors());
    auto nested_cycle_function = nested_owned_parameter_recur_ir.ir_text.find("define i32 @cycle");
    auto nested_cycle_backedge = nested_owned_parameter_recur_ir.ir_text.find(
        "recur.backedge:",
        nested_cycle_function
    );
    assert(nested_cycle_function != std::string::npos);
    assert(nested_cycle_backedge != std::string::npos);
    auto nested_items_phi = nested_owned_parameter_recur_ir.ir_text.find(
        "items.recur.next = phi { ptr, i64, i64 }",
        nested_cycle_backedge
    );
    assert(nested_items_phi != std::string::npos);
    assert(
        nested_owned_parameter_recur_ir.ir_text.find(
            "call void @__orison_dynamic_array_deallocate",
            nested_cycle_function
        ) < nested_cycle_backedge
    );
    auto nested_items_phi_end = nested_owned_parameter_recur_ir.ir_text.find('\n', nested_items_phi);
    assert(nested_items_phi_end != std::string::npos);
    auto nested_items_phi_text = nested_owned_parameter_recur_ir.ir_text.substr(
        nested_items_phi,
        nested_items_phi_end - nested_items_phi
    );
    assert(std::ranges::count(nested_items_phi_text, '[') == 4);
    auto first_forwarded_input = nested_items_phi_text.find("%items.recur.current");
    assert(first_forwarded_input != std::string::npos);
    auto second_forwarded_input = nested_items_phi_text.find("%items.recur.current", first_forwarded_input + 1);
    assert(second_forwarded_input != std::string::npos);
    assert(nested_items_phi_text.find("%items.recur.current", second_forwarded_input + 1) == std::string::npos);
    auto first_cleanup_input = nested_items_phi_text.find(".drop.done");
    assert(first_cleanup_input != std::string::npos);
    auto second_cleanup_input = nested_items_phi_text.find(".drop.done", first_cleanup_input + 1);
    assert(second_cleanup_input != std::string::npos);
    assert(nested_items_phi_text.find(".drop.done", second_cleanup_input + 1) == std::string::npos);

    auto multiple_owned_parameter_recur_ir = pipeline.emit_llvm(
        examples / "recur_multiple_owned_parameters_main.or"
    );
    assert(!multiple_owned_parameter_recur_ir.has_errors());
    auto multiple_cycle_function = multiple_owned_parameter_recur_ir.ir_text.find("define i32 @cycle");
    auto multiple_cycle_backedge = multiple_owned_parameter_recur_ir.ir_text.find(
        "recur.backedge:",
        multiple_cycle_function
    );
    assert(multiple_cycle_function != std::string::npos);
    assert(multiple_cycle_backedge != std::string::npos);
    auto left_phi = multiple_owned_parameter_recur_ir.ir_text.find(
        "left.recur.next = phi { ptr, i64, i64 }",
        multiple_cycle_backedge
    );
    auto right_phi = multiple_owned_parameter_recur_ir.ir_text.find(
        "right.recur.next = phi { ptr, i64, i64 }",
        multiple_cycle_backedge
    );
    assert(left_phi != std::string::npos);
    assert(right_phi != std::string::npos);
    auto left_phi_end = multiple_owned_parameter_recur_ir.ir_text.find('\n', left_phi);
    auto right_phi_end = multiple_owned_parameter_recur_ir.ir_text.find('\n', right_phi);
    assert(left_phi_end != std::string::npos);
    assert(right_phi_end != std::string::npos);
    auto left_phi_text = multiple_owned_parameter_recur_ir.ir_text.substr(left_phi, left_phi_end - left_phi);
    auto right_phi_text = multiple_owned_parameter_recur_ir.ir_text.substr(right_phi, right_phi_end - right_phi);
    assert(std::ranges::count(left_phi_text, '[') == 2);
    assert(std::ranges::count(right_phi_text, '[') == 2);
    auto forwarded_left = left_phi_text.find("%left.recur.current");
    auto forwarded_right = right_phi_text.find("%right.recur.current");
    assert(forwarded_left != std::string::npos);
    assert(forwarded_right != std::string::npos);
    assert(left_phi_text.find("%left.recur.current", forwarded_left + 1) == std::string::npos);
    assert(right_phi_text.find("%right.recur.current", forwarded_right + 1) == std::string::npos);
    assert(left_phi_text.find("%left.dynamic_array_cleanup") != std::string::npos);
    assert(right_phi_text.find("%right.dynamic_array_cleanup") != std::string::npos);
    assert(
        left_phi_text.find("%left.recur.current, %right.dynamic_array_cleanup") != std::string::npos
    );
    assert(
        right_phi_text.find("%right.recur.current, %left.dynamic_array_cleanup") != std::string::npos
    );

    auto composed_recur_cleanup_ir = pipeline.emit_llvm(
        examples / "recur_local_and_parameter_cleanup_main.or"
    );
    assert(!composed_recur_cleanup_ir.has_errors());
    auto composed_cycle_function = composed_recur_cleanup_ir.ir_text.find("define i32 @cycle");
    auto composed_cycle_backedge = composed_recur_cleanup_ir.ir_text.find(
        "recur.backedge:",
        composed_cycle_function
    );
    assert(composed_cycle_function != std::string::npos);
    assert(composed_cycle_backedge != std::string::npos);
    auto composed_items_phi = composed_recur_cleanup_ir.ir_text.find(
        "items.recur.next = phi { ptr, i64, i64 }",
        composed_cycle_backedge
    );
    assert(composed_items_phi != std::string::npos);
    auto composed_items_phi_end = composed_recur_cleanup_ir.ir_text.find('\n', composed_items_phi);
    assert(composed_items_phi_end != std::string::npos);
    auto composed_items_phi_text = composed_recur_cleanup_ir.ir_text.substr(
        composed_items_phi,
        composed_items_phi_end - composed_items_phi
    );
    assert(std::ranges::count(composed_items_phi_text, '[') == 2);
    assert(composed_items_phi_text.find("%items.recur.current, %scratch.dynamic_array_cleanup") != std::string::npos);
    assert(composed_items_phi_text.find("%items.dynamic_array_cleanup") != std::string::npos);
    auto replacement_arm = composed_recur_cleanup_ir.ir_text.find("if.then.", composed_cycle_function);
    auto replacement_local_cleanup = composed_recur_cleanup_ir.ir_text.find(
        "scratch.dynamic_array_cleanup",
        replacement_arm
    );
    auto replacement_parameter_cleanup = composed_recur_cleanup_ir.ir_text.find(
        "items.dynamic_array_cleanup",
        replacement_local_cleanup
    );
    assert(replacement_arm != std::string::npos);
    assert(replacement_local_cleanup != std::string::npos);
    assert(replacement_parameter_cleanup != std::string::npos);
    assert(replacement_local_cleanup < replacement_parameter_cleanup);
    assert(replacement_parameter_cleanup < composed_cycle_backedge);
    auto forwarding_arm = composed_recur_cleanup_ir.ir_text.find(
        "\nif.else.",
        replacement_parameter_cleanup
    );
    auto forwarding_local_cleanup = composed_recur_cleanup_ir.ir_text.find(
        "scratch.dynamic_array_cleanup",
        forwarding_arm
    );
    assert(forwarding_arm != std::string::npos);
    assert(forwarding_local_cleanup != std::string::npos);
    assert(forwarding_local_cleanup < composed_cycle_backedge);
    assert(
        composed_recur_cleanup_ir.ir_text.find(
            "items.dynamic_array_cleanup",
            forwarding_local_cleanup
        ) > composed_cycle_backedge
    );

    auto trivial_record_recur_ir = pipeline.emit_llvm(
        examples / "recur_trivial_record_parameter_main.or"
    );
    assert(!trivial_record_recur_ir.has_errors());
    auto trivial_record_cycle = trivial_record_recur_ir.ir_text.find("define i32 @cycle");
    auto trivial_record_main = trivial_record_recur_ir.ir_text.find("define i32 @main", trivial_record_cycle);
    assert(trivial_record_cycle != std::string::npos);
    assert(trivial_record_main != std::string::npos);
    auto trivial_record_cycle_ir = trivial_record_recur_ir.ir_text.substr(
        trivial_record_cycle,
        trivial_record_main - trivial_record_cycle
    );
    assert(trivial_record_cycle_ir.find("%payload.recur.current = phi %record.Payload") != std::string::npos);
    assert(
        trivial_record_cycle_ir.find(
            "store %record.Payload %payload.recur.current, ptr %payload.addr"
        ) != std::string::npos
    );
    auto trivial_record_next_phi = trivial_record_cycle_ir.find(
        "%payload.recur.next = phi %record.Payload"
    );
    assert(trivial_record_next_phi != std::string::npos);
    auto trivial_record_next_phi_end = trivial_record_cycle_ir.find('\n', trivial_record_next_phi);
    assert(trivial_record_next_phi_end != std::string::npos);
    auto trivial_record_next_phi_text = trivial_record_cycle_ir.substr(
        trivial_record_next_phi,
        trivial_record_next_phi_end - trivial_record_next_phi
    );
    assert(std::ranges::count(trivial_record_next_phi_text, '[') == 2);
    assert(trivial_record_next_phi_text.find("%payload.recur.current") != std::string::npos);
    assert(trivial_record_cycle_ir.find("call void @__orison_owned_cleanup") == std::string::npos);
    assert(trivial_record_cycle_ir.find("call void @__orison_dynamic_array_deallocate") == std::string::npos);

    auto owned_record_recur_ir = pipeline.emit_llvm(
        examples / "recur_owned_record_parameter_main.or"
    );
    assert(!owned_record_recur_ir.has_errors());
    auto owned_record_cycle = owned_record_recur_ir.ir_text.find("define i32 @cycle");
    auto owned_record_main = owned_record_recur_ir.ir_text.find("define i32 @main", owned_record_cycle);
    assert(owned_record_cycle != std::string::npos);
    assert(owned_record_main != std::string::npos);
    auto owned_record_cycle_ir = owned_record_recur_ir.ir_text.substr(
        owned_record_cycle,
        owned_record_main - owned_record_cycle
    );
    assert(owned_record_cycle_ir.find("%holder.recur.current = phi %record.Holder") != std::string::npos);
    assert(
        owned_record_cycle_ir.find(
            "store %record.Holder %holder.recur.current, ptr %holder.addr"
        ) != std::string::npos
    );
    auto owned_record_cleanup = owned_record_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder"
    );
    auto owned_record_replacement_cleanup = owned_record_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        owned_record_cleanup + 1
    );
    auto owned_record_backedge = owned_record_cycle_ir.find("\nrecur.backedge:");
    assert(owned_record_cleanup != std::string::npos);
    assert(owned_record_replacement_cleanup != std::string::npos);
    assert(owned_record_backedge != std::string::npos);
    assert(owned_record_cleanup < owned_record_replacement_cleanup);
    assert(owned_record_replacement_cleanup < owned_record_backedge);
    assert(
        owned_record_cycle_ir.find(
            "call void @__orison_owned_cleanup.Holder",
            owned_record_replacement_cleanup + 1
        ) == std::string::npos
    );
    assert(
        owned_record_cycle_ir.find(
            "store %record.Holder zeroinitializer, ptr %holder.addr",
            owned_record_replacement_cleanup
        ) < owned_record_backedge
    );

    auto owned_element_record_recur_ir = pipeline.emit_llvm(
        examples / "recur_owned_element_record_parameter_main.or"
    );
    assert(!owned_element_record_recur_ir.has_errors());
    auto holder_cleanup_definition = owned_element_record_recur_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Holder"
    );
    auto owned_element_record_cycle = owned_element_record_recur_ir.ir_text.find("define i32 @cycle");
    auto owned_element_record_main = owned_element_record_recur_ir.ir_text.find(
        "define i32 @main",
        owned_element_record_cycle
    );
    assert(holder_cleanup_definition != std::string::npos);
    assert(owned_element_record_cycle != std::string::npos);
    assert(owned_element_record_main != std::string::npos);
    auto holder_cleanup_ir = owned_element_record_recur_ir.ir_text.substr(
        holder_cleanup_definition,
        owned_element_record_cycle - holder_cleanup_definition
    );
    auto payload_cleanup_call = holder_cleanup_ir.find(
        "call void @__orison_owned_cleanup.Payload"
    );
    auto holder_deallocation = holder_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate"
    );
    assert(payload_cleanup_call != std::string::npos);
    assert(holder_deallocation != std::string::npos);
    assert(payload_cleanup_call < holder_deallocation);
    auto owned_element_record_cycle_ir = owned_element_record_recur_ir.ir_text.substr(
        owned_element_record_cycle,
        owned_element_record_main - owned_element_record_cycle
    );
    auto owned_element_final_cleanup = owned_element_record_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder"
    );
    auto owned_element_replacement_cleanup = owned_element_record_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        owned_element_final_cleanup + 1
    );
    auto owned_element_record_backedge = owned_element_record_cycle_ir.find("\nrecur.backedge:");
    assert(owned_element_final_cleanup != std::string::npos);
    assert(owned_element_replacement_cleanup != std::string::npos);
    assert(owned_element_record_backedge != std::string::npos);
    assert(owned_element_replacement_cleanup < owned_element_record_backedge);
    assert(
        owned_element_record_cycle_ir.find(
            "call void @__orison_owned_cleanup.Holder",
            owned_element_replacement_cleanup + 1
        ) == std::string::npos
    );

    auto trivial_choice_element_recur_ir = pipeline.emit_llvm(
        examples / "recur_trivial_choice_element_record_parameter_main.or"
    );
    assert(!trivial_choice_element_recur_ir.has_errors());
    assert(
        trivial_choice_element_recur_ir.ir_text.find(
            "%holder.recur.current = phi %record.Holder"
        ) != std::string::npos
    );
    assert(
        trivial_choice_element_recur_ir.ir_text.find(
            "call void @__orison_dynamic_array_deallocate(ptr %Holder.drop.values.cleanup.data"
        ) != std::string::npos
    );
    assert(
        trivial_choice_element_recur_ir.ir_text.find("@__orison_owned_cleanup.Item") ==
        std::string::npos
    );

    auto owned_choice_element_recur_ir = pipeline.emit_llvm(
        examples / "recur_owned_choice_element_record_parameter_main.or"
    );
    assert(!owned_choice_element_recur_ir.has_errors());
    auto item_cleanup_definition = owned_choice_element_recur_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Item"
    );
    auto choice_element_holder_cleanup = owned_choice_element_recur_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Holder"
    );
    auto owned_choice_element_cycle = owned_choice_element_recur_ir.ir_text.find("define i32 @cycle");
    assert(item_cleanup_definition != std::string::npos);
    assert(choice_element_holder_cleanup != std::string::npos);
    assert(owned_choice_element_cycle != std::string::npos);
    assert(item_cleanup_definition < choice_element_holder_cleanup);
    auto item_cleanup_ir = owned_choice_element_recur_ir.ir_text.substr(
        item_cleanup_definition,
        choice_element_holder_cleanup - item_cleanup_definition
    );
    auto item_active_tag = item_cleanup_ir.find("%Item.drop.Ready.is_active = icmp eq i32");
    auto item_payload_deallocation = item_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Item.drop.Ready.values.cleanup.data"
    );
    assert(item_active_tag != std::string::npos);
    assert(item_payload_deallocation != std::string::npos);
    assert(item_active_tag < item_payload_deallocation);
    auto choice_element_holder_cleanup_ir = owned_choice_element_recur_ir.ir_text.substr(
        choice_element_holder_cleanup,
        owned_choice_element_cycle - choice_element_holder_cleanup
    );
    auto item_cleanup_call = choice_element_holder_cleanup_ir.find(
        "call void @__orison_owned_cleanup.Item"
    );
    auto items_deallocation = choice_element_holder_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Holder.drop.items.cleanup.data"
    );
    assert(item_cleanup_call != std::string::npos);
    assert(items_deallocation != std::string::npos);
    assert(item_cleanup_call < items_deallocation);
    assert(
        owned_choice_element_recur_ir.ir_text.find(
            "%holder.recur.current = phi %record.Holder",
            owned_choice_element_cycle
        ) != std::string::npos
    );

    auto owned_record_payload_choice_element_ir = pipeline.emit_llvm(
        examples / "recur_owned_record_payload_choice_element_main.or"
    );
    assert(!owned_record_payload_choice_element_ir.has_errors());
    auto choice_record_buffer_cleanup = owned_record_payload_choice_element_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Buffer"
    );
    auto choice_record_item_cleanup = owned_record_payload_choice_element_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Item"
    );
    auto choice_record_holder_cleanup = owned_record_payload_choice_element_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Holder"
    );
    auto choice_record_cycle = owned_record_payload_choice_element_ir.ir_text.find("define i32 @cycle");
    auto choice_record_main = owned_record_payload_choice_element_ir.ir_text.find(
        "define i32 @main",
        choice_record_cycle
    );
    assert(choice_record_buffer_cleanup != std::string::npos);
    assert(choice_record_item_cleanup != std::string::npos);
    assert(choice_record_holder_cleanup != std::string::npos);
    assert(choice_record_cycle != std::string::npos);
    assert(choice_record_main != std::string::npos);
    assert(choice_record_buffer_cleanup < choice_record_item_cleanup);
    assert(choice_record_item_cleanup < choice_record_holder_cleanup);
    assert(choice_record_holder_cleanup < choice_record_cycle);
    auto choice_record_buffer_cleanup_ir = owned_record_payload_choice_element_ir.ir_text.substr(
        choice_record_buffer_cleanup,
        choice_record_item_cleanup - choice_record_buffer_cleanup
    );
    assert(
        choice_record_buffer_cleanup_ir.find(
            "call void @__orison_dynamic_array_deallocate(ptr %Buffer.drop.values.cleanup.data"
        ) != std::string::npos
    );
    auto choice_record_item_cleanup_ir = owned_record_payload_choice_element_ir.ir_text.substr(
        choice_record_item_cleanup,
        choice_record_holder_cleanup - choice_record_item_cleanup
    );
    auto choice_record_active_tag = choice_record_item_cleanup_ir.find(
        "%Item.drop.Ready.is_active = icmp eq i32"
    );
    auto choice_record_buffer_cleanup_call = choice_record_item_cleanup_ir.find(
        "call void @__orison_owned_cleanup.Buffer"
    );
    assert(choice_record_active_tag != std::string::npos);
    assert(choice_record_buffer_cleanup_call != std::string::npos);
    assert(choice_record_active_tag < choice_record_buffer_cleanup_call);
    auto choice_record_holder_cleanup_ir = owned_record_payload_choice_element_ir.ir_text.substr(
        choice_record_holder_cleanup,
        choice_record_cycle - choice_record_holder_cleanup
    );
    auto choice_record_item_cleanup_call = choice_record_holder_cleanup_ir.find(
        "call void @__orison_owned_cleanup.Item"
    );
    auto choice_record_items_deallocation = choice_record_holder_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Holder.drop.items.cleanup.data"
    );
    assert(choice_record_item_cleanup_call != std::string::npos);
    assert(choice_record_items_deallocation != std::string::npos);
    assert(choice_record_item_cleanup_call < choice_record_items_deallocation);
    auto choice_record_cycle_ir = owned_record_payload_choice_element_ir.ir_text.substr(
        choice_record_cycle,
        choice_record_main - choice_record_cycle
    );
    auto choice_record_replacement_cleanup = choice_record_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder"
    );
    auto choice_record_backedge = choice_record_cycle_ir.find("\nrecur.backedge:");
    assert(choice_record_replacement_cleanup != std::string::npos);
    assert(choice_record_backedge != std::string::npos);
    assert(choice_record_replacement_cleanup < choice_record_backedge);
    assert(
        choice_record_cycle_ir.find(
            "%holder.recur.current = phi %record.Holder"
        ) != std::string::npos
    );
    assert(choice_record_cycle_ir.find("call i32 @cycle") == std::string::npos);
    assert(choice_record_cycle_ir.find("br label %recur.header") != std::string::npos);

    auto owned_choice_payload_choice_element_ir = pipeline.emit_llvm(
        examples / "recur_owned_choice_payload_choice_element_main.or"
    );
    assert(!owned_choice_payload_choice_element_ir.has_errors());
    auto choice_payload_payload_cleanup = owned_choice_payload_choice_element_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Payload"
    );
    auto choice_payload_item_cleanup = owned_choice_payload_choice_element_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Item"
    );
    auto choice_payload_holder_cleanup = owned_choice_payload_choice_element_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Holder"
    );
    auto choice_payload_cycle = owned_choice_payload_choice_element_ir.ir_text.find(
        "define i32 @cycle"
    );
    auto choice_payload_main = owned_choice_payload_choice_element_ir.ir_text.find(
        "define i32 @main",
        choice_payload_cycle
    );
    assert(choice_payload_payload_cleanup != std::string::npos);
    assert(choice_payload_item_cleanup != std::string::npos);
    assert(choice_payload_holder_cleanup != std::string::npos);
    assert(choice_payload_cycle != std::string::npos);
    assert(choice_payload_main != std::string::npos);
    assert(choice_payload_payload_cleanup < choice_payload_item_cleanup);
    assert(choice_payload_item_cleanup < choice_payload_holder_cleanup);
    assert(choice_payload_holder_cleanup < choice_payload_cycle);
    auto choice_payload_payload_cleanup_ir = owned_choice_payload_choice_element_ir.ir_text.substr(
        choice_payload_payload_cleanup,
        choice_payload_item_cleanup - choice_payload_payload_cleanup
    );
    assert(
        choice_payload_payload_cleanup_ir.find(
            "call void @__orison_dynamic_array_deallocate(ptr %Payload.drop.Data.values.cleanup.data"
        ) != std::string::npos
    );
    auto choice_payload_item_cleanup_ir = owned_choice_payload_choice_element_ir.ir_text.substr(
        choice_payload_item_cleanup,
        choice_payload_holder_cleanup - choice_payload_item_cleanup
    );
    auto choice_payload_outer_tag = choice_payload_item_cleanup_ir.find(
        "%Item.drop.Ready.is_active = icmp eq i32"
    );
    auto choice_payload_inner_tag = choice_payload_item_cleanup_ir.find(
        "%Item.drop.Ready.payload.Data.is_active = icmp eq i32"
    );
    auto choice_payload_inner_deallocation = choice_payload_item_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Item.drop.Ready.payload.Data.values.cleanup.data"
    );
    assert(choice_payload_outer_tag != std::string::npos);
    assert(choice_payload_inner_tag != std::string::npos);
    assert(choice_payload_inner_deallocation != std::string::npos);
    assert(choice_payload_outer_tag < choice_payload_inner_tag);
    assert(choice_payload_inner_tag < choice_payload_inner_deallocation);
    auto choice_payload_holder_cleanup_ir = owned_choice_payload_choice_element_ir.ir_text.substr(
        choice_payload_holder_cleanup,
        choice_payload_cycle - choice_payload_holder_cleanup
    );
    auto choice_payload_item_cleanup_call = choice_payload_holder_cleanup_ir.find(
        "call void @__orison_owned_cleanup.Item"
    );
    auto choice_payload_items_deallocation = choice_payload_holder_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Holder.drop.items.cleanup.data"
    );
    assert(choice_payload_item_cleanup_call != std::string::npos);
    assert(choice_payload_items_deallocation != std::string::npos);
    assert(choice_payload_item_cleanup_call < choice_payload_items_deallocation);
    auto choice_payload_cycle_ir = owned_choice_payload_choice_element_ir.ir_text.substr(
        choice_payload_cycle,
        choice_payload_main - choice_payload_cycle
    );
    auto choice_payload_replacement_cleanup = choice_payload_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder"
    );
    auto choice_payload_backedge = choice_payload_cycle_ir.find("\nrecur.backedge:");
    assert(choice_payload_replacement_cleanup != std::string::npos);
    assert(choice_payload_backedge != std::string::npos);
    assert(choice_payload_replacement_cleanup < choice_payload_backedge);
    assert(
        choice_payload_cycle_ir.find(
            "%holder.recur.current = phi %record.Holder"
        ) != std::string::npos
    );
    assert(choice_payload_cycle_ir.find("call i32 @cycle") == std::string::npos);
    assert(choice_payload_cycle_ir.find("br label %recur.header") != std::string::npos);

    auto multiple_owned_choice_variants_ir = pipeline.emit_llvm(
        examples / "recur_multiple_owned_choice_variants_element_main.or"
    );
    assert(!multiple_owned_choice_variants_ir.has_errors());
    auto multiple_variant_item_cleanup = multiple_owned_choice_variants_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Item"
    );
    auto multiple_variant_holder_cleanup = multiple_owned_choice_variants_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Holder"
    );
    auto multiple_variant_cycle = multiple_owned_choice_variants_ir.ir_text.find(
        "define i32 @cycle"
    );
    auto multiple_variant_main = multiple_owned_choice_variants_ir.ir_text.find(
        "define i32 @main",
        multiple_variant_cycle
    );
    assert(multiple_variant_item_cleanup != std::string::npos);
    assert(multiple_variant_holder_cleanup != std::string::npos);
    assert(multiple_variant_cycle != std::string::npos);
    assert(multiple_variant_main != std::string::npos);
    assert(multiple_variant_item_cleanup < multiple_variant_holder_cleanup);
    assert(multiple_variant_holder_cleanup < multiple_variant_cycle);
    auto multiple_variant_item_cleanup_ir = multiple_owned_choice_variants_ir.ir_text.substr(
        multiple_variant_item_cleanup,
        multiple_variant_holder_cleanup - multiple_variant_item_cleanup
    );
    auto primary_variant_tag = multiple_variant_item_cleanup_ir.find(
        "%Item.drop.Primary.is_active = icmp eq i32 %Item.drop.tag, 0"
    );
    auto primary_variant_deallocation = multiple_variant_item_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Item.drop.Primary.values.cleanup.data"
    );
    auto secondary_variant_tag = multiple_variant_item_cleanup_ir.find(
        "%Item.drop.Secondary.is_active = icmp eq i32 %Item.drop.tag, 1"
    );
    auto secondary_variant_deallocation = multiple_variant_item_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Item.drop.Secondary.values.cleanup.data"
    );
    assert(primary_variant_tag != std::string::npos);
    assert(primary_variant_deallocation != std::string::npos);
    assert(secondary_variant_tag != std::string::npos);
    assert(secondary_variant_deallocation != std::string::npos);
    assert(primary_variant_tag < primary_variant_deallocation);
    assert(primary_variant_deallocation < secondary_variant_tag);
    assert(secondary_variant_tag < secondary_variant_deallocation);
    auto multiple_variant_holder_cleanup_ir = multiple_owned_choice_variants_ir.ir_text.substr(
        multiple_variant_holder_cleanup,
        multiple_variant_cycle - multiple_variant_holder_cleanup
    );
    auto multiple_variant_item_cleanup_call = multiple_variant_holder_cleanup_ir.find(
        "call void @__orison_owned_cleanup.Item"
    );
    auto multiple_variant_items_deallocation = multiple_variant_holder_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Holder.drop.items.cleanup.data"
    );
    assert(multiple_variant_item_cleanup_call != std::string::npos);
    assert(multiple_variant_items_deallocation != std::string::npos);
    assert(multiple_variant_item_cleanup_call < multiple_variant_items_deallocation);
    auto multiple_variant_cycle_ir = multiple_owned_choice_variants_ir.ir_text.substr(
        multiple_variant_cycle,
        multiple_variant_main - multiple_variant_cycle
    );
    auto multiple_variant_replacement_cleanup = multiple_variant_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder"
    );
    auto multiple_variant_backedge = multiple_variant_cycle_ir.find("\nrecur.backedge:");
    assert(multiple_variant_replacement_cleanup != std::string::npos);
    assert(multiple_variant_backedge != std::string::npos);
    assert(multiple_variant_replacement_cleanup < multiple_variant_backedge);
    assert(
        multiple_variant_cycle_ir.find(
            "%holder.recur.current = phi %record.Holder"
        ) != std::string::npos
    );
    assert(multiple_variant_cycle_ir.find("call i32 @cycle") == std::string::npos);
    assert(multiple_variant_cycle_ir.find("br label %recur.header") != std::string::npos);

    auto heterogeneous_owned_choice_variants_ir = pipeline.emit_llvm(
        examples / "recur_heterogeneous_owned_choice_variants_element_main.or"
    );
    assert(!heterogeneous_owned_choice_variants_ir.has_errors());
    auto heterogeneous_bundle_cleanup = heterogeneous_owned_choice_variants_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Bundle"
    );
    auto heterogeneous_item_cleanup = heterogeneous_owned_choice_variants_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Item"
    );
    auto heterogeneous_holder_cleanup = heterogeneous_owned_choice_variants_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Holder"
    );
    auto heterogeneous_cycle = heterogeneous_owned_choice_variants_ir.ir_text.find(
        "define i32 @cycle"
    );
    auto heterogeneous_main = heterogeneous_owned_choice_variants_ir.ir_text.find(
        "define i32 @main",
        heterogeneous_cycle
    );
    assert(heterogeneous_bundle_cleanup != std::string::npos);
    assert(heterogeneous_item_cleanup != std::string::npos);
    assert(heterogeneous_holder_cleanup != std::string::npos);
    assert(heterogeneous_cycle != std::string::npos);
    assert(heterogeneous_main != std::string::npos);
    assert(heterogeneous_bundle_cleanup < heterogeneous_item_cleanup);
    assert(heterogeneous_item_cleanup < heterogeneous_holder_cleanup);
    assert(heterogeneous_holder_cleanup < heterogeneous_cycle);
    assert(
        heterogeneous_owned_choice_variants_ir.ir_text.find(
            "%record.Bundle = type { { ptr, i64, i64 }, { ptr, i64, i64 } }"
        ) != std::string::npos
    );
    auto heterogeneous_bundle_cleanup_ir = heterogeneous_owned_choice_variants_ir.ir_text.substr(
        heterogeneous_bundle_cleanup,
        heterogeneous_item_cleanup - heterogeneous_bundle_cleanup
    );
    auto heterogeneous_first_deallocation = heterogeneous_bundle_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Bundle.drop.first.cleanup.data"
    );
    auto heterogeneous_second_deallocation = heterogeneous_bundle_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Bundle.drop.second.cleanup.data"
    );
    assert(heterogeneous_first_deallocation != std::string::npos);
    assert(heterogeneous_second_deallocation != std::string::npos);
    assert(heterogeneous_first_deallocation < heterogeneous_second_deallocation);
    auto heterogeneous_item_cleanup_ir = heterogeneous_owned_choice_variants_ir.ir_text.substr(
        heterogeneous_item_cleanup,
        heterogeneous_holder_cleanup - heterogeneous_item_cleanup
    );
    auto heterogeneous_values_tag = heterogeneous_item_cleanup_ir.find(
        "%Item.drop.Values.is_active = icmp eq i32 %Item.drop.tag, 0"
    );
    auto heterogeneous_values_deallocation = heterogeneous_item_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Item.drop.Values.values.cleanup.data"
    );
    auto heterogeneous_group_tag = heterogeneous_item_cleanup_ir.find(
        "%Item.drop.Group.is_active = icmp eq i32 %Item.drop.tag, 1"
    );
    auto heterogeneous_bundle_cleanup_call = heterogeneous_item_cleanup_ir.find(
        "call void @__orison_owned_cleanup.Bundle"
    );
    assert(heterogeneous_values_tag != std::string::npos);
    assert(heterogeneous_values_deallocation != std::string::npos);
    assert(heterogeneous_group_tag != std::string::npos);
    assert(heterogeneous_bundle_cleanup_call != std::string::npos);
    assert(heterogeneous_values_tag < heterogeneous_values_deallocation);
    assert(heterogeneous_values_deallocation < heterogeneous_group_tag);
    assert(heterogeneous_group_tag < heterogeneous_bundle_cleanup_call);
    assert(
        heterogeneous_item_cleanup_ir.find(
            "%Item.drop.value = load { i32, [48 x i8] }, ptr %value"
        ) != std::string::npos
    );
    auto heterogeneous_holder_cleanup_ir = heterogeneous_owned_choice_variants_ir.ir_text.substr(
        heterogeneous_holder_cleanup,
        heterogeneous_cycle - heterogeneous_holder_cleanup
    );
    auto heterogeneous_item_cleanup_call = heterogeneous_holder_cleanup_ir.find(
        "call void @__orison_owned_cleanup.Item"
    );
    auto heterogeneous_items_deallocation = heterogeneous_holder_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Holder.drop.items.cleanup.data, i64 52"
    );
    assert(heterogeneous_item_cleanup_call != std::string::npos);
    assert(heterogeneous_items_deallocation != std::string::npos);
    assert(heterogeneous_item_cleanup_call < heterogeneous_items_deallocation);
    auto heterogeneous_cycle_ir = heterogeneous_owned_choice_variants_ir.ir_text.substr(
        heterogeneous_cycle,
        heterogeneous_main - heterogeneous_cycle
    );
    auto heterogeneous_replacement_cleanup = heterogeneous_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder"
    );
    auto heterogeneous_backedge = heterogeneous_cycle_ir.find("\nrecur.backedge:");
    assert(heterogeneous_replacement_cleanup != std::string::npos);
    assert(heterogeneous_backedge != std::string::npos);
    assert(heterogeneous_replacement_cleanup < heterogeneous_backedge);
    assert(
        heterogeneous_cycle_ir.find(
            "%holder.recur.current = phi %record.Holder"
        ) != std::string::npos
    );
    assert(heterogeneous_cycle_ir.find("call i32 @cycle") == std::string::npos);
    assert(heterogeneous_cycle_ir.find("br label %recur.header") != std::string::npos);

    auto mixed_active_choice_elements_ir = pipeline.emit_llvm(
        examples / "recur_mixed_active_choice_elements_main.or"
    );
    assert(!mixed_active_choice_elements_ir.has_errors());
    auto mixed_bundle_cleanup = mixed_active_choice_elements_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Bundle"
    );
    auto mixed_item_cleanup = mixed_active_choice_elements_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Item"
    );
    auto mixed_holder_cleanup = mixed_active_choice_elements_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Holder"
    );
    auto mixed_cycle = mixed_active_choice_elements_ir.ir_text.find("define i32 @cycle");
    auto mixed_main = mixed_active_choice_elements_ir.ir_text.find("define i32 @main", mixed_cycle);
    assert(mixed_bundle_cleanup != std::string::npos);
    assert(mixed_item_cleanup != std::string::npos);
    assert(mixed_holder_cleanup != std::string::npos);
    assert(mixed_cycle != std::string::npos);
    assert(mixed_main != std::string::npos);
    assert(mixed_bundle_cleanup < mixed_item_cleanup);
    assert(mixed_item_cleanup < mixed_holder_cleanup);
    assert(mixed_holder_cleanup < mixed_cycle);
    auto mixed_item_cleanup_ir = mixed_active_choice_elements_ir.ir_text.substr(
        mixed_item_cleanup,
        mixed_holder_cleanup - mixed_item_cleanup
    );
    auto mixed_values_tag = mixed_item_cleanup_ir.find(
        "%Item.drop.Values.is_active = icmp eq i32 %Item.drop.tag, 0"
    );
    auto mixed_values_deallocation = mixed_item_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Item.drop.Values.values.cleanup.data"
    );
    auto mixed_group_tag = mixed_item_cleanup_ir.find(
        "%Item.drop.Group.is_active = icmp eq i32 %Item.drop.tag, 1"
    );
    auto mixed_bundle_cleanup_call = mixed_item_cleanup_ir.find(
        "call void @__orison_owned_cleanup.Bundle"
    );
    assert(mixed_values_tag != std::string::npos);
    assert(mixed_values_deallocation != std::string::npos);
    assert(mixed_group_tag != std::string::npos);
    assert(mixed_bundle_cleanup_call != std::string::npos);
    assert(mixed_values_tag < mixed_values_deallocation);
    assert(mixed_values_deallocation < mixed_group_tag);
    assert(mixed_group_tag < mixed_bundle_cleanup_call);
    auto mixed_holder_cleanup_ir = mixed_active_choice_elements_ir.ir_text.substr(
        mixed_holder_cleanup,
        mixed_cycle - mixed_holder_cleanup
    );
    auto mixed_walk_index = mixed_holder_cleanup_ir.find(
        "%Holder.drop.items.drop.index = phi i64"
    );
    auto mixed_walk_condition = mixed_holder_cleanup_ir.find(
        "%Holder.drop.items.drop.more = icmp ult i64"
    );
    auto mixed_element_address = mixed_holder_cleanup_ir.find(
        "%Holder.drop.items.drop.element.addr = getelementptr { i32, [48 x i8] }"
    );
    auto mixed_item_cleanup_call = mixed_holder_cleanup_ir.find(
        "call void @__orison_owned_cleanup.Item"
    );
    auto mixed_items_deallocation = mixed_holder_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Holder.drop.items.cleanup.data, i64 52"
    );
    assert(mixed_walk_index != std::string::npos);
    assert(mixed_walk_condition != std::string::npos);
    assert(mixed_element_address != std::string::npos);
    assert(mixed_item_cleanup_call != std::string::npos);
    assert(mixed_items_deallocation != std::string::npos);
    assert(mixed_walk_index < mixed_walk_condition);
    assert(mixed_walk_condition < mixed_element_address);
    assert(mixed_element_address < mixed_item_cleanup_call);
    assert(mixed_item_cleanup_call < mixed_items_deallocation);
    auto mixed_cycle_ir = mixed_active_choice_elements_ir.ir_text.substr(
        mixed_cycle,
        mixed_main - mixed_cycle
    );
    assert(
        mixed_cycle_ir.find("%holder.recur.current = phi %record.Holder") != std::string::npos
    );
    assert(
        mixed_cycle_ir.find("call void @__orison_owned_cleanup.Holder") != std::string::npos
    );
    assert(mixed_cycle_ir.find("call i32 @cycle") == std::string::npos);
    assert(mixed_cycle_ir.find("br label %recur.header") != std::string::npos);
    auto mixed_main_ir = mixed_active_choice_elements_ir.ir_text.substr(mixed_main);
    auto mixed_values_constructor = mixed_main_ir.find(
        "insertvalue { i32, [48 x i8] } undef, i32 0, 0"
    );
    auto mixed_group_constructor = mixed_main_ir.find(
        "insertvalue { i32, [48 x i8] } undef, i32 1, 0"
    );
    auto mixed_second_growth = mixed_main_ir.find(
        "call void @__orison_dynamic_array_grow",
        mixed_values_constructor
    );
    assert(mixed_values_constructor != std::string::npos);
    assert(mixed_group_constructor != std::string::npos);
    assert(mixed_second_growth != std::string::npos);
    assert(mixed_values_constructor < mixed_second_growth);
    assert(mixed_second_growth < mixed_group_constructor);

    auto returned_mixed_choice_elements_ir = pipeline.emit_llvm(
        examples / "recur_returned_mixed_choice_elements_main.or"
    );
    assert(!returned_mixed_choice_elements_ir.has_errors());
    auto returned_bundle_cleanup = returned_mixed_choice_elements_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Bundle"
    );
    auto returned_item_cleanup = returned_mixed_choice_elements_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Item"
    );
    auto returned_holder_cleanup = returned_mixed_choice_elements_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Holder"
    );
    auto returned_make_items = returned_mixed_choice_elements_ir.ir_text.find(
        "define { ptr, i64, i64 } @make_items()"
    );
    auto returned_cycle = returned_mixed_choice_elements_ir.ir_text.find(
        "define i32 @cycle",
        returned_make_items
    );
    auto returned_main = returned_mixed_choice_elements_ir.ir_text.find(
        "define i32 @main",
        returned_cycle
    );
    assert(returned_bundle_cleanup != std::string::npos);
    assert(returned_item_cleanup != std::string::npos);
    assert(returned_holder_cleanup != std::string::npos);
    assert(returned_make_items != std::string::npos);
    assert(returned_cycle != std::string::npos);
    assert(returned_main != std::string::npos);
    assert(returned_bundle_cleanup < returned_item_cleanup);
    assert(returned_item_cleanup < returned_holder_cleanup);
    assert(returned_holder_cleanup < returned_make_items);
    assert(returned_make_items < returned_cycle);
    auto returned_make_items_ir = returned_mixed_choice_elements_ir.ir_text.substr(
        returned_make_items,
        returned_cycle - returned_make_items
    );
    auto returned_values_constructor = returned_make_items_ir.find(
        "insertvalue { i32, [48 x i8] } undef, i32 0, 0"
    );
    auto returned_group_constructor = returned_make_items_ir.find(
        "insertvalue { i32, [48 x i8] } undef, i32 1, 0"
    );
    auto returned_items_result = returned_make_items_ir.find(
        "ret { ptr, i64, i64 }"
    );
    assert(returned_values_constructor != std::string::npos);
    assert(returned_group_constructor != std::string::npos);
    assert(returned_items_result != std::string::npos);
    assert(returned_values_constructor < returned_group_constructor);
    assert(returned_group_constructor < returned_items_result);
    assert(
        returned_make_items_ir.find("call void @__orison_dynamic_array_deallocate")
            == std::string::npos
    );
    auto returned_holder_cleanup_ir = returned_mixed_choice_elements_ir.ir_text.substr(
        returned_holder_cleanup,
        returned_make_items - returned_holder_cleanup
    );
    auto returned_walk_index = returned_holder_cleanup_ir.find(
        "%Holder.drop.items.drop.index = phi i64"
    );
    auto returned_item_cleanup_call = returned_holder_cleanup_ir.find(
        "call void @__orison_owned_cleanup.Item"
    );
    auto returned_items_deallocation = returned_holder_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Holder.drop.items.cleanup.data, i64 52"
    );
    assert(returned_walk_index != std::string::npos);
    assert(returned_item_cleanup_call != std::string::npos);
    assert(returned_items_deallocation != std::string::npos);
    assert(returned_walk_index < returned_item_cleanup_call);
    assert(returned_item_cleanup_call < returned_items_deallocation);
    auto returned_cycle_ir = returned_mixed_choice_elements_ir.ir_text.substr(
        returned_cycle,
        returned_main - returned_cycle
    );
    assert(
        returned_cycle_ir.find("%holder.recur.current = phi %record.Holder")
            != std::string::npos
    );
    assert(
        returned_cycle_ir.find("call void @__orison_owned_cleanup.Holder")
            != std::string::npos
    );
    assert(returned_cycle_ir.find("call i32 @cycle") == std::string::npos);
    assert(returned_cycle_ir.find("br label %recur.header") != std::string::npos);
    auto returned_main_ir = returned_mixed_choice_elements_ir.ir_text.substr(returned_main);
    auto returned_helper_call = returned_main_ir.find(
        "call { ptr, i64, i64 } @make_items()"
    );
    auto returned_cycle_call = returned_main_ir.find("call i32 @cycle");
    assert(returned_helper_call != std::string::npos);
    assert(returned_cycle_call != std::string::npos);
    assert(returned_helper_call < returned_cycle_call);

    auto two_field_record_recur_ir = pipeline.emit_llvm(
        examples / "recur_two_owned_record_fields_main.or"
    );
    assert(!two_field_record_recur_ir.has_errors());
    auto two_field_holder_cleanup = two_field_record_recur_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Holder"
    );
    auto two_field_cycle = two_field_record_recur_ir.ir_text.find("define i32 @cycle");
    auto two_field_main = two_field_record_recur_ir.ir_text.find("define i32 @main", two_field_cycle);
    assert(two_field_holder_cleanup != std::string::npos);
    assert(two_field_cycle != std::string::npos);
    assert(two_field_main != std::string::npos);
    auto two_field_cleanup_ir = two_field_record_recur_ir.ir_text.substr(
        two_field_holder_cleanup,
        two_field_cycle - two_field_holder_cleanup
    );
    auto left_deallocation = two_field_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Holder.drop.left.cleanup.data"
    );
    auto right_element_cleanup = two_field_cleanup_ir.find(
        "call void @__orison_owned_cleanup.Payload"
    );
    auto right_deallocation = two_field_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Holder.drop.right.cleanup.data"
    );
    assert(left_deallocation != std::string::npos);
    assert(right_element_cleanup != std::string::npos);
    assert(right_deallocation != std::string::npos);
    assert(left_deallocation < right_element_cleanup);
    assert(right_element_cleanup < right_deallocation);
    auto two_field_cycle_ir = two_field_record_recur_ir.ir_text.substr(
        two_field_cycle,
        two_field_main - two_field_cycle
    );
    auto moved_right_zero = two_field_cycle_ir.find("%holder.recur.cleanup.right.moved.addr");
    auto moved_right_cleanup = two_field_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        moved_right_zero
    );
    auto moved_left_zero = two_field_cycle_ir.find("%holder.recur.cleanup.left.moved.addr");
    auto moved_left_cleanup = two_field_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        moved_left_zero
    );
    auto two_field_backedge = two_field_cycle_ir.find("\nrecur.backedge:");
    assert(moved_right_zero != std::string::npos);
    assert(moved_right_cleanup != std::string::npos);
    assert(moved_left_zero != std::string::npos);
    assert(moved_left_cleanup != std::string::npos);
    assert(moved_right_zero < moved_right_cleanup);
    assert(moved_left_zero < moved_left_cleanup);
    assert(moved_right_cleanup < two_field_backedge);
    assert(moved_left_cleanup < two_field_backedge);
    auto first_holder_cleanup = two_field_cycle_ir.find("call void @__orison_owned_cleanup.Holder");
    assert(first_holder_cleanup != std::string::npos);
    auto second_holder_cleanup = two_field_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        first_holder_cleanup + 1
    );
    assert(second_holder_cleanup != std::string::npos);
    auto third_holder_cleanup = two_field_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        second_holder_cleanup + 1
    );
    assert(third_holder_cleanup != std::string::npos);
    assert(
        two_field_cycle_ir.find(
            "call void @__orison_owned_cleanup.Holder",
            third_holder_cleanup + 1
        ) == std::string::npos
    );

    auto three_field_record_recur_ir = pipeline.emit_llvm(
        examples / "recur_three_owned_record_fields_main.or"
    );
    assert(!three_field_record_recur_ir.has_errors());
    auto three_field_holder_cleanup = three_field_record_recur_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Holder"
    );
    auto three_field_cycle = three_field_record_recur_ir.ir_text.find("define i32 @cycle");
    auto three_field_main = three_field_record_recur_ir.ir_text.find("define i32 @main", three_field_cycle);
    assert(three_field_holder_cleanup != std::string::npos);
    assert(three_field_cycle != std::string::npos);
    assert(three_field_main != std::string::npos);
    auto three_field_cleanup_ir = three_field_record_recur_ir.ir_text.substr(
        three_field_holder_cleanup,
        three_field_cycle - three_field_holder_cleanup
    );
    auto first_deallocation = three_field_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Holder.drop.first.cleanup.data"
    );
    auto second_element_cleanup = three_field_cleanup_ir.find(
        "call void @__orison_owned_cleanup.Payload"
    );
    auto second_deallocation = three_field_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Holder.drop.second.cleanup.data"
    );
    auto third_deallocation = three_field_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Holder.drop.third.cleanup.data"
    );
    assert(first_deallocation != std::string::npos);
    assert(second_element_cleanup != std::string::npos);
    assert(second_deallocation != std::string::npos);
    assert(third_deallocation != std::string::npos);
    assert(first_deallocation < second_element_cleanup);
    assert(second_element_cleanup < second_deallocation);
    assert(second_deallocation < third_deallocation);
    auto three_field_cycle_ir = three_field_record_recur_ir.ir_text.substr(
        three_field_cycle,
        three_field_main - three_field_cycle
    );
    auto first_moved_first = three_field_cycle_ir.find("%holder.recur.cleanup.first.moved.addr");
    auto second_moved_first = three_field_cycle_ir.find(
        "%holder.recur.cleanup.first.moved.addr",
        first_moved_first + 1
    );
    auto first_moved_second = three_field_cycle_ir.find("%holder.recur.cleanup.second.moved.addr");
    auto second_moved_second = three_field_cycle_ir.find(
        "%holder.recur.cleanup.second.moved.addr",
        first_moved_second + 1
    );
    auto first_moved_third = three_field_cycle_ir.find("%holder.recur.cleanup.third.moved.addr");
    auto second_moved_third = three_field_cycle_ir.find(
        "%holder.recur.cleanup.third.moved.addr",
        first_moved_third + 1
    );
    auto three_field_backedge = three_field_cycle_ir.find("\nrecur.backedge:");
    assert(first_moved_first != std::string::npos);
    assert(second_moved_first != std::string::npos);
    assert(first_moved_second != std::string::npos);
    assert(second_moved_second != std::string::npos);
    assert(first_moved_third != std::string::npos);
    assert(second_moved_third != std::string::npos);
    assert(three_field_backedge != std::string::npos);
    assert(second_moved_first < three_field_backedge);
    assert(second_moved_second < three_field_backedge);
    assert(second_moved_third < three_field_backedge);
    assert(three_field_cycle_ir.find("call i32 @cycle") == std::string::npos);
    assert(three_field_cycle_ir.find("br label %recur.header") != std::string::npos);
    auto three_field_cleanup_call = three_field_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder"
    );
    for (auto cleanup_index = 0; cleanup_index < 3; ++cleanup_index) {
        assert(three_field_cleanup_call != std::string::npos);
        three_field_cleanup_call = three_field_cycle_ir.find(
            "call void @__orison_owned_cleanup.Holder",
            three_field_cleanup_call + 1
        );
    }
    assert(three_field_cleanup_call != std::string::npos);
    assert(
        three_field_cycle_ir.find(
            "call void @__orison_owned_cleanup.Holder",
            three_field_cleanup_call + 1
        ) == std::string::npos
    );

    auto nested_record_recur_ir = pipeline.emit_llvm(
        examples / "recur_nested_owned_record_fields_main.or"
    );
    assert(!nested_record_recur_ir.has_errors());
    auto nested_inner_cleanup = nested_record_recur_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Inner"
    );
    auto nested_outer_cleanup = nested_record_recur_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Outer"
    );
    auto nested_record_cycle = nested_record_recur_ir.ir_text.find("define i32 @cycle");
    auto nested_record_main = nested_record_recur_ir.ir_text.find("define i32 @main", nested_record_cycle);
    assert(nested_inner_cleanup != std::string::npos);
    assert(nested_outer_cleanup != std::string::npos);
    assert(nested_record_cycle != std::string::npos);
    assert(nested_record_main != std::string::npos);
    auto nested_inner_cleanup_ir = nested_record_recur_ir.ir_text.substr(
        nested_inner_cleanup,
        nested_outer_cleanup - nested_inner_cleanup
    );
    auto nested_first_deallocation = nested_inner_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Inner.drop.first.cleanup.data"
    );
    auto nested_second_element_cleanup = nested_inner_cleanup_ir.find(
        "call void @__orison_owned_cleanup.Payload"
    );
    auto nested_second_deallocation = nested_inner_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Inner.drop.second.cleanup.data"
    );
    assert(nested_first_deallocation != std::string::npos);
    assert(nested_second_element_cleanup != std::string::npos);
    assert(nested_second_deallocation != std::string::npos);
    assert(nested_first_deallocation < nested_second_element_cleanup);
    assert(nested_second_element_cleanup < nested_second_deallocation);
    auto nested_outer_cleanup_ir = nested_record_recur_ir.ir_text.substr(
        nested_outer_cleanup,
        nested_record_cycle - nested_outer_cleanup
    );
    auto nested_inner_cleanup_call = nested_outer_cleanup_ir.find(
        "call void @__orison_owned_cleanup.Inner"
    );
    auto nested_tail_deallocation = nested_outer_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Outer.drop.tail.cleanup.data"
    );
    assert(nested_inner_cleanup_call != std::string::npos);
    assert(nested_tail_deallocation != std::string::npos);
    assert(nested_inner_cleanup_call < nested_tail_deallocation);
    auto nested_record_cycle_ir = nested_record_recur_ir.ir_text.substr(
        nested_record_cycle,
        nested_record_main - nested_record_cycle
    );
    auto moved_nested_second = nested_record_cycle_ir.find(
        "%holder.inner.recur.cleanup.second.moved.addr"
    );
    auto moved_nested_first = nested_record_cycle_ir.find(
        "%holder.inner.recur.cleanup.first.moved.addr"
    );
    auto moved_nested_record = nested_record_cycle_ir.find(
        "store %record.Inner zeroinitializer, ptr %holder.recur.cleanup.inner.moved.addr"
    );
    auto first_moved_tail = nested_record_cycle_ir.find(
        "%holder.recur.cleanup.tail.moved.addr"
    );
    auto second_moved_tail = nested_record_cycle_ir.find(
        "%holder.recur.cleanup.tail.moved.addr",
        first_moved_tail + 1
    );
    auto nested_record_backedge = nested_record_cycle_ir.find("\nrecur.backedge:");
    assert(moved_nested_second != std::string::npos);
    assert(moved_nested_first != std::string::npos);
    assert(moved_nested_record != std::string::npos);
    assert(first_moved_tail != std::string::npos);
    assert(second_moved_tail != std::string::npos);
    assert(nested_record_backedge != std::string::npos);
    assert(moved_nested_second < nested_record_backedge);
    assert(moved_nested_first < nested_record_backedge);
    assert(moved_nested_record < nested_record_backedge);
    assert(second_moved_tail < nested_record_backedge);
    assert(nested_record_cycle_ir.find("call i32 @cycle") == std::string::npos);
    assert(nested_record_cycle_ir.find("br label %recur.header") != std::string::npos);
    auto nested_cleanup_call = nested_record_cycle_ir.find(
        "call void @__orison_owned_cleanup.Outer"
    );
    for (auto cleanup_index = 0; cleanup_index < 3; ++cleanup_index) {
        assert(nested_cleanup_call != std::string::npos);
        nested_cleanup_call = nested_record_cycle_ir.find(
            "call void @__orison_owned_cleanup.Outer",
            nested_cleanup_call + 1
        );
    }
    assert(nested_cleanup_call != std::string::npos);
    assert(
        nested_record_cycle_ir.find(
            "call void @__orison_owned_cleanup.Outer",
            nested_cleanup_call + 1
        ) == std::string::npos
    );

    auto nested_owned_choice_element_recur_ir = pipeline.emit_llvm(
        examples / "recur_nested_owned_choice_element_record_fields_main.or"
    );
    assert(!nested_owned_choice_element_recur_ir.has_errors());
    auto nested_choice_item_cleanup = nested_owned_choice_element_recur_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Item"
    );
    auto nested_choice_inner_cleanup = nested_owned_choice_element_recur_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Inner"
    );
    auto nested_choice_outer_cleanup = nested_owned_choice_element_recur_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Outer"
    );
    auto nested_owned_choice_element_cycle = nested_owned_choice_element_recur_ir.ir_text.find(
        "define i32 @cycle"
    );
    auto nested_owned_choice_element_main = nested_owned_choice_element_recur_ir.ir_text.find(
        "define i32 @main",
        nested_owned_choice_element_cycle
    );
    assert(nested_choice_item_cleanup != std::string::npos);
    assert(nested_choice_inner_cleanup != std::string::npos);
    assert(nested_choice_outer_cleanup != std::string::npos);
    assert(nested_owned_choice_element_cycle != std::string::npos);
    assert(nested_owned_choice_element_main != std::string::npos);
    assert(nested_choice_item_cleanup < nested_choice_inner_cleanup);
    assert(nested_choice_inner_cleanup < nested_choice_outer_cleanup);
    assert(nested_choice_outer_cleanup < nested_owned_choice_element_cycle);
    auto nested_choice_item_cleanup_ir = nested_owned_choice_element_recur_ir.ir_text.substr(
        nested_choice_item_cleanup,
        nested_choice_inner_cleanup - nested_choice_item_cleanup
    );
    auto nested_choice_item_active_tag = nested_choice_item_cleanup_ir.find(
        "%Item.drop.Ready.is_active = icmp eq i32"
    );
    auto nested_choice_item_payload_deallocation = nested_choice_item_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Item.drop.Ready.values.cleanup.data"
    );
    assert(nested_choice_item_active_tag != std::string::npos);
    assert(nested_choice_item_payload_deallocation != std::string::npos);
    assert(nested_choice_item_active_tag < nested_choice_item_payload_deallocation);
    auto nested_choice_inner_cleanup_ir = nested_owned_choice_element_recur_ir.ir_text.substr(
        nested_choice_inner_cleanup,
        nested_choice_outer_cleanup - nested_choice_inner_cleanup
    );
    auto nested_choice_item_cleanup_call = nested_choice_inner_cleanup_ir.find(
        "call void @__orison_owned_cleanup.Item"
    );
    auto nested_choice_items_deallocation = nested_choice_inner_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Inner.drop.items.cleanup.data"
    );
    assert(nested_choice_item_cleanup_call != std::string::npos);
    assert(nested_choice_items_deallocation != std::string::npos);
    assert(nested_choice_item_cleanup_call < nested_choice_items_deallocation);
    auto nested_choice_outer_cleanup_ir = nested_owned_choice_element_recur_ir.ir_text.substr(
        nested_choice_outer_cleanup,
        nested_owned_choice_element_cycle - nested_choice_outer_cleanup
    );
    auto nested_choice_inner_cleanup_call = nested_choice_outer_cleanup_ir.find(
        "call void @__orison_owned_cleanup.Inner"
    );
    auto nested_choice_tail_deallocation = nested_choice_outer_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Outer.drop.tail.cleanup.data"
    );
    assert(nested_choice_inner_cleanup_call != std::string::npos);
    assert(nested_choice_tail_deallocation != std::string::npos);
    assert(nested_choice_inner_cleanup_call < nested_choice_tail_deallocation);
    auto nested_owned_choice_element_cycle_ir = nested_owned_choice_element_recur_ir.ir_text.substr(
        nested_owned_choice_element_cycle,
        nested_owned_choice_element_main - nested_owned_choice_element_cycle
    );
    assert(
        nested_owned_choice_element_cycle_ir.find(
            "%holder.recur.current = phi %record.Outer"
        ) != std::string::npos
    );
    auto nested_choice_moved_tail_zero = nested_owned_choice_element_cycle_ir.find(
        "store { ptr, i64, i64 } zeroinitializer, ptr %holder.recur.cleanup.tail.moved.addr"
    );
    auto nested_choice_tail_edge_cleanup = nested_owned_choice_element_cycle_ir.find(
        "call void @__orison_owned_cleanup.Outer",
        nested_choice_moved_tail_zero
    );
    auto nested_choice_moved_inner_zero = nested_owned_choice_element_cycle_ir.find(
        "store %record.Inner zeroinitializer, ptr %holder.recur.cleanup.inner.moved.addr"
    );
    auto nested_choice_inner_edge_cleanup = nested_owned_choice_element_cycle_ir.find(
        "call void @__orison_owned_cleanup.Outer",
        nested_choice_moved_inner_zero
    );
    auto nested_choice_backedge = nested_owned_choice_element_cycle_ir.find("\nrecur.backedge:");
    assert(nested_choice_moved_tail_zero != std::string::npos);
    assert(nested_choice_tail_edge_cleanup != std::string::npos);
    assert(nested_choice_moved_inner_zero != std::string::npos);
    assert(nested_choice_inner_edge_cleanup != std::string::npos);
    assert(nested_choice_backedge != std::string::npos);
    assert(nested_choice_moved_tail_zero < nested_choice_tail_edge_cleanup);
    assert(nested_choice_tail_edge_cleanup < nested_choice_moved_inner_zero);
    assert(nested_choice_moved_inner_zero < nested_choice_inner_edge_cleanup);
    assert(nested_choice_inner_edge_cleanup < nested_choice_backedge);
    assert(nested_owned_choice_element_cycle_ir.find("call i32 @cycle") == std::string::npos);
    assert(nested_owned_choice_element_cycle_ir.find("br label %recur.header") != std::string::npos);

    auto owned_fixed_array_recur_ir = pipeline.emit_llvm(
        examples / "recur_owned_fixed_array_parameter_main.or"
    );
    assert(!owned_fixed_array_recur_ir.has_errors());
    auto owned_fixed_array_holder_cleanup = owned_fixed_array_recur_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Holder"
    );
    auto owned_fixed_array_cycle = owned_fixed_array_recur_ir.ir_text.find("define i32 @cycle");
    auto owned_fixed_array_main = owned_fixed_array_recur_ir.ir_text.find(
        "define i32 @main",
        owned_fixed_array_cycle
    );
    assert(owned_fixed_array_holder_cleanup != std::string::npos);
    assert(owned_fixed_array_cycle != std::string::npos);
    assert(owned_fixed_array_main != std::string::npos);
    auto owned_fixed_array_cleanup_ir = owned_fixed_array_recur_ir.ir_text.substr(
        owned_fixed_array_holder_cleanup,
        owned_fixed_array_cycle - owned_fixed_array_holder_cleanup
    );
    auto fixed_array_left_deallocation = owned_fixed_array_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Holder.drop.left.cleanup.data"
    );
    auto fixed_array_right_element_cleanup = owned_fixed_array_cleanup_ir.find(
        "call void @__orison_owned_cleanup.Payload"
    );
    auto fixed_array_right_deallocation = owned_fixed_array_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Holder.drop.right.cleanup.data"
    );
    assert(fixed_array_left_deallocation != std::string::npos);
    assert(fixed_array_right_element_cleanup != std::string::npos);
    assert(fixed_array_right_deallocation != std::string::npos);
    assert(fixed_array_left_deallocation < fixed_array_right_element_cleanup);
    assert(fixed_array_right_element_cleanup < fixed_array_right_deallocation);
    auto owned_fixed_array_cycle_ir = owned_fixed_array_recur_ir.ir_text.substr(
        owned_fixed_array_cycle,
        owned_fixed_array_main - owned_fixed_array_cycle
    );
    assert(
        owned_fixed_array_cycle_ir.find(
            "%holders.recur.current = phi [2 x %record.Holder]"
        ) != std::string::npos
    );
    auto replacement_element_zero_cleanup = owned_fixed_array_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        owned_fixed_array_cycle_ir.find("%holders.recur.cleanup.element0.addr")
    );
    auto moved_element_one_zero = owned_fixed_array_cycle_ir.find(
        "store %record.Holder zeroinitializer, ptr %holders.recur.cleanup.element1.addr"
    );
    auto moved_element_one_cleanup = owned_fixed_array_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        moved_element_one_zero
    );
    auto owned_fixed_array_backedge = owned_fixed_array_cycle_ir.find("\nrecur.backedge:");
    assert(replacement_element_zero_cleanup != std::string::npos);
    assert(moved_element_one_zero != std::string::npos);
    assert(moved_element_one_cleanup != std::string::npos);
    assert(owned_fixed_array_backedge != std::string::npos);
    assert(replacement_element_zero_cleanup < moved_element_one_zero);
    assert(moved_element_one_zero < moved_element_one_cleanup);
    assert(moved_element_one_cleanup < owned_fixed_array_backedge);
    assert(owned_fixed_array_cycle_ir.find("call i32 @cycle") == std::string::npos);
    assert(owned_fixed_array_cycle_ir.find("br label %recur.header") != std::string::npos);
    auto owned_fixed_array_cleanup_call = owned_fixed_array_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder"
    );
    for (auto cleanup_index = 0; cleanup_index < 3; ++cleanup_index) {
        assert(owned_fixed_array_cleanup_call != std::string::npos);
        owned_fixed_array_cleanup_call = owned_fixed_array_cycle_ir.find(
            "call void @__orison_owned_cleanup.Holder",
            owned_fixed_array_cleanup_call + 1
        );
    }
    assert(owned_fixed_array_cleanup_call != std::string::npos);
    assert(
        owned_fixed_array_cycle_ir.find(
            "call void @__orison_owned_cleanup.Holder",
            owned_fixed_array_cleanup_call + 1
        ) == std::string::npos
    );

    auto trivial_choice_element_fixed_array_recur_ir = pipeline.emit_llvm(
        examples / "recur_trivial_choice_element_record_fixed_array_parameter_main.or"
    );
    assert(!trivial_choice_element_fixed_array_recur_ir.has_errors());
    auto trivial_choice_fixed_array_cycle = trivial_choice_element_fixed_array_recur_ir.ir_text.find(
        "define i32 @cycle"
    );
    auto trivial_choice_fixed_array_main = trivial_choice_element_fixed_array_recur_ir.ir_text.find(
        "define i32 @main",
        trivial_choice_fixed_array_cycle
    );
    assert(trivial_choice_fixed_array_cycle != std::string::npos);
    assert(trivial_choice_fixed_array_main != std::string::npos);
    assert(
        trivial_choice_element_fixed_array_recur_ir.ir_text.find(
            "call void @__orison_dynamic_array_deallocate(ptr %Holder.drop.values.cleanup.data"
        ) != std::string::npos
    );
    assert(
        trivial_choice_element_fixed_array_recur_ir.ir_text.find("@__orison_owned_cleanup.Item") ==
        std::string::npos
    );
    auto trivial_choice_fixed_array_cycle_ir = trivial_choice_element_fixed_array_recur_ir.ir_text.substr(
        trivial_choice_fixed_array_cycle,
        trivial_choice_fixed_array_main - trivial_choice_fixed_array_cycle
    );
    assert(
        trivial_choice_fixed_array_cycle_ir.find(
            "%holders.recur.current = phi [2 x %record.Holder]"
        ) != std::string::npos
    );
    auto final_element_zero_cleanup = trivial_choice_fixed_array_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        trivial_choice_fixed_array_cycle_ir.find("%holders.owned_cleanup.element0.addr")
    );
    auto final_element_one_cleanup = trivial_choice_fixed_array_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        trivial_choice_fixed_array_cycle_ir.find("%holders.owned_cleanup.element1.addr")
    );
    auto trivial_choice_replacement_element_zero_cleanup = trivial_choice_fixed_array_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        trivial_choice_fixed_array_cycle_ir.find("%holders.recur.cleanup.element0.addr")
    );
    auto transferred_element_one_zero = trivial_choice_fixed_array_cycle_ir.find(
        "store %record.Holder zeroinitializer, ptr %holders.recur.cleanup.element1.addr"
    );
    auto transferred_element_one_cleanup = trivial_choice_fixed_array_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        transferred_element_one_zero
    );
    assert(final_element_zero_cleanup != std::string::npos);
    assert(final_element_one_cleanup != std::string::npos);
    assert(trivial_choice_replacement_element_zero_cleanup != std::string::npos);
    assert(transferred_element_one_zero != std::string::npos);
    assert(transferred_element_one_cleanup != std::string::npos);
    assert(final_element_zero_cleanup < final_element_one_cleanup);
    assert(trivial_choice_replacement_element_zero_cleanup < transferred_element_one_zero);
    assert(transferred_element_one_zero < transferred_element_one_cleanup);

    auto owned_choice_element_fixed_array_recur_ir = pipeline.emit_llvm(
        examples / "recur_owned_choice_element_record_fixed_array_parameter_main.or"
    );
    assert(!owned_choice_element_fixed_array_recur_ir.has_errors());
    auto fixed_array_item_cleanup = owned_choice_element_fixed_array_recur_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Item"
    );
    auto fixed_array_choice_holder_cleanup = owned_choice_element_fixed_array_recur_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Holder"
    );
    auto owned_choice_element_fixed_array_cycle = owned_choice_element_fixed_array_recur_ir.ir_text.find(
        "define i32 @cycle"
    );
    auto owned_choice_element_fixed_array_main = owned_choice_element_fixed_array_recur_ir.ir_text.find(
        "define i32 @main",
        owned_choice_element_fixed_array_cycle
    );
    assert(fixed_array_item_cleanup != std::string::npos);
    assert(fixed_array_choice_holder_cleanup != std::string::npos);
    assert(owned_choice_element_fixed_array_cycle != std::string::npos);
    assert(owned_choice_element_fixed_array_main != std::string::npos);
    assert(fixed_array_item_cleanup < fixed_array_choice_holder_cleanup);
    assert(fixed_array_choice_holder_cleanup < owned_choice_element_fixed_array_cycle);
    auto fixed_array_item_cleanup_ir = owned_choice_element_fixed_array_recur_ir.ir_text.substr(
        fixed_array_item_cleanup,
        fixed_array_choice_holder_cleanup - fixed_array_item_cleanup
    );
    auto fixed_array_item_active_tag = fixed_array_item_cleanup_ir.find(
        "%Item.drop.Ready.is_active = icmp eq i32"
    );
    auto fixed_array_item_payload_deallocation = fixed_array_item_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Item.drop.Ready.values.cleanup.data"
    );
    assert(fixed_array_item_active_tag != std::string::npos);
    assert(fixed_array_item_payload_deallocation != std::string::npos);
    assert(fixed_array_item_active_tag < fixed_array_item_payload_deallocation);
    auto fixed_array_choice_holder_cleanup_ir = owned_choice_element_fixed_array_recur_ir.ir_text.substr(
        fixed_array_choice_holder_cleanup,
        owned_choice_element_fixed_array_cycle - fixed_array_choice_holder_cleanup
    );
    auto fixed_array_item_cleanup_call = fixed_array_choice_holder_cleanup_ir.find(
        "call void @__orison_owned_cleanup.Item"
    );
    auto fixed_array_items_deallocation = fixed_array_choice_holder_cleanup_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr %Holder.drop.items.cleanup.data"
    );
    assert(fixed_array_item_cleanup_call != std::string::npos);
    assert(fixed_array_items_deallocation != std::string::npos);
    assert(fixed_array_item_cleanup_call < fixed_array_items_deallocation);
    auto owned_choice_element_fixed_array_cycle_ir = owned_choice_element_fixed_array_recur_ir.ir_text.substr(
        owned_choice_element_fixed_array_cycle,
        owned_choice_element_fixed_array_main - owned_choice_element_fixed_array_cycle
    );
    assert(
        owned_choice_element_fixed_array_cycle_ir.find(
            "%holders.recur.current = phi [2 x %record.Holder]"
        ) != std::string::npos
    );
    auto owned_choice_final_element_zero_cleanup = owned_choice_element_fixed_array_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        owned_choice_element_fixed_array_cycle_ir.find("%holders.owned_cleanup.element0.addr")
    );
    auto owned_choice_final_element_one_cleanup = owned_choice_element_fixed_array_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        owned_choice_element_fixed_array_cycle_ir.find("%holders.owned_cleanup.element1.addr")
    );
    auto owned_choice_replacement_element_zero_cleanup = owned_choice_element_fixed_array_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        owned_choice_element_fixed_array_cycle_ir.find("%holders.recur.cleanup.element0.addr")
    );
    auto owned_choice_transferred_element_one_zero = owned_choice_element_fixed_array_cycle_ir.find(
        "store %record.Holder zeroinitializer, ptr %holders.recur.cleanup.element1.addr"
    );
    auto owned_choice_transferred_element_one_cleanup = owned_choice_element_fixed_array_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        owned_choice_transferred_element_one_zero
    );
    assert(owned_choice_final_element_zero_cleanup != std::string::npos);
    assert(owned_choice_final_element_one_cleanup != std::string::npos);
    assert(owned_choice_replacement_element_zero_cleanup != std::string::npos);
    assert(owned_choice_transferred_element_one_zero != std::string::npos);
    assert(owned_choice_transferred_element_one_cleanup != std::string::npos);
    assert(owned_choice_final_element_zero_cleanup < owned_choice_final_element_one_cleanup);
    assert(owned_choice_replacement_element_zero_cleanup < owned_choice_transferred_element_one_zero);
    assert(owned_choice_transferred_element_one_zero < owned_choice_transferred_element_one_cleanup);
    assert(owned_choice_element_fixed_array_cycle_ir.find("call i32 @cycle") == std::string::npos);
    assert(owned_choice_element_fixed_array_cycle_ir.find("br label %recur.header") != std::string::npos);

    auto owned_choice_record_recur_ir = pipeline.emit_llvm(
        examples / "recur_owned_choice_record_parameter_main.or"
    );
    assert(!owned_choice_record_recur_ir.has_errors());
    auto owned_choice_record_cleanup = owned_choice_record_recur_ir.ir_text.find(
        "define void @__orison_owned_cleanup.Holder"
    );
    auto owned_choice_record_cycle = owned_choice_record_recur_ir.ir_text.find(
        "define i32 @cycle"
    );
    assert(owned_choice_record_cleanup != std::string::npos);
    assert(owned_choice_record_cycle != std::string::npos);
    auto owned_choice_record_cleanup_ir = owned_choice_record_recur_ir.ir_text.substr(
        owned_choice_record_cleanup,
        owned_choice_record_cycle - owned_choice_record_cleanup
    );
    assert(
        owned_choice_record_cleanup_ir.find(
            "%Holder.drop.buffer.Ready.is_active = icmp eq i32"
        ) != std::string::npos
    );
    assert(
        owned_choice_record_cleanup_ir.find(
            "call void @__orison_dynamic_array_deallocate"
        ) != std::string::npos
    );
    assert(
        owned_choice_record_recur_ir.ir_text.find(
            "%holder.recur.current = phi %record.Holder"
        ) != std::string::npos
    );

    auto owned_choice_record_array_recur_ir = pipeline.emit_llvm(
        examples / "recur_owned_choice_record_fixed_array_parameter_main.or"
    );
    assert(!owned_choice_record_array_recur_ir.has_errors());
    auto owned_choice_record_array_cycle = owned_choice_record_array_recur_ir.ir_text.find(
        "define i32 @cycle"
    );
    auto owned_choice_record_array_main = owned_choice_record_array_recur_ir.ir_text.find(
        "define i32 @main",
        owned_choice_record_array_cycle
    );
    assert(owned_choice_record_array_cycle != std::string::npos);
    assert(owned_choice_record_array_main != std::string::npos);
    auto owned_choice_record_array_cycle_ir = owned_choice_record_array_recur_ir.ir_text.substr(
        owned_choice_record_array_cycle,
        owned_choice_record_array_main - owned_choice_record_array_cycle
    );
    assert(
        owned_choice_record_array_cycle_ir.find(
            "%holders.recur.current = phi [2 x %record.Holder]"
        ) != std::string::npos
    );
    auto moved_choice_record_element = owned_choice_record_array_cycle_ir.find(
        "store %record.Holder zeroinitializer, ptr %holders.recur.cleanup.element1.addr"
    );
    auto moved_choice_record_cleanup = owned_choice_record_array_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        moved_choice_record_element
    );
    assert(moved_choice_record_element != std::string::npos);
    assert(moved_choice_record_cleanup != std::string::npos);
    assert(moved_choice_record_element < moved_choice_record_cleanup);
    assert(owned_choice_record_array_cycle_ir.find("call i32 @cycle") == std::string::npos);

    auto owned_choice_record_field_transfer_ir = pipeline.emit_llvm(
        examples / "recur_owned_choice_record_field_transfer_main.or"
    );
    assert(!owned_choice_record_field_transfer_ir.has_errors());
    auto owned_choice_record_field_cycle = owned_choice_record_field_transfer_ir.ir_text.find(
        "define i32 @cycle"
    );
    auto owned_choice_record_field_main = owned_choice_record_field_transfer_ir.ir_text.find(
        "define i32 @main",
        owned_choice_record_field_cycle
    );
    assert(owned_choice_record_field_cycle != std::string::npos);
    assert(owned_choice_record_field_main != std::string::npos);
    auto owned_choice_record_field_cycle_ir = owned_choice_record_field_transfer_ir.ir_text.substr(
        owned_choice_record_field_cycle,
        owned_choice_record_field_main - owned_choice_record_field_cycle
    );
    auto moved_first_choice = owned_choice_record_field_cycle_ir.find(
        "store { i32, { ptr, i64, i64 } } zeroinitializer, ptr %holder.recur.cleanup.first.moved.addr"
    );
    auto first_sibling_cleanup = owned_choice_record_field_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        moved_first_choice
    );
    auto moved_second_choice = owned_choice_record_field_cycle_ir.find(
        "store { i32, { ptr, i64, i64 } } zeroinitializer, ptr %holder.recur.cleanup.second.moved.addr"
    );
    auto second_sibling_cleanup = owned_choice_record_field_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        moved_second_choice
    );
    assert(moved_first_choice != std::string::npos);
    assert(first_sibling_cleanup != std::string::npos);
    assert(moved_second_choice != std::string::npos);
    assert(second_sibling_cleanup != std::string::npos);
    assert(moved_first_choice < first_sibling_cleanup);
    assert(moved_second_choice < second_sibling_cleanup);

    auto owned_choice_record_array_field_transfer_ir = pipeline.emit_llvm(
        examples / "recur_owned_choice_record_fixed_array_field_transfer_main.or"
    );
    assert(!owned_choice_record_array_field_transfer_ir.has_errors());
    auto owned_choice_record_array_field_cycle =
        owned_choice_record_array_field_transfer_ir.ir_text.find("define i32 @cycle");
    auto owned_choice_record_array_field_main =
        owned_choice_record_array_field_transfer_ir.ir_text.find(
            "define i32 @main",
            owned_choice_record_array_field_cycle
        );
    assert(owned_choice_record_array_field_cycle != std::string::npos);
    assert(owned_choice_record_array_field_main != std::string::npos);
    auto owned_choice_record_array_field_cycle_ir =
        owned_choice_record_array_field_transfer_ir.ir_text.substr(
            owned_choice_record_array_field_cycle,
            owned_choice_record_array_field_main - owned_choice_record_array_field_cycle
        );
    auto runtime_first_index_bounds = owned_choice_record_array_field_cycle_ir.find(
        "icmp ult i64 %first_index, 2"
    );
    auto moved_array_choice = owned_choice_record_array_field_cycle_ir.find(
        "store { i32, { ptr, i64, i64 } } zeroinitializer, ptr %tmp",
        runtime_first_index_bounds
    );
    auto first_local_storage = owned_choice_record_array_field_cycle_ir.find(
        "%first.addr = alloca { i32, { ptr, i64, i64 } }"
    );
    auto array_choice_sibling_cleanup = owned_choice_record_array_field_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        moved_array_choice
    );
    auto moved_second_array_choice = owned_choice_record_array_field_cycle_ir.find(
        "store { i32, { ptr, i64, i64 } } zeroinitializer, ptr %holders.element1.recur.cleanup.second.moved.addr"
    );
    auto second_local_storage = owned_choice_record_array_field_cycle_ir.find(
        "%second.addr = alloca { i32, { ptr, i64, i64 } }"
    );
    auto second_array_choice_sibling_cleanup = owned_choice_record_array_field_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder",
        moved_second_array_choice
    );
    assert(moved_array_choice != std::string::npos);
    assert(runtime_first_index_bounds != std::string::npos);
    assert(first_local_storage != std::string::npos);
    assert(array_choice_sibling_cleanup != std::string::npos);
    assert(moved_second_array_choice != std::string::npos);
    assert(second_local_storage != std::string::npos);
    assert(second_array_choice_sibling_cleanup != std::string::npos);
    assert(owned_choice_record_array_field_cycle_ir.find("%first.choice_dynamic_array_cleanup") == std::string::npos);
    assert(owned_choice_record_array_field_cycle_ir.find("%second.choice_dynamic_array_cleanup") == std::string::npos);
    assert(runtime_first_index_bounds < moved_array_choice);
    assert(moved_array_choice < first_local_storage);
    assert(first_local_storage < array_choice_sibling_cleanup);
    assert(array_choice_sibling_cleanup < moved_second_array_choice);
    assert(moved_second_array_choice < second_array_choice_sibling_cleanup);

    auto distinct_root_runtime_transfer_ir = pipeline.emit_llvm(
        examples / "runtime_indexed_typed_local_distinct_roots_main.or"
    );
    assert(!distinct_root_runtime_transfer_ir.has_errors());
    auto distinct_root_cycle = distinct_root_runtime_transfer_ir.ir_text.find("define i32 @cycle");
    auto distinct_root_main = distinct_root_runtime_transfer_ir.ir_text.find(
        "define i32 @main",
        distinct_root_cycle
    );
    assert(distinct_root_cycle != std::string::npos);
    assert(distinct_root_main != std::string::npos);
    auto distinct_root_cycle_ir = distinct_root_runtime_transfer_ir.ir_text.substr(
        distinct_root_cycle,
        distinct_root_main - distinct_root_cycle
    );
    auto left_runtime_bounds = distinct_root_cycle_ir.find("icmp ult i64 %left_index, 2");
    auto left_source_clear = distinct_root_cycle_ir.find(
        "store { i32, { ptr, i64, i64 } } zeroinitializer, ptr %tmp",
        left_runtime_bounds
    );
    auto left_local_storage = distinct_root_cycle_ir.find(
        "%selected_left.addr = alloca { i32, { ptr, i64, i64 } }"
    );
    auto right_runtime_bounds = distinct_root_cycle_ir.find("icmp ult i64 %right_index, 2");
    auto right_source_clear = distinct_root_cycle_ir.find(
        "store { i32, { ptr, i64, i64 } } zeroinitializer, ptr %tmp",
        right_runtime_bounds
    );
    auto right_local_storage = distinct_root_cycle_ir.find(
        "%selected_right.addr = alloca { i32, { ptr, i64, i64 } }"
    );
    auto left_root_cleanup = distinct_root_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder.examples.runtimeindexedtypedlocaldistinctrootsmain(ptr %left.recur.cleanup.element0",
        right_local_storage
    );
    auto right_root_cleanup = distinct_root_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder.examples.runtimeindexedtypedlocaldistinctrootsmain(ptr %right.recur.cleanup.element0",
        left_root_cleanup
    );
    auto recurrence_backedge = distinct_root_cycle_ir.find("recur.backedge:");
    assert(left_runtime_bounds != std::string::npos);
    assert(left_source_clear != std::string::npos);
    assert(left_local_storage != std::string::npos);
    assert(right_runtime_bounds != std::string::npos);
    assert(right_source_clear != std::string::npos);
    assert(right_local_storage != std::string::npos);
    assert(left_root_cleanup != std::string::npos);
    assert(right_root_cleanup != std::string::npos);
    assert(recurrence_backedge != std::string::npos);
    assert(distinct_root_cycle_ir.find("%left.recur.current = phi [2 x %record.Holder]") != std::string::npos);
    assert(distinct_root_cycle_ir.find("%right.recur.current = phi [2 x %record.Holder]") != std::string::npos);
    assert(left_runtime_bounds < left_source_clear);
    assert(left_source_clear < left_local_storage);
    assert(left_local_storage < right_runtime_bounds);
    assert(right_runtime_bounds < right_source_clear);
    assert(right_source_clear < right_local_storage);
    assert(right_local_storage < left_root_cleanup);
    assert(left_root_cleanup < right_root_cleanup);
    assert(right_root_cleanup < recurrence_backedge);

    auto same_root_disjoint_transfer_ir = pipeline.emit_llvm(
        examples / "runtime_indexed_typed_local_same_root_disjoint_main.or"
    );
    assert(!same_root_disjoint_transfer_ir.has_errors());
    auto same_root_cycle = same_root_disjoint_transfer_ir.ir_text.find("define i32 @cycle");
    auto same_root_main = same_root_disjoint_transfer_ir.ir_text.find("define i32 @main", same_root_cycle);
    assert(same_root_cycle != std::string::npos);
    assert(same_root_main != std::string::npos);
    auto same_root_cycle_ir = same_root_disjoint_transfer_ir.ir_text.substr(
        same_root_cycle,
        same_root_main - same_root_cycle
    );
    auto first_same_root_bounds = same_root_cycle_ir.find("icmp ult i64 %first_index, 2");
    auto first_same_root_clear = same_root_cycle_ir.find(
        "store { i32, { ptr, i64, i64 } } zeroinitializer, ptr %tmp",
        first_same_root_bounds
    );
    auto second_same_root_bounds = same_root_cycle_ir.find("icmp ult i64 %second_index, 2");
    auto second_same_root_clear = same_root_cycle_ir.find(
        "store { i32, { ptr, i64, i64 } } zeroinitializer, ptr %tmp",
        second_same_root_bounds
    );
    auto same_root_cleanup = same_root_cycle_ir.find(
        "call void @__orison_owned_cleanup.Holder.examples.runtimeindexedtypedlocalsamerootdisjointmain(ptr %holders.recur.cleanup.element0",
        second_same_root_clear
    );
    auto same_root_backedge = same_root_cycle_ir.find("recur.backedge:");
    assert(first_same_root_bounds != std::string::npos);
    assert(first_same_root_clear != std::string::npos);
    assert(second_same_root_bounds != std::string::npos);
    assert(second_same_root_clear != std::string::npos);
    assert(same_root_cleanup != std::string::npos);
    assert(same_root_backedge != std::string::npos);
    assert(same_root_cycle_ir.find("%holders.recur.current = phi [2 x %record.Holder]") != std::string::npos);
    assert(first_same_root_bounds < first_same_root_clear);
    assert(first_same_root_clear < second_same_root_bounds);
    assert(second_same_root_bounds < second_same_root_clear);
    assert(second_same_root_clear < same_root_cleanup);
    assert(same_root_cleanup < same_root_backedge);

    auto same_root_folded_transfer_ir = pipeline.emit_llvm(
        examples / "runtime_indexed_typed_local_same_root_folded_main.or"
    );
    assert(!same_root_folded_transfer_ir.has_errors());
    assert(same_root_folded_transfer_ir.ir_text.find("icmp ult i64 %first_index, 2") != std::string::npos);
    assert(same_root_folded_transfer_ir.ir_text.find("icmp ult i64 %second_index, 2") != std::string::npos);

    auto same_root_module_constant_ir = pipeline.emit_llvm(
        examples / "runtime_indexed_typed_local_same_root_module_constants_main.or"
    );
    assert(!same_root_module_constant_ir.has_errors());
    assert(same_root_module_constant_ir.ir_text.find("icmp ult i64 0, 2") != std::string::npos);
    assert(same_root_module_constant_ir.ir_text.find("icmp ult i64 1, 2") != std::string::npos);

    auto same_root_direct_folded_ir = pipeline.emit_llvm(
        examples / "runtime_indexed_typed_local_same_root_direct_folded_main.or"
    );
    assert(!same_root_direct_folded_ir.has_errors());
    assert(same_root_direct_folded_ir.ir_text.find("add i64 0, 0") != std::string::npos);
    assert(same_root_direct_folded_ir.ir_text.find("add i64 1, 0") != std::string::npos);

    auto same_root_widened_constants_ir = pipeline.emit_llvm(
        examples / "runtime_indexed_typed_local_same_root_widened_constants_main.or"
    );
    assert(!same_root_widened_constants_ir.has_errors());
    assert(same_root_widened_constants_ir.ir_text.find("zext i32 0 to i64") != std::string::npos);
    assert(same_root_widened_constants_ir.ir_text.find("zext i32 1 to i64") != std::string::npos);

    auto same_root_narrow_local_arithmetic_ir = pipeline.emit_llvm(
        examples / "runtime_indexed_typed_local_same_root_narrow_local_arithmetic_main.or"
    );
    assert(!same_root_narrow_local_arithmetic_ir.has_errors());
    assert(
        same_root_narrow_local_arithmetic_ir.ir_text.find("zext i32 %first_base to i64") !=
        std::string::npos
    );
    assert(
        same_root_narrow_local_arithmetic_ir.ir_text.find("zext i32 %second_base to i64") !=
        std::string::npos
    );

    auto same_root_contextual_literals_ir = pipeline.emit_llvm(
        examples / "runtime_indexed_typed_local_same_root_contextual_literals_main.or"
    );
    assert(!same_root_contextual_literals_ir.has_errors());
    assert(
        same_root_contextual_literals_ir.ir_text.find("zext i32 %first_base to i64") !=
        std::string::npos
    );
    assert(
        same_root_contextual_literals_ir.ir_text.find("zext i32 %second_base to i64") !=
        std::string::npos
    );

    auto same_root_negative_fixtures =
        std::filesystem::path(ORISON_SOURCE_DIR) / "tests" / "fixtures";
    auto same_root_equal_constants = pipeline.emit_llvm(
        same_root_negative_fixtures /
        "runtime_indexed_typed_local_same_root_equal_constants_rejected.or"
    );
    auto same_root_unproven = pipeline.emit_llvm(
        same_root_negative_fixtures /
        "runtime_indexed_typed_local_same_root_unproven_rejected.or"
    );
    auto same_root_equal_folded = pipeline.emit_llvm(
        same_root_negative_fixtures /
        "runtime_indexed_typed_local_same_root_equal_folded_rejected.or"
    );
    auto same_root_signed_widening = pipeline.emit_llvm(
        same_root_negative_fixtures /
        "runtime_indexed_typed_local_same_root_signed_widening_rejected.or"
    );
    auto same_root_equal_direct_folded = pipeline.emit_llvm(
        same_root_negative_fixtures /
        "runtime_indexed_typed_local_same_root_equal_direct_folded_rejected.or"
    );
    assert(same_root_equal_constants.has_errors());
    assert(same_root_unproven.has_errors());
    assert(same_root_equal_folded.has_errors());
    assert(same_root_signed_widening.has_errors());
    assert(same_root_equal_direct_folded.has_errors());
    assert(
        same_root_equal_constants.error_text.find("use after move: holders[second_index]") !=
        std::string::npos
    );
    assert(
        same_root_unproven.error_text.find("use after move: holders[second_index]") !=
        std::string::npos
    );
    assert(
        same_root_equal_folded.error_text.find("use after move: holders[second_index]") !=
        std::string::npos
    );
    assert(
        same_root_signed_widening.error_text.find(
            "use after move: holders[second_index]"
        ) != std::string::npos
    );
    assert(
        same_root_equal_direct_folded.error_text.find(
            "use after move: holders[(ONE - ONE)]"
        ) != std::string::npos
    );

    auto owned_choice_recur_ir = pipeline.emit_llvm(
        examples / "recur_owned_choice_parameter_main.or"
    );
    assert(!owned_choice_recur_ir.has_errors());
    auto owned_choice_cycle = owned_choice_recur_ir.ir_text.find("define i32 @cycle");
    auto owned_choice_main = owned_choice_recur_ir.ir_text.find("define i32 @main", owned_choice_cycle);
    assert(owned_choice_cycle != std::string::npos);
    assert(owned_choice_main != std::string::npos);
    auto owned_choice_cycle_ir = owned_choice_recur_ir.ir_text.substr(
        owned_choice_cycle,
        owned_choice_main - owned_choice_cycle
    );
    assert(
        owned_choice_cycle_ir.find(
            "%buffer.recur.current = phi { i32, { ptr, i64, i64 } }"
        ) != std::string::npos
    );
    auto owned_choice_tag_check_count = std::size_t {0};
    auto owned_choice_tag_check = owned_choice_cycle_ir.find(".is_active = icmp eq i32");
    while (owned_choice_tag_check != std::string::npos) {
        ++owned_choice_tag_check_count;
        owned_choice_tag_check = owned_choice_cycle_ir.find(
            ".is_active = icmp eq i32",
            owned_choice_tag_check + 1
        );
    }
    assert(owned_choice_tag_check_count == 4);
    auto owned_choice_next_phi = owned_choice_cycle_ir.find(
        "%buffer.recur.next = phi { i32, { ptr, i64, i64 } }"
    );
    assert(owned_choice_next_phi != std::string::npos);
    auto owned_choice_next_phi_end = owned_choice_cycle_ir.find('\n', owned_choice_next_phi);
    assert(owned_choice_next_phi_end != std::string::npos);
    auto owned_choice_next_phi_text = owned_choice_cycle_ir.substr(
        owned_choice_next_phi,
        owned_choice_next_phi_end - owned_choice_next_phi
    );
    assert(owned_choice_next_phi_text.find("%switch.case.3.0") != std::string::npos);
    assert(owned_choice_next_phi_text.find("%buffer.recur.current") != std::string::npos);
    assert(owned_choice_cycle_ir.find("choice_dynamic_array_cleanup.repeat1.payload") == std::string::npos);
    assert(owned_choice_cycle_ir.find("choice_dynamic_array_cleanup.repeat2.payload") != std::string::npos);
    assert(owned_choice_cycle_ir.find("choice_dynamic_array_cleanup.repeat3.payload") != std::string::npos);
    assert(owned_choice_cycle_ir.find("choice_dynamic_array_cleanup.repeat4.payload") != std::string::npos);
    assert(owned_choice_cycle_ir.find("call i32 @cycle") == std::string::npos);
    assert(owned_choice_cycle_ir.find("br label %recur.header") != std::string::npos);

    auto nested_owned_choice_recur_ir = pipeline.emit_llvm(
        examples / "recur_nested_owned_choice_parameter_main.or"
    );
    assert(!nested_owned_choice_recur_ir.has_errors());
    auto nested_owned_choice_cycle = nested_owned_choice_recur_ir.ir_text.find("define i32 @cycle");
    auto nested_owned_choice_main = nested_owned_choice_recur_ir.ir_text.find(
        "define i32 @main",
        nested_owned_choice_cycle
    );
    assert(nested_owned_choice_cycle != std::string::npos);
    assert(nested_owned_choice_main != std::string::npos);
    auto nested_owned_choice_cycle_ir = nested_owned_choice_recur_ir.ir_text.substr(
        nested_owned_choice_cycle,
        nested_owned_choice_main - nested_owned_choice_cycle
    );
    assert(
        nested_owned_choice_cycle_ir.find(
            "%envelope.recur.current = phi { i32, { i32, { ptr, i64, i64 } } }"
        ) != std::string::npos
    );
    assert(
        nested_owned_choice_cycle_ir.find(
            "envelope.Buffered.buffer.Ready.values.choice_dynamic_array_cleanup.nested0.is_active"
        ) != std::string::npos
    );
    assert(
        nested_owned_choice_cycle_ir.find("choice_dynamic_array_cleanup.repeat1.nested0") ==
        std::string::npos
    );
    assert(
        nested_owned_choice_cycle_ir.find("choice_dynamic_array_cleanup.repeat2.nested0") ==
        std::string::npos
    );
    assert(
        nested_owned_choice_cycle_ir.find("choice_dynamic_array_cleanup.repeat3.nested0") !=
        std::string::npos
    );
    auto nested_owned_choice_next_phi = nested_owned_choice_cycle_ir.find(
        "%envelope.recur.next = phi { i32, { i32, { ptr, i64, i64 } } }"
    );
    assert(nested_owned_choice_next_phi != std::string::npos);
    auto nested_owned_choice_next_phi_end = nested_owned_choice_cycle_ir.find(
        '\n',
        nested_owned_choice_next_phi
    );
    assert(nested_owned_choice_next_phi_end != std::string::npos);
    auto nested_owned_choice_next_phi_text = nested_owned_choice_cycle_ir.substr(
        nested_owned_choice_next_phi,
        nested_owned_choice_next_phi_end - nested_owned_choice_next_phi
    );
    assert(nested_owned_choice_next_phi_text.find("%switch.case.5.0") != std::string::npos);
    assert(nested_owned_choice_next_phi_text.find("%envelope.recur.current") != std::string::npos);
    auto nested_owned_choice_deallocation_count = std::size_t {0};
    auto nested_owned_choice_deallocation = nested_owned_choice_cycle_ir.find(
        "call void @__orison_dynamic_array_deallocate"
    );
    while (nested_owned_choice_deallocation != std::string::npos) {
        ++nested_owned_choice_deallocation_count;
        nested_owned_choice_deallocation = nested_owned_choice_cycle_ir.find(
            "call void @__orison_dynamic_array_deallocate",
            nested_owned_choice_deallocation + 1
        );
    }
    assert(nested_owned_choice_deallocation_count == 5);
    assert(nested_owned_choice_cycle_ir.find("call i32 @cycle") == std::string::npos);
    assert(nested_owned_choice_cycle_ir.find("br label %recur.header") != std::string::npos);

    auto trivial_array_recur_ir = pipeline.emit_llvm(
        examples / "recur_trivial_fixed_array_parameter_main.or"
    );
    assert(!trivial_array_recur_ir.has_errors());
    auto trivial_array_cycle = trivial_array_recur_ir.ir_text.find("define i32 @cycle");
    auto trivial_array_main = trivial_array_recur_ir.ir_text.find("define i32 @main", trivial_array_cycle);
    assert(trivial_array_cycle != std::string::npos);
    assert(trivial_array_main != std::string::npos);
    auto trivial_array_cycle_ir = trivial_array_recur_ir.ir_text.substr(
        trivial_array_cycle,
        trivial_array_main - trivial_array_cycle
    );
    assert(
        trivial_array_cycle_ir.find("%values.recur.current = phi [2 x %record.Payload]") !=
        std::string::npos
    );
    assert(
        trivial_array_cycle_ir.find(
            "store [2 x %record.Payload] %values.recur.current, ptr %values.addr"
        ) != std::string::npos
    );
    auto trivial_array_next_phi = trivial_array_cycle_ir.find(
        "%values.recur.next = phi [2 x %record.Payload]"
    );
    assert(trivial_array_next_phi != std::string::npos);
    auto trivial_array_next_phi_end = trivial_array_cycle_ir.find('\n', trivial_array_next_phi);
    assert(trivial_array_next_phi_end != std::string::npos);
    auto trivial_array_next_phi_text = trivial_array_cycle_ir.substr(
        trivial_array_next_phi,
        trivial_array_next_phi_end - trivial_array_next_phi
    );
    assert(trivial_array_next_phi_text.find("%if.then.") != std::string::npos);
    assert(trivial_array_next_phi_text.find("%if.else.") != std::string::npos);
    assert(trivial_array_next_phi_text.find("%values.recur.current") != std::string::npos);
    assert(trivial_array_cycle_ir.find("call void @__orison_owned_cleanup") == std::string::npos);
    assert(trivial_array_cycle_ir.find("call void @__orison_dynamic_array_deallocate") == std::string::npos);

    auto trivial_choice_recur_ir = pipeline.emit_llvm(
        examples / "recur_trivial_choice_parameter_main.or"
    );
    assert(!trivial_choice_recur_ir.has_errors());
    auto trivial_choice_cycle = trivial_choice_recur_ir.ir_text.find("define i32 @cycle");
    auto trivial_choice_main = trivial_choice_recur_ir.ir_text.find("define i32 @main", trivial_choice_cycle);
    assert(trivial_choice_cycle != std::string::npos);
    assert(trivial_choice_main != std::string::npos);
    auto trivial_choice_cycle_ir = trivial_choice_recur_ir.ir_text.substr(
        trivial_choice_cycle,
        trivial_choice_main - trivial_choice_cycle
    );
    assert(trivial_choice_cycle_ir.find("%state.recur.current = phi { i32, i32 }") != std::string::npos);
    assert(
        trivial_choice_cycle_ir.find(
            "store { i32, i32 } %state.recur.current, ptr %state.addr"
        ) != std::string::npos
    );
    auto trivial_choice_next_phi = trivial_choice_cycle_ir.find(
        "%state.recur.next = phi { i32, i32 }"
    );
    assert(trivial_choice_next_phi != std::string::npos);
    auto trivial_choice_next_phi_end = trivial_choice_cycle_ir.find('\n', trivial_choice_next_phi);
    assert(trivial_choice_next_phi_end != std::string::npos);
    auto trivial_choice_next_phi_text = trivial_choice_cycle_ir.substr(
        trivial_choice_next_phi,
        trivial_choice_next_phi_end - trivial_choice_next_phi
    );
    assert(trivial_choice_next_phi_text.find("%if.then.") != std::string::npos);
    assert(trivial_choice_next_phi_text.find("%if.else.") != std::string::npos);
    assert(trivial_choice_next_phi_text.find("%state.recur.current") != std::string::npos);
    assert(trivial_choice_cycle_ir.find("choice_dynamic_array_cleanup") == std::string::npos);
    assert(trivial_choice_cycle_ir.find("call void @__orison_owned_cleanup") == std::string::npos);
    assert(trivial_choice_cycle_ir.find("call void @__orison_dynamic_array_deallocate") == std::string::npos);

    auto view_descriptor_ir = pipeline.emit_llvm(examples / "view_descriptor_reads.or");
    assert(!view_descriptor_ir.has_errors());
    assert(view_descriptor_ir.ir_text.find("define i64 @count({ ptr, i64 } %values)") != std::string::npos);
    assert(view_descriptor_ir.ir_text.find("define i32 @first({ ptr, i64 } %values)") != std::string::npos);
    assert(view_descriptor_ir.ir_text.find("define i32 @sum({ ptr, i64 } %values)") != std::string::npos);
    assert(
        view_descriptor_ir.ir_text.find(
            "define { ptr, i64 } @__orison_method.examples.viewdescriptor.UInt32.forward_view(i32 %this, { ptr, i64 } %values)"
        ) != std::string::npos
    );
    assert(
        view_descriptor_ir.ir_text.find(
            "call { ptr, i64 } @__orison_method.examples.viewdescriptor.UInt32.forward_view(i32 %seed, { ptr, i64 } %values)"
        ) != std::string::npos
    );
    assert(
        view_descriptor_ir.ir_text.find(
            "define { ptr, i64 } @__orison_method.examples.viewdescriptor.ViewBucket.forward_view(ptr %this, { ptr, i64 } %values)"
        ) != std::string::npos
    );
    assert(
        view_descriptor_ir.ir_text.find(
            "call { ptr, i64 } @__orison_method.examples.viewdescriptor.ViewBucket.forward_view(ptr"
        ) != std::string::npos
    );
    assert(
        view_descriptor_ir.ir_text.find("getelementptr %record.ViewWrapper, ptr %wrapper.addr") !=
        std::string::npos
    );
    assert(
        view_descriptor_ir.ir_text.find("getelementptr [2 x %record.ViewBucket], ptr") !=
        std::string::npos
    );
    auto view_descriptor_object =
        orison::lowering::LlvmObjectEmitter {}.emit(view_descriptor_ir.ir_text);
    assert(!view_descriptor_object.has_errors());
    assert(!view_descriptor_object.object_bytes.empty());

    auto dynamic_array_parameter_ir = pipeline.emit_llvm(examples / "dynamic_array_parameter_reads.or");
    assert(!dynamic_array_parameter_ir.has_errors());
    assert(
        dynamic_array_parameter_ir.ir_text.find("define i64 @count({ ptr, i64, i64 } %values)") !=
        std::string::npos
    );
    assert(
        dynamic_array_parameter_ir.ir_text.find(
            "%values.dynamic_array_index0.in_bounds = icmp ult i64 0, %values.dynamic_array_index0.length"
        ) != std::string::npos
    );
    assert(
        dynamic_array_parameter_ir.ir_text.find(
            "%values.sequence_for0.value = load i32, ptr %values.sequence_for0.element.addr"
        ) != std::string::npos
    );

    auto owned_dynamic_array_parameter_example =
        pipeline.emit_llvm(examples / "dynamic_array_owned_parameter.or");
    assert(!owned_dynamic_array_parameter_example.has_errors());
    assert(
        find_owned_cleanup_ir(
            owned_dynamic_array_parameter_example.ir_text,
            "define void",
            "Payload",
            "(ptr %value)"
        ) != std::string::npos
    );
    assert(
        owned_dynamic_array_parameter_example.ir_text.find("method.Payload.drop") ==
        std::string::npos
    );

    auto owned_dynamic_array_replacement_example =
        pipeline.emit_llvm(examples / "local_dynamic_array_owned_replacement.or");
    assert(!owned_dynamic_array_replacement_example.has_errors());
    assert(
        find_owned_cleanup_ir(
            owned_dynamic_array_replacement_example.ir_text,
            "call void",
            "Payload",
            "(ptr %items.dynamic_array_assign"
        ) != std::string::npos
    );
    assert(
        owned_dynamic_array_replacement_example.ir_text.find("method.Payload.drop") ==
        std::string::npos
    );

    auto fixtures = std::filesystem::path(ORISON_SOURCE_DIR) / "tests" / "fixtures";
    auto owned_dynamic_array_parameter =
        pipeline.emit_llvm(fixtures / "dynamic_array_owned_parameter_missing_drop.or");
    assert(!owned_dynamic_array_parameter.has_errors());
    assert(
        owned_dynamic_array_parameter.ir_text.find("define i32 @use_items({ ptr, i64, i64 } %items)") !=
        std::string::npos
    );

    auto computed_dynamic_array_iterable =
        pipeline.emit_llvm(
            fixtures / "dynamic_array_computed_iterable_lowered.or",
            orison::pipeline::CompilePipelineOptions {
                .fixture_derive_dynamic_array_cleanup_from_semantics = true,
            }
        );
    assert(!computed_dynamic_array_iterable.has_errors());
    assert(
        computed_dynamic_array_iterable.ir_text.find(
            "%computed_dynamic_array_selection.0.descriptor = phi { ptr, i64, i64 }"
        ) != std::string::npos
    );
    assert(
        computed_dynamic_array_iterable.ir_text.find(
            "call void @__orison_dynamic_array_deallocate"
        ) != std::string::npos
    );
    auto computed_dynamic_array_local_same_owner_iterable =
        pipeline.emit_llvm(fixtures / "dynamic_array_computed_local_same_owner_iterable.or");
    assert(!computed_dynamic_array_local_same_owner_iterable.has_errors());
    assert(
        computed_dynamic_array_local_same_owner_iterable.ir_text.find(
            "items.computed_for.0.condition:\n"
        ) != std::string::npos
    );
    assert(
        computed_dynamic_array_local_same_owner_iterable.ir_text.find(
            "items.computed_for.0.body:\n"
        ) != std::string::npos
    );
    assert(
        computed_dynamic_array_local_same_owner_iterable.ir_text.find(
            "items.computed_for.0.exit:\n"
        ) != std::string::npos
    );

    auto computed_same_owner_dynamic_array_iterable =
        pipeline.emit_llvm(
            fixtures / "dynamic_array_computed_same_owner_iterable.or"
        );
    assert(!computed_same_owner_dynamic_array_iterable.has_errors());
    assert(
        computed_same_owner_dynamic_array_iterable.ir_text.find(
            "define i32 @sum_words(i1 %flag, { ptr, i64, i64 } %items)"
        ) != std::string::npos
    );
    assert(
        computed_same_owner_dynamic_array_iterable.ir_text.find(
            "items.computed_for.0.condition:\n"
        ) != std::string::npos
    );
    assert(
        computed_same_owner_dynamic_array_iterable.ir_text.find(
            "items.computed_for.0.body:\n"
        ) != std::string::npos
    );
    assert(
        computed_same_owner_dynamic_array_iterable.ir_text.find(
            "items.computed_for.0.exit:\n"
        ) != std::string::npos
    );
    assert(
        computed_same_owner_dynamic_array_iterable.ir_text.find(
            "items.computed_for.0.cleanup.resume.call"
        ) == std::string::npos
    );
    auto same_owner_first_deallocate = computed_same_owner_dynamic_array_iterable.ir_text.find(
        "call void @__orison_dynamic_array_deallocate"
    );
    assert(same_owner_first_deallocate != std::string::npos);
    assert(
        computed_same_owner_dynamic_array_iterable.ir_text.find(
            "call void @__orison_dynamic_array_deallocate",
            same_owner_first_deallocate + 1
        ) == std::string::npos
    );
    assert(
        computed_same_owner_dynamic_array_iterable.ir_text.find(
            "store { ptr, i64, i64 } zeroinitializer, ptr %items.addr"
        ) != std::string::npos
    );

    auto computed_nested_same_owner_dynamic_array_iterable =
        pipeline.emit_llvm(
            fixtures / "dynamic_array_computed_nested_same_owner_iterable.or"
        );
    assert(!computed_nested_same_owner_dynamic_array_iterable.has_errors());
    assert(
        computed_nested_same_owner_dynamic_array_iterable.ir_text.find(
            "define i32 @sum_words(i1 %flag, i1 %other_flag, { ptr, i64, i64 } %items)"
        ) != std::string::npos
    );
    assert(
        computed_nested_same_owner_dynamic_array_iterable.ir_text.find(
            "items.computed_for.0.condition:\n"
        ) != std::string::npos
    );
    assert(
        computed_nested_same_owner_dynamic_array_iterable.ir_text.find(
            "items.computed_for.0.body:\n"
        ) != std::string::npos
    );
    assert(
        computed_nested_same_owner_dynamic_array_iterable.ir_text.find(
            "items.computed_for.0.exit:\n"
        ) != std::string::npos
    );
    assert(
        computed_nested_same_owner_dynamic_array_iterable.ir_text.find(
            "items.computed_for.0.cleanup.resume.call"
        ) == std::string::npos
    );
    auto nested_same_owner_first_deallocate =
        computed_nested_same_owner_dynamic_array_iterable.ir_text.find(
            "call void @__orison_dynamic_array_deallocate"
        );
    assert(nested_same_owner_first_deallocate != std::string::npos);
    assert(
        computed_nested_same_owner_dynamic_array_iterable.ir_text.find(
            "call void @__orison_dynamic_array_deallocate",
            nested_same_owner_first_deallocate + 1
        ) == std::string::npos
    );
    assert(
        computed_nested_same_owner_dynamic_array_iterable.ir_text.find(
            "store { ptr, i64, i64 } zeroinitializer, ptr %items.addr"
        ) != std::string::npos
    );

    auto computed_nested_owner_mismatch_dynamic_array_iterable =
        pipeline.emit_llvm(
            fixtures / "dynamic_array_computed_nested_owner_mismatch_iterable_rejected.or"
        );
    assert(computed_nested_owner_mismatch_dynamic_array_iterable.has_errors());
    assert(
        computed_nested_owner_mismatch_dynamic_array_iterable.error_text.find(
            "computed DynamicArray ownership plan ternary branch owner mismatch source DynamicArray<UInt32> "
            "element UInt32 owners items items other [ownership join blocked] [cleanup owner blocked] (metadata only)"
        ) != std::string::npos
    );
    assert(
        computed_nested_owner_mismatch_dynamic_array_iterable.error_text.find(
            "computed DynamicArray descriptor handoff plan ownership join blocked source DynamicArray<UInt32> "
            "element UInt32 [descriptor storage blocked] [cleanup owner blocked] "
            "[lowering disabled] (metadata only)"
        ) != std::string::npos
    );

    auto computed_local_nested_owner_mismatch_dynamic_array_iterable =
        pipeline.emit_llvm(
            fixtures / "dynamic_array_computed_local_nested_owner_mismatch_iterable_rejected.or",
            orison::pipeline::CompilePipelineOptions {
                .dynamic_array_production_construction_lowering_enabled = true,
                .dynamic_array_production_for_lowering_enabled = true,
                .computed_dynamic_array_local_cleanup_call_insertion_enabled = true,
            }
        );
    assert(computed_local_nested_owner_mismatch_dynamic_array_iterable.has_errors());
    assert(
        computed_local_nested_owner_mismatch_dynamic_array_iterable.error_text.find(
            "computed DynamicArray ownership plan ternary branch owner mismatch source DynamicArray<UInt32> "
            "element UInt32 owners items items other [ownership join blocked] [cleanup owner blocked] (metadata only)"
        ) != std::string::npos
    );
    assert(
        computed_local_nested_owner_mismatch_dynamic_array_iterable.error_text.find(
            "computed DynamicArray descriptor handoff plan ownership join blocked source DynamicArray<UInt32> "
            "element UInt32 [descriptor storage blocked] [cleanup owner blocked] "
            "[lowering disabled] (metadata only)"
        ) != std::string::npos
    );

    auto computed_local_same_owner_dynamic_array_iterable =
        pipeline.emit_llvm(
            fixtures / "dynamic_array_computed_local_same_owner_iterable.or",
            orison::pipeline::CompilePipelineOptions {
                .dynamic_array_production_construction_lowering_enabled = true,
                .dynamic_array_production_for_lowering_enabled = true,
                .computed_dynamic_array_local_cleanup_call_insertion_enabled = true,
            }
        );
    assert(!computed_local_same_owner_dynamic_array_iterable.has_errors());
    assert(
        computed_local_same_owner_dynamic_array_iterable.ir_text.find(
            "items.computed_for.0.condition:\n"
        ) != std::string::npos
    );
    assert(
        computed_local_same_owner_dynamic_array_iterable.ir_text.find(
            "items.computed_for.0.body:\n"
        ) != std::string::npos
    );
    assert(
        computed_local_same_owner_dynamic_array_iterable.ir_text.find(
            "items.computed_for.0.exit:\n"
        ) != std::string::npos
    );
    assert(
        computed_local_same_owner_dynamic_array_iterable.ir_text.find(
            "  ; cleanup state handoff acquire operation items.computed_for.0.cleanup.acquire "
            "from items to items.loop.entry [cleanup calls enabled]\n"
        ) != std::string::npos
    );
    assert(
        computed_local_same_owner_dynamic_array_iterable.ir_text.find(
            "  ; cleanup state handoff resume operation items.computed_for.0.cleanup.resume "
            "from items.loop.entry to items [cleanup calls enabled]\n"
        ) != std::string::npos
    );
    assert(
        computed_local_same_owner_dynamic_array_iterable.ir_text.find(
            "  call void @__orison_dynamic_array_deallocate(ptr %items.computed_for.0.data, "
            "i64 4, i64 %items.computed_for.0.capacity)\n"
        ) != std::string::npos
    );
    assert(
        computed_local_same_owner_dynamic_array_iterable.ir_text.find(
            "  store { ptr, i64, i64 } zeroinitializer, ptr %items.addr\n"
        ) != std::string::npos
    );

    auto computed_local_nested_same_owner_dynamic_array_iterable =
        pipeline.emit_llvm(
            fixtures / "dynamic_array_computed_local_nested_same_owner_iterable.or",
            orison::pipeline::CompilePipelineOptions {
                .dynamic_array_production_construction_lowering_enabled = true,
                .dynamic_array_production_for_lowering_enabled = true,
                .computed_dynamic_array_local_cleanup_call_insertion_enabled = true,
            }
        );
    assert(!computed_local_nested_same_owner_dynamic_array_iterable.has_errors());
    assert(
        computed_local_nested_same_owner_dynamic_array_iterable.ir_text.find(
            "define i32 @sum_words(i1 %flag, i1 %other_flag)"
        ) != std::string::npos
    );
    assert(
        computed_local_nested_same_owner_dynamic_array_iterable.ir_text.find(
            "items.computed_for.0.condition:\n"
        ) != std::string::npos
    );
    assert(
        computed_local_nested_same_owner_dynamic_array_iterable.ir_text.find(
            "items.computed_for.0.body:\n"
        ) != std::string::npos
    );
    assert(
        computed_local_nested_same_owner_dynamic_array_iterable.ir_text.find(
            "items.computed_for.0.exit:\n"
        ) != std::string::npos
    );
    assert(
        computed_local_nested_same_owner_dynamic_array_iterable.ir_text.find(
            "  ; cleanup state handoff acquire operation items.computed_for.0.cleanup.acquire "
            "from items to items.loop.entry [cleanup calls enabled]\n"
        ) != std::string::npos
    );
    assert(
        computed_local_nested_same_owner_dynamic_array_iterable.ir_text.find(
            "  call void @__orison_dynamic_array_deallocate(ptr %items.computed_for.0.data, "
            "i64 4, i64 %items.computed_for.0.capacity)\n"
        ) != std::string::npos
    );

    auto computed_local_same_owner_dynamic_array_example =
        pipeline.emit_llvm(examples / "local_dynamic_array_computed_for.or");
    assert(!computed_local_same_owner_dynamic_array_example.has_errors());
    assert(
        computed_local_same_owner_dynamic_array_example.ir_text.find(
            "define i32 @main()"
        ) != std::string::npos
    );
    assert(
        computed_local_same_owner_dynamic_array_example.ir_text.find(
            "items.computed_for.0.condition:\n"
        ) != std::string::npos
    );
    assert(
        computed_local_same_owner_dynamic_array_example.ir_text.find(
            "items.computed_for.0.body:\n"
        ) != std::string::npos
    );
    assert(
        computed_local_same_owner_dynamic_array_example.ir_text.find(
            "items.computed_for.0.exit:\n"
        ) != std::string::npos
    );
    assert(
        computed_local_same_owner_dynamic_array_example.ir_text.find(
            "  ; cleanup state handoff acquire operation items.computed_for.0.cleanup.acquire "
            "from items to items.loop.entry [cleanup calls enabled]\n"
        ) != std::string::npos
    );
    auto const scalar_example_deallocation =
        computed_local_same_owner_dynamic_array_example.ir_text.find(
            "call void @__orison_dynamic_array_deallocate(ptr %items.computed_for.0.data"
        );
    auto const scalar_example_finalization =
        computed_local_same_owner_dynamic_array_example.ir_text.find(
            "store { ptr, i64, i64 } zeroinitializer, ptr %items.addr",
            scalar_example_deallocation
        );
    assert(scalar_example_deallocation != std::string::npos);
    assert(scalar_example_finalization != std::string::npos);
    assert(scalar_example_deallocation < scalar_example_finalization);

    auto owned_computed_local_same_owner_dynamic_array_example =
        pipeline.emit_llvm(examples / "local_dynamic_array_owned_computed_for.or");
    assert(!owned_computed_local_same_owner_dynamic_array_example.has_errors());
    assert(
        owned_computed_local_same_owner_dynamic_array_example.ir_text.find(
            "define i32 @main()"
        ) != std::string::npos
    );
    assert(
        owned_computed_local_same_owner_dynamic_array_example.ir_text.find(
            "%record.Payload = type { i64 }"
        ) != std::string::npos
    );
    assert(
        owned_computed_local_same_owner_dynamic_array_example.ir_text.find(
            "items.computed_for.2.condition:\n"
        ) != std::string::npos
    );
    assert(
        owned_computed_local_same_owner_dynamic_array_example.ir_text.find(
            "items.computed_for.2.body:\n"
        ) != std::string::npos
    );
    assert(
        owned_computed_local_same_owner_dynamic_array_example.ir_text.find(
            "items.computed_for.2.exit:\n"
        ) != std::string::npos
    );
    auto const owned_example_drop =
        find_owned_cleanup_ir(
            owned_computed_local_same_owner_dynamic_array_example.ir_text,
            "call void",
            "Payload",
            "(ptr %items.computed_dynamic_array_cleanup"
        );
    auto const owned_example_deallocation =
        owned_computed_local_same_owner_dynamic_array_example.ir_text.find(
            "call void @__orison_dynamic_array_deallocate(ptr %items.computed_for.2.data",
            owned_example_drop
        );
    auto const owned_example_finalization =
        owned_computed_local_same_owner_dynamic_array_example.ir_text.find(
            "store { ptr, i64, i64 } zeroinitializer, ptr %items.addr",
            owned_example_deallocation
        );
    assert(owned_example_drop != std::string::npos);
    assert(owned_example_deallocation != std::string::npos);
    assert(owned_example_finalization != std::string::npos);
    assert(
        owned_computed_local_same_owner_dynamic_array_example.ir_text.find("method.Payload.drop") ==
        std::string::npos
    );
    assert(owned_example_drop < owned_example_deallocation);
    assert(owned_example_deallocation < owned_example_finalization);

    auto computed_local_nested_same_owner_dynamic_array_example =
        pipeline.emit_llvm(examples / "local_dynamic_array_nested_computed_for.or");
    assert(!computed_local_nested_same_owner_dynamic_array_example.has_errors());
    assert(
        computed_local_nested_same_owner_dynamic_array_example.ir_text.find(
            "define i32 @main()"
        ) != std::string::npos
    );
    assert(
        computed_local_nested_same_owner_dynamic_array_example.ir_text.find(
            "items.computed_for.2.condition:\n"
        ) != std::string::npos
    );
    assert(
        computed_local_nested_same_owner_dynamic_array_example.ir_text.find(
            "items.computed_for.2.body:\n"
        ) != std::string::npos
    );
    assert(
        computed_local_nested_same_owner_dynamic_array_example.ir_text.find(
            "items.computed_for.2.exit:\n"
        ) != std::string::npos
    );
    assert(
        computed_local_nested_same_owner_dynamic_array_example.ir_text.find(
            "call void @__orison_dynamic_array_grow"
        ) != std::string::npos
    );
    assert(
        computed_local_nested_same_owner_dynamic_array_example.ir_text.find(
            "  call void @__orison_dynamic_array_deallocate(ptr %items.computed_for.2.data, "
            "i64 4, i64 %items.computed_for.2.capacity)\n"
        ) != std::string::npos
    );
    assert(
        computed_local_nested_same_owner_dynamic_array_example.ir_text.find(
            "store { ptr, i64, i64 } zeroinitializer, ptr %items.addr"
        ) != std::string::npos
    );

    auto owned_computed_local_nested_same_owner_dynamic_array_example =
        pipeline.emit_llvm(examples / "local_dynamic_array_owned_nested_computed_for.or");
    assert(!owned_computed_local_nested_same_owner_dynamic_array_example.has_errors());
    assert(
        owned_computed_local_nested_same_owner_dynamic_array_example.ir_text.find(
            "define i32 @main()"
        ) != std::string::npos
    );
    assert(
        owned_computed_local_nested_same_owner_dynamic_array_example.ir_text.find(
            "%record.Payload = type { i32 }"
        ) != std::string::npos
    );
    assert(
        owned_computed_local_nested_same_owner_dynamic_array_example.ir_text.find(
            "items.computed_for.2.condition:\n"
        ) != std::string::npos
    );
    assert(
        owned_computed_local_nested_same_owner_dynamic_array_example.ir_text.find(
            "items.computed_for.2.body:\n"
        ) != std::string::npos
    );
    assert(
        owned_computed_local_nested_same_owner_dynamic_array_example.ir_text.find(
            "items.computed_for.2.exit:\n"
        ) != std::string::npos
    );
    auto const owned_nested_drop =
        find_owned_cleanup_ir(
            owned_computed_local_nested_same_owner_dynamic_array_example.ir_text,
            "call void",
            "Payload",
            "(ptr %items.computed_dynamic_array_cleanup"
        );
    auto const owned_nested_deallocation =
        owned_computed_local_nested_same_owner_dynamic_array_example.ir_text.find(
            "call void @__orison_dynamic_array_deallocate(ptr %items.computed_for.2.data",
            owned_nested_drop
        );
    auto const owned_nested_finalization =
        owned_computed_local_nested_same_owner_dynamic_array_example.ir_text.find(
            "store { ptr, i64, i64 } zeroinitializer, ptr %items.addr",
            owned_nested_deallocation
        );
    assert(owned_nested_drop != std::string::npos);
    assert(owned_nested_deallocation != std::string::npos);
    assert(owned_nested_finalization != std::string::npos);
    assert(
        owned_computed_local_nested_same_owner_dynamic_array_example.ir_text.find("method.Payload.drop") ==
        std::string::npos
    );
    assert(owned_nested_drop < owned_nested_deallocation);
    assert(owned_nested_deallocation < owned_nested_finalization);

    auto choice_dynamic_array_payload =
        pipeline.emit_llvm(fixtures / "choice_dynamic_array_payload.or");
    assert(!choice_dynamic_array_payload.has_errors());
    assert(
        choice_dynamic_array_payload.ir_text.find(
            "define void @make_buffer(ptr sret({ i32, { ptr, i64, i64 } }) %__orison_return, "
            "{ ptr, i64, i64 } %values)"
        ) != std::string::npos
    );
    assert(
        choice_dynamic_array_payload.ir_text.find("call void @__orison_dynamic_array_deallocate") ==
        std::string::npos
    );

    auto choice_dynamic_array_payload_parameter =
        pipeline.emit_llvm(fixtures / "choice_dynamic_array_payload_parameter.or");
    assert(!choice_dynamic_array_payload_parameter.has_errors());
    assert(
        choice_dynamic_array_payload_parameter.ir_text.find(
            "define i32 @consume({ i32, { ptr, i64, i64 } } %buffer)"
        ) != std::string::npos
    );

    auto choice_dynamic_array_payload_let =
        pipeline.emit_llvm(fixtures / "choice_dynamic_array_payload_let.or");
    assert(!choice_dynamic_array_payload_let.has_errors());
    assert(
        choice_dynamic_array_payload_let.ir_text.find(
            "%buffer.addr = alloca { i32, { ptr, i64, i64 } }"
        ) != std::string::npos
    );

    auto choice_dynamic_array_payload_var =
        pipeline.emit_llvm(fixtures / "choice_dynamic_array_payload_var.or");
    assert(!choice_dynamic_array_payload_var.has_errors());
    assert(
        choice_dynamic_array_payload_var.ir_text.find(
            "%buffer.addr = alloca { i32, { ptr, i64, i64 } }"
        ) != std::string::npos
    );

    auto choice_dynamic_array_owned_payload =
        pipeline.emit_llvm(fixtures / "choice_dynamic_array_owned_payload.or");
    assert(!choice_dynamic_array_owned_payload.has_errors());
    auto choice_owned_tag_check = choice_dynamic_array_owned_payload.ir_text.find(
        "%buffer.Ready.values.choice_dynamic_array_cleanup2.is_active = icmp eq i32"
    );
    auto choice_owned_drop = find_owned_cleanup_ir(
        choice_dynamic_array_owned_payload.ir_text,
        "call void",
        "Payload",
        "(ptr %buffer.Ready.values.choice_dynamic_array_cleanup0.drop.element.addr)"
    );
    auto choice_owned_deallocate = choice_dynamic_array_owned_payload.ir_text.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%buffer.Ready.values.choice_dynamic_array_cleanup0.cleanup.data"
    );
    auto choice_owned_return = choice_dynamic_array_owned_payload.ir_text.find("ret i32 0");
    assert(choice_owned_tag_check != std::string::npos);
    assert(choice_owned_drop != std::string::npos);
    assert(choice_owned_deallocate != std::string::npos);
    assert(choice_owned_return != std::string::npos);
    assert(choice_owned_tag_check < choice_owned_drop);
    assert(choice_owned_drop < choice_owned_deallocate);
    assert(choice_owned_deallocate < choice_owned_return);

    auto choice_dynamic_array_distinct_payload =
        pipeline.emit_llvm(fixtures / "choice_dynamic_array_distinct_payload.or");
    assert(!choice_dynamic_array_distinct_payload.has_errors());
    assert(
        choice_dynamic_array_distinct_payload.ir_text.find(
            "define void @make_buffer(ptr sret({ i32, [24 x i8] }) %__orison_return, "
            "{ ptr, i64, i64 } %values)"
        ) != std::string::npos
    );
    auto choice_distinct_tag_check = choice_dynamic_array_distinct_payload.ir_text.find(
        "%buffer.Ready.values.choice_dynamic_array_cleanup2.is_active = icmp eq i32"
    );
    auto choice_distinct_payload_store = choice_dynamic_array_distinct_payload.ir_text.find(
        "store [24 x i8] %buffer.Ready.values.choice_dynamic_array_cleanup.payload.storage.value, "
        "ptr %buffer.Ready.values.choice_dynamic_array_cleanup.payload.storage.addr, align 8"
    );
    auto choice_distinct_payload_load = choice_dynamic_array_distinct_payload.ir_text.find(
        "%buffer.Ready.values.choice_dynamic_array_cleanup.payload = load { ptr, i64, i64 }, "
        "ptr %buffer.Ready.values.choice_dynamic_array_cleanup.payload.storage.addr, align 8"
    );
    auto choice_distinct_descriptor_projection = choice_dynamic_array_distinct_payload.ir_text.find(
        "%buffer.Ready.values.choice_dynamic_array_cleanup0.cleanup.data = extractvalue { ptr, i64, i64 } "
        "%buffer.Ready.values.choice_dynamic_array_cleanup.payload, 0",
        choice_distinct_payload_load
    );
    auto choice_distinct_drop = find_owned_cleanup_ir(
        choice_dynamic_array_distinct_payload.ir_text,
        "call void",
        "Payload",
        "(ptr %buffer.Ready.values.choice_dynamic_array_cleanup0.drop.element.addr)"
    );
    auto choice_distinct_deallocate = choice_dynamic_array_distinct_payload.ir_text.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%buffer.Ready.values.choice_dynamic_array_cleanup0.cleanup.data"
    );
    auto choice_distinct_return = choice_dynamic_array_distinct_payload.ir_text.find("ret i32 0");
    auto choice_distinct_switch = choice_dynamic_array_distinct_payload.ir_text.find(
        "define i32 @consume_switch({ i32, [24 x i8] } %buffer)"
    );
    auto choice_distinct_switch_drop = find_owned_cleanup_ir(
        choice_dynamic_array_distinct_payload.ir_text,
        "call void",
        "Payload",
        "(ptr %values.dynamic_array_cleanup"
    );
    auto choice_distinct_switch_deallocate = choice_dynamic_array_distinct_payload.ir_text.find(
        "call void @__orison_dynamic_array_deallocate(ptr %values.dynamic_array_cleanup"
    );
    auto choice_distinct_parent_deallocate_after_switch = choice_dynamic_array_distinct_payload.ir_text.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%buffer.Ready.values.choice_dynamic_array_cleanup0.cleanup.data",
        choice_distinct_switch
    );
    auto choice_distinct_switch_call = choice_dynamic_array_distinct_payload.ir_text.find(
        "define i32 @consume_switch_call({ i32, [24 x i8] } %buffer)"
    );
    auto choice_distinct_switch_call_take = choice_dynamic_array_distinct_payload.ir_text.find(
        "call i32 @take({ ptr, i64, i64 } %tmp",
        choice_distinct_switch_call
    );
    auto choice_distinct_switch_call_value_cleanup = choice_dynamic_array_distinct_payload.ir_text.find(
        "%values.dynamic_array_cleanup",
        choice_distinct_switch_call
    );
    auto choice_distinct_switch_call_parent_cleanup = choice_dynamic_array_distinct_payload.ir_text.find(
        "%buffer.Ready.values.choice_dynamic_array_cleanup",
        choice_distinct_switch_call
    );
    auto choice_return_switch_payload = choice_dynamic_array_distinct_payload.ir_text.find(
        "define { ptr, i64, i64 } @return_switch_payload({ i32, { ptr, i64, i64 } } %buffer)"
    );
    auto choice_return_switch_payload_end = choice_dynamic_array_distinct_payload.ir_text.find(
        "define void @make_buffer",
        choice_return_switch_payload
    );
    auto choice_return_switch_payload_phi = choice_dynamic_array_distinct_payload.ir_text.find(
        "phi { ptr, i64, i64 }",
        choice_return_switch_payload
    );
    auto choice_return_switch_payload_value_cleanup = choice_dynamic_array_distinct_payload.ir_text.find(
        "%values.dynamic_array_cleanup",
        choice_return_switch_payload
    );
    auto choice_return_switch_payload_parent_cleanup = choice_dynamic_array_distinct_payload.ir_text.find(
        "%buffer.Primary.values.choice_dynamic_array_cleanup",
        choice_return_switch_payload
    );
    assert(choice_distinct_tag_check != std::string::npos);
    assert(choice_distinct_payload_store != std::string::npos);
    assert(choice_distinct_payload_load != std::string::npos);
    assert(choice_distinct_descriptor_projection != std::string::npos);
    assert(choice_distinct_drop != std::string::npos);
    assert(choice_distinct_deallocate != std::string::npos);
    assert(choice_distinct_return != std::string::npos);
    assert(choice_distinct_switch != std::string::npos);
    assert(choice_distinct_switch_drop != std::string::npos);
    assert(choice_distinct_switch_deallocate != std::string::npos);
    assert(choice_distinct_parent_deallocate_after_switch == std::string::npos);
    assert(choice_distinct_switch_call != std::string::npos);
    assert(choice_distinct_switch_call_take != std::string::npos);
    assert(choice_distinct_switch_call_value_cleanup == std::string::npos);
    assert(choice_distinct_switch_call_parent_cleanup == std::string::npos);
    assert(choice_return_switch_payload != std::string::npos);
    assert(choice_return_switch_payload_end != std::string::npos);
    assert(choice_return_switch_payload_phi != std::string::npos);
    assert(choice_return_switch_payload_value_cleanup == std::string::npos ||
           choice_return_switch_payload_end < choice_return_switch_payload_value_cleanup);
    assert(choice_return_switch_payload_parent_cleanup == std::string::npos ||
           choice_return_switch_payload_end < choice_return_switch_payload_parent_cleanup);
    assert(choice_distinct_tag_check < choice_distinct_payload_store);
    assert(choice_distinct_payload_store < choice_distinct_payload_load);
    assert(choice_distinct_payload_load < choice_distinct_descriptor_projection);
    assert(choice_distinct_descriptor_projection < choice_distinct_drop);
    assert(choice_distinct_drop < choice_distinct_deallocate);
    assert(choice_distinct_deallocate < choice_distinct_return);
    assert(choice_distinct_switch < choice_distinct_switch_drop);
    assert(choice_distinct_switch_drop < choice_distinct_switch_deallocate);
    assert(choice_distinct_switch_call < choice_distinct_switch_call_take);
    assert(choice_return_switch_payload < choice_return_switch_payload_phi);

    auto owned_dynamic_array_parameter_cleanup = pipeline.emit_llvm(
        fixtures / "dynamic_array_owned_parameter_cleanup_run.or"
    );
    assert(!owned_dynamic_array_parameter_cleanup.has_errors());
    assert(
        owned_dynamic_array_parameter_cleanup.ir_text.find(
            "define i32 @use_items({ ptr, i64, i64 } %items)"
        ) != std::string::npos
    );
    assert(
        find_owned_cleanup_ir(
            owned_dynamic_array_parameter_cleanup.ir_text,
            "define void",
            "Payload",
            "(ptr %value)"
        ) != std::string::npos
    );
    assert(
        find_owned_cleanup_ir(
            owned_dynamic_array_parameter_cleanup.ir_text,
            "call void",
            "Payload",
            "(ptr %items.dynamic_array_cleanup0.drop.element.addr)"
        ) != std::string::npos
    );
    assert(
        owned_dynamic_array_parameter_cleanup.ir_text.find(
            "call void @__orison_dynamic_array_deallocate(ptr %items.dynamic_array_cleanup0.cleanup.data, i64 8, "
            "i64 %items.dynamic_array_cleanup0.cleanup.capacity)"
        ) != std::string::npos
    );
    auto owned_parameter_drop =
        owned_dynamic_array_parameter_cleanup.ir_text.find("call void @__orison_owned_cleanup.Payload");
    auto owned_parameter_deallocate =
        owned_dynamic_array_parameter_cleanup.ir_text.find("call void @__orison_dynamic_array_deallocate");
    auto owned_parameter_return = owned_dynamic_array_parameter_cleanup.ir_text.find("ret i32 1");
    assert(owned_parameter_drop != std::string::npos);
    assert(owned_parameter_deallocate != std::string::npos);
    assert(owned_parameter_return != std::string::npos);
    assert(owned_parameter_drop < owned_parameter_deallocate);
    assert(owned_parameter_deallocate < owned_parameter_return);

    auto ordinary_pointer_path = std::filesystem::temp_directory_path() / "orison_string_pointer_boundary.or";
    {
        std::ofstream source(ordinary_pointer_path);
        source << "package examples.boundary\n";
        source << "function consume(value: Pointer<Byte>) -> Int32\n";
        source << "    0 as Int32\n";
        source << "function main() -> Int32\n";
        source << "    consume(\"not an ordinary pointer\")\n";
    }
    auto ordinary_pointer = pipeline.analyze(ordinary_pointer_path);
    assert(ordinary_pointer.has_errors());
    assert(
        ordinary_pointer.error_text.find("requires a structurally pointer-like expression") != std::string::npos
    );

    auto wrong_arity_path = std::filesystem::temp_directory_path() / "orison_fixed_ffi_wrong_arity.or";
    {
        std::ofstream source(wrong_arity_path);
        source << "package examples.boundary\n";
        source << "package foreign \"c\"\n";
        source << "    function strcmp(left: Pointer<Byte>, right: Pointer<Byte>) -> Int32\n";
        source << "function main() -> Int32\n";
        source << "    strcmp(\"Orison\")\n";
    }
    auto wrong_arity = pipeline.analyze(wrong_arity_path);
    assert(wrong_arity.has_errors());
    assert(
        wrong_arity.error_text.find("function 'strcmp' expects 2 arguments but received 1") != std::string::npos
    );
    std::filesystem::remove_all(smoke_temp_root);
    return 0;
}
