#include "orison/lowering/concurrency_emitter.hpp"
#include "orison/lowering/concurrency_plan.hpp"
#include "orison/lowering/lowering_context.hpp"
#include "orison/lowering/lowering_emission_context.hpp"
#include "orison/lowering/string_constants.hpp"
#include "orison/semantics/module_semantic_analyzer.hpp"
#include "orison/source/source_file.hpp"
#include "orison/syntax/module_parser.hpp"

#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <unistd.h>

namespace {

auto scalar_capture_plan(std::string llvm_type = "i64") -> orison::lowering::ConcurrencyExpressionPlan {
    return orison::lowering::ConcurrencyExpressionPlan {
        .thunk_symbol_name = "__orison_thread_thunk.test.12.0",
        .cleanup_symbol_name = "__orison_thread_cleanup.test.12.0",
        .environment_layout = orison::lowering::ConcurrencyEnvironmentLayout {
            .llvm_type = "{ i64 }",
        },
        .captures = {
            orison::lowering::ConcurrencyCapturePlan {
                .name = "value",
                .source_type_name = "Int64",
                .llvm_type = std::move(llvm_type),
                .field_index = 0,
            },
        },
    };
}

auto test_capture_environment_store_emitter() -> void {
    auto state = orison::lowering::FunctionLoweringState {};
    state.immutable_bindings.emplace("value", orison::lowering::LoweredExpression {
        .type = "i64",
        .value = "%value",
        .signedness = orison::lowering::IntegerSignedness::signed_integer,
    });
    auto output = std::ostringstream {};
    auto plan = scalar_capture_plan();
    auto result = orison::lowering::emit_concurrency_capture_environment_stores(
        plan,
        "%worker.thread.env",
        state,
        output
    );
    assert(result == orison::lowering::ConcurrencyCaptureStoreEmissionResult::emitted);
    assert(
        output.str() ==
        "  %tmp0 = getelementptr { i64 }, ptr %worker.thread.env, i32 0, i32 0\n"
        "  store i64 %value, ptr %tmp0\n"
    );
    assert(state.next_temporary_index == 1);

    auto unsupported_plan = scalar_capture_plan("");
    auto unsupported_output = std::ostringstream {};
    auto unsupported_result = orison::lowering::emit_concurrency_capture_environment_stores(
        unsupported_plan,
        "%worker.thread.env",
        state,
        unsupported_output
    );
    assert(unsupported_result == orison::lowering::ConcurrencyCaptureStoreEmissionResult::unsupported_capture_type);
    assert(unsupported_output.str().empty());
    assert(state.next_temporary_index == 1);

    auto missing_state = orison::lowering::FunctionLoweringState {};
    auto missing_output = std::ostringstream {};
    auto missing_result = orison::lowering::emit_concurrency_capture_environment_stores(
        plan,
        "%worker.thread.env",
        missing_state,
        missing_output
    );
    assert(missing_result == orison::lowering::ConcurrencyCaptureStoreEmissionResult::missing_capture_source);
    assert(missing_output.str().empty());
    assert(missing_state.next_temporary_index == 0);
}

auto test_spawn_failure_check_emitter() -> void {
    auto state = orison::lowering::FunctionLoweringState {};
    auto output = std::ostringstream {};
    orison::lowering::emit_concurrency_spawn_failure_check(
        "%worker",
        "worker.thread.spawn_failed.0",
        "worker.thread.spawn_ok.0",
        state,
        output
    );
    assert(
        output.str() ==
        "  %tmp0 = icmp eq ptr %worker, null\n"
        "  br i1 %tmp0, label %worker.thread.spawn_failed.0, label %worker.thread.spawn_ok.0\n"
        "worker.thread.spawn_failed.0:\n"
        "  call void @__orison_concurrency_spawn_failed()\n"
        "  unreachable\n"
        "worker.thread.spawn_ok.0:\n"
    );
    assert(state.next_temporary_index == 1);
}

auto test_register_concurrency_binding() -> void {
    auto state = orison::lowering::FunctionLoweringState {};
    orison::lowering::register_concurrency_binding(
        orison::lowering::ConcurrencyPlanKind::thread,
        "worker",
        "%worker",
        "%worker.thread.result",
        orison::lowering::LoweredType {
            .type = "i64",
            .signedness = orison::lowering::IntegerSignedness::signed_integer,
        },
        "Int64",
        12,
        state
    );
    assert(state.immutable_bindings.at("worker").type == "ptr");
    assert(state.immutable_bindings.at("worker").value == "%worker");
    assert(state.immutable_bindings.at("worker").signedness == orison::lowering::IntegerSignedness::not_integer);
    assert(state.thread_binding_order == std::vector<std::string>({"worker"}));
    assert(state.thread_bindings.at("worker").handle == "%worker");
    assert(state.thread_bindings.at("worker").result_storage == "%worker.thread.result");
    assert(state.thread_bindings.at("worker").result_type.type == "i64");
    assert(state.thread_bindings.at("worker").result_type.signedness == orison::lowering::IntegerSignedness::signed_integer);
    assert(state.thread_bindings.at("worker").result_source_type_name == "Int64");
    assert(state.thread_bindings.at("worker").source_line == 12);
    assert(state.task_bindings.empty());
    assert(state.task_binding_order.empty());

    orison::lowering::register_concurrency_binding(
        orison::lowering::ConcurrencyPlanKind::task,
        "pending",
        "%pending",
        "%pending.task.result",
        orison::lowering::LoweredType {
            .type = "i1",
            .signedness = orison::lowering::IntegerSignedness::not_integer,
        },
        "Bool",
        14,
        state
    );
    assert(state.immutable_bindings.at("pending").type == "ptr");
    assert(state.immutable_bindings.at("pending").value == "%pending");
    assert(state.task_binding_order == std::vector<std::string>({"pending"}));
    assert(state.task_bindings.at("pending").handle == "%pending");
    assert(state.task_bindings.at("pending").result_storage == "%pending.task.result");
    assert(state.task_bindings.at("pending").result_type.type == "i1");
    assert(state.task_bindings.at("pending").result_type.signedness == orison::lowering::IntegerSignedness::not_integer);
    assert(state.task_bindings.at("pending").result_source_type_name == "Bool");
}

auto test_queue_concurrency_function_definitions() -> void {
    auto state = orison::lowering::FunctionLoweringState {};
    auto captured_plan = scalar_capture_plan();
    orison::lowering::queue_concurrency_function_definitions(
        captured_plan,
        "define private void @entry() {}\n",
        "define private void @cleanup() {}\n",
        12,
        state
    );
    assert(state.pending_function_definitions.size() == 2);
    assert(state.pending_function_definitions[0] == "define private void @entry() {}\n");
    assert(state.pending_function_definitions[1] == "define private void @cleanup() {}\n");
    assert(state.pending_generated_module_symbols.size() == 2);
    assert(state.pending_generated_module_symbols[0].symbol_name == captured_plan.thunk_symbol_name);
    assert(state.pending_generated_module_symbols[0].category == "generated concurrency thunk");
    assert(state.pending_generated_module_symbols[0].line == 12);
    assert(state.pending_generated_module_symbols[1].symbol_name == captured_plan.cleanup_symbol_name);
    assert(state.pending_generated_module_symbols[1].category == "generated concurrency cleanup");
    assert(state.pending_generated_module_symbols[1].line == 12);

    auto empty_capture_plan = orison::lowering::ConcurrencyExpressionPlan {};
    orison::lowering::queue_concurrency_function_definitions(
        empty_capture_plan,
        "define private void @entry.no_capture() {}\n",
        "define private void @cleanup.no_capture() {}\n",
        14,
        state
    );
    assert(state.pending_function_definitions.size() == 3);
    assert(state.pending_function_definitions[2] == "define private void @entry.no_capture() {}\n");
    assert(state.pending_generated_module_symbols.size() == 2);
}

auto test_result_completion_emitters() -> void {
    auto state = orison::lowering::FunctionLoweringState {};
    auto thread_binding = orison::lowering::ConcurrencyBinding {
        .handle = "%worker",
        .result_storage = "%worker.thread.result",
        .result_type = orison::lowering::LoweredType {
            .type = "i64",
            .signedness = orison::lowering::IntegerSignedness::signed_integer,
        },
    };
    auto thread_output = std::ostringstream {};
    auto thread_failures = orison::lowering::LoweringFailures {};
    auto thread_result = orison::lowering::emit_thread_join_result(
        thread_binding,
        "i64",
        state,
        thread_failures,
        thread_output
    );
    assert(thread_result.has_value());
    assert(
        thread_output.str() ==
        "  call void @__orison_thread_join(ptr %worker)\n"
        "  %tmp0 = load i64, ptr %worker.thread.result\n"
        "  call void @__orison_concurrency_handle_destroy(ptr %worker)\n"
    );
    assert(thread_binding.handle_destroyed);
    assert(thread_binding.handle == "null");
    assert(thread_result->type == "i64");
    assert(thread_result->value == "%tmp0");
    assert(thread_result->signedness == orison::lowering::IntegerSignedness::signed_integer);
    assert(thread_failures.expression.reason == orison::lowering::ExpressionLoweringFailureReason::none);
    assert(state.next_temporary_index == 1);

    auto mismatched_thread_binding = thread_binding;
    mismatched_thread_binding.handle_destroyed = false;
    auto mismatched_thread_output = std::ostringstream {};
    auto mismatched_thread_failures = orison::lowering::LoweringFailures {};
    auto mismatched_thread_result = orison::lowering::emit_thread_join_result(
        mismatched_thread_binding,
        "i32",
        state,
        mismatched_thread_failures,
        mismatched_thread_output
    );
    assert(!mismatched_thread_result.has_value());
    assert(mismatched_thread_output.str().empty());
    assert(!mismatched_thread_binding.handle_destroyed);
    assert(
        mismatched_thread_failures.expression.reason ==
        orison::lowering::ExpressionLoweringFailureReason::call_return_type_mismatch
    );
    assert(mismatched_thread_failures.expression.detail == "thread join returns i64, expected i32");
    assert(state.next_temporary_index == 1);

    auto task_binding = orison::lowering::ConcurrencyBinding {
        .handle = "%pending",
        .result_storage = "%pending.task.result",
        .result_type = orison::lowering::LoweredType {
            .type = "i1",
            .signedness = orison::lowering::IntegerSignedness::not_integer,
        },
    };
    auto task_output = std::ostringstream {};
    auto task_failures = orison::lowering::LoweringFailures {};
    auto task_result = orison::lowering::emit_task_await_result(
        task_binding,
        "i1",
        state,
        task_failures,
        task_output
    );
    assert(task_result.has_value());
    assert(
        task_output.str() ==
        "  call void @__orison_task_await(ptr %pending)\n"
        "  %tmp1 = load i1, ptr %pending.task.result\n"
        "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
    );
    assert(task_binding.handle_destroyed);
    assert(task_binding.handle == "null");
    assert(task_result->type == "i1");
    assert(task_result->value == "%tmp1");
    assert(task_result->signedness == orison::lowering::IntegerSignedness::not_integer);
    assert(task_failures.expression.reason == orison::lowering::ExpressionLoweringFailureReason::none);
    assert(state.next_temporary_index == 2);

    auto mismatched_task_binding = task_binding;
    mismatched_task_binding.handle_destroyed = false;
    auto mismatched_task_output = std::ostringstream {};
    auto mismatched_task_failures = orison::lowering::LoweringFailures {};
    auto mismatched_task_result = orison::lowering::emit_task_await_result(
        mismatched_task_binding,
        "i64",
        state,
        mismatched_task_failures,
        mismatched_task_output
    );
    assert(!mismatched_task_result.has_value());
    assert(mismatched_task_output.str().empty());
    assert(!mismatched_task_binding.handle_destroyed);
    assert(
        mismatched_task_failures.expression.reason ==
        orison::lowering::ExpressionLoweringFailureReason::call_return_type_mismatch
    );
    assert(mismatched_task_failures.expression.detail == "task await returns i1, expected i64");
    assert(state.next_temporary_index == 2);
}

auto test_abandoned_handle_cleanup() -> void {
    auto lowering = orison::lowering::LoweringContext {};
    auto string_constants = orison::lowering::StringConstantTable {};
    auto context = orison::lowering::LoweringEmissionContext {
        .lowering = lowering,
        .string_constants = string_constants,
        .options = {},
    };
    auto state = orison::lowering::FunctionLoweringState {};
    state.thread_bindings.emplace("joined", orison::lowering::ConcurrencyBinding {
        .handle = "%joined",
        .result_storage = "%joined.result",
        .result_type = orison::lowering::LoweredType {
            .type = "i64",
            .signedness = orison::lowering::IntegerSignedness::signed_integer,
        },
        .handle_destroyed = true,
    });
    state.thread_bindings.emplace("worker", orison::lowering::ConcurrencyBinding {
        .handle = "%worker",
        .result_storage = "%worker.result",
        .result_type = orison::lowering::LoweredType {
            .type = "i64",
            .signedness = orison::lowering::IntegerSignedness::signed_integer,
        },
    });
    state.task_bindings.emplace("pending", orison::lowering::ConcurrencyBinding {
        .handle = "%pending",
        .result_storage = "%pending.result",
        .result_type = orison::lowering::LoweredType {
            .type = "i1",
            .signedness = orison::lowering::IntegerSignedness::not_integer,
        },
    });
    state.task_bindings.emplace("abandoned_values", orison::lowering::ConcurrencyBinding {
        .handle = "%abandoned_values",
        .result_storage = "%abandoned_values.task.result",
        .result_type = orison::lowering::LoweredType {
            .type = "{ ptr, i64, i64 }",
            .signedness = orison::lowering::IntegerSignedness::not_integer,
        },
        .result_source_type_name = "DynamicArray<UInt32>",
        .source_line = 18,
    });
    state.thread_binding_order = {"joined", "worker"};
    state.task_binding_order = {"missing", "pending", "abandoned_values"};

    auto failures = orison::lowering::LoweringFailures {};
    auto session = orison::lowering::FunctionLoweringSession {
        .state = state,
        .failures = failures,
    };
    auto diagnostics = orison::diagnostics::DiagnosticBag {};
    auto output = std::ostringstream {};
    assert(orison::lowering::emit_abandoned_concurrency_handle_cleanup(
        context,
        session,
        diagnostics,
        output
    ));
    assert(!diagnostics.has_errors());

    assert(
        output.str() ==
        "  call void @__orison_concurrency_handle_destroy(ptr %worker)\n"
        "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
        "  call void @__orison_task_await(ptr %abandoned_values)\n"
        "  %tmp0.descriptor = load { ptr, i64, i64 }, ptr %abandoned_values.task.result\n"
        "  %tmp0.cleanup.data = extractvalue { ptr, i64, i64 } %tmp0.descriptor, 0\n"
        "  %tmp0.cleanup.length = extractvalue { ptr, i64, i64 } %tmp0.descriptor, 1\n"
        "  %tmp0.cleanup.capacity = extractvalue { ptr, i64, i64 } %tmp0.descriptor, 2\n"
        "  call void @__orison_dynamic_array_deallocate(ptr %tmp0.cleanup.data, i64 4, i64 %tmp0.cleanup.capacity)\n"
        "  call void @__orison_concurrency_handle_destroy(ptr %abandoned_values)\n"
    );
    assert(state.thread_bindings.at("joined").handle_destroyed);
    assert(state.thread_bindings.at("worker").handle_destroyed);
    assert(state.task_bindings.at("pending").handle_destroyed);
    assert(state.task_bindings.at("abandoned_values").handle_destroyed);
    assert(state.thread_bindings.at("worker").handle == "null");
    assert(state.task_bindings.at("pending").handle == "null");
    assert(state.task_bindings.at("abandoned_values").handle == "null");

    auto unsupported_state = orison::lowering::FunctionLoweringState {};
    unsupported_state.task_bindings.emplace("nested", orison::lowering::ConcurrencyBinding {
        .handle = "%nested",
        .result_storage = "%nested.task.result",
        .result_type = orison::lowering::LoweredType {
            .type = "{ ptr, i64, i64 }",
            .signedness = orison::lowering::IntegerSignedness::not_integer,
        },
        .result_source_type_name = "DynamicArray<DynamicArray<UInt32>>",
        .source_line = 24,
    });
    unsupported_state.task_binding_order = {"nested"};
    auto unsupported_failures = orison::lowering::LoweringFailures {};
    auto unsupported_session = orison::lowering::FunctionLoweringSession {
        .state = unsupported_state,
        .failures = unsupported_failures,
    };
    auto unsupported_diagnostics = orison::diagnostics::DiagnosticBag {};
    auto unsupported_output = std::ostringstream {};
    assert(!orison::lowering::emit_abandoned_concurrency_handle_cleanup(
        context,
        unsupported_session,
        unsupported_diagnostics,
        unsupported_output
    ));
    assert(unsupported_diagnostics.has_errors());
    assert(unsupported_diagnostics.entries().size() == 1);
    assert(unsupported_diagnostics.entries()[0].line == 24);
    assert(unsupported_diagnostics.entries()[0].message.find("could not prove cleanup") != std::string::npos);
    assert(unsupported_output.str().empty());
    assert(!unsupported_state.task_bindings.at("nested").handle_destroyed);

    auto proven_context = orison::lowering::LoweringEmissionContext {
        .lowering = lowering,
        .string_constants = string_constants,
        .options = orison::lowering::LlvmIrEmissionOptions {
            .owned_cleanup_definition_symbols = {
                "__orison_owned_cleanup.DynamicArray_UInt32_",
            },
        },
    };
    auto proven_state = orison::lowering::FunctionLoweringState {};
    proven_state.task_bindings.emplace("nested", orison::lowering::ConcurrencyBinding {
        .handle = "%nested",
        .result_storage = "%nested.task.result",
        .result_type = orison::lowering::LoweredType {
            .type = "{ ptr, i64, i64 }",
            .signedness = orison::lowering::IntegerSignedness::not_integer,
        },
        .result_source_type_name = "DynamicArray<DynamicArray<UInt32>>",
        .source_line = 24,
    });
    proven_state.task_binding_order = {"nested"};
    auto proven_failures = orison::lowering::LoweringFailures {};
    auto proven_session = orison::lowering::FunctionLoweringSession {
        .state = proven_state,
        .failures = proven_failures,
    };
    auto proven_diagnostics = orison::diagnostics::DiagnosticBag {};
    auto proven_output = std::ostringstream {};
    assert(orison::lowering::emit_abandoned_concurrency_handle_cleanup(
        proven_context,
        proven_session,
        proven_diagnostics,
        proven_output
    ));
    assert(!proven_diagnostics.has_errors());
    assert(proven_output.str().find(
        "call void @__orison_task_await(ptr %nested)"
    ) != std::string::npos);
    assert(proven_output.str().find(
        "call void @__orison_owned_cleanup.DynamicArray_UInt32_(ptr "
        "%nested.dynamic_array_cleanup0.drop.element.addr)"
    ) != std::string::npos);
    assert(proven_output.str().find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%nested.dynamic_array_cleanup0.cleanup.data, i64 24"
    ) != std::string::npos);
    assert(proven_output.str().find(
        "call void @__orison_concurrency_handle_destroy(ptr %nested)"
    ) != std::string::npos);
    assert(proven_state.emitted_dynamic_array_cleanup_obligations.size() == 1);
    assert(proven_state.emitted_dynamic_array_cleanup_sequence_plans.size() == 1);
    assert(proven_state.emitted_dynamic_array_cleanup_sequence_verifications.size() == 1);
    assert(proven_state.task_bindings.at("nested").handle_destroyed);

    auto owned_choice_lowering = orison::lowering::LoweringContext {};
    owned_choice_lowering.package_name = "tests.abandoned_choice";
    auto owned_choice_context = orison::lowering::LoweringEmissionContext {
        .lowering = owned_choice_lowering,
        .string_constants = string_constants,
        .options = orison::lowering::LlvmIrEmissionOptions {
            .owned_cleanup_definition_symbols = {
                "__orison_owned_cleanup.Buffered.tests.abandoned_choice",
            },
        },
    };
    auto owned_choice_state = orison::lowering::FunctionLoweringState {};
    owned_choice_state.thread_bindings.emplace("worker", orison::lowering::ConcurrencyBinding {
        .handle = "%worker",
        .result_storage = "%worker.thread.result",
        .result_type = orison::lowering::LoweredType {
            .type = "{ i32, { ptr, i64, i64 } }",
            .signedness = orison::lowering::IntegerSignedness::not_integer,
        },
        .result_source_type_name = "Buffered",
        .source_line = 30,
    });
    owned_choice_state.thread_binding_order = {"worker"};
    auto owned_choice_failures = orison::lowering::LoweringFailures {};
    auto owned_choice_session = orison::lowering::FunctionLoweringSession {
        .state = owned_choice_state,
        .failures = owned_choice_failures,
    };
    auto owned_choice_diagnostics = orison::diagnostics::DiagnosticBag {};
    auto owned_choice_output = std::ostringstream {};
    assert(orison::lowering::emit_abandoned_concurrency_handle_cleanup(
        owned_choice_context,
        owned_choice_session,
        owned_choice_diagnostics,
        owned_choice_output
    ));
    assert(!owned_choice_diagnostics.has_errors());
    assert(
        owned_choice_output.str() ==
        "  call void @__orison_thread_join(ptr %worker)\n"
        "  call void @__orison_owned_cleanup.Buffered.tests.abandoned_choice(ptr %worker.thread.result)\n"
        "  call void @__orison_concurrency_handle_destroy(ptr %worker)\n"
    );
    assert(owned_choice_state.thread_bindings.at("worker").handle_destroyed);
}

auto test_loop_carried_concurrency_state() -> void {
    auto state = orison::lowering::FunctionLoweringState {};
    state.thread_binding_order = {"worker", "finished"};
    state.thread_bindings.emplace("worker", orison::lowering::ConcurrencyBinding {
        .handle = "%worker",
    });
    state.thread_bindings.emplace("finished", orison::lowering::ConcurrencyBinding {
        .handle = "null",
        .handle_destroyed = true,
    });
    state.task_binding_order = {"pending"};
    state.task_bindings.emplace("pending", orison::lowering::ConcurrencyBinding {
        .handle = "%pending",
    });

    auto initialize_output = std::ostringstream {};
    auto carried_state = orison::lowering::initialize_loop_carried_concurrency_state(
        state,
        initialize_output
    );
    assert(
        initialize_output.str() ==
        "  store ptr %worker, ptr %tmp0\n"
        "  store ptr %pending, ptr %tmp1\n"
    );
    auto const expected_allocations = std::vector<std::string> {
        "  %tmp0 = alloca ptr\n",
        "  %tmp1 = alloca ptr\n",
    };
    assert(state.function_entry_allocations == expected_allocations);
    assert(carried_state.thread_handle_storages.at("worker") == "%tmp0");
    assert(!carried_state.thread_handle_storages.contains("finished"));
    assert(carried_state.task_handle_storages.at("pending") == "%tmp1");

    state.thread_bindings.at("worker").handle = "null";
    state.thread_bindings.at("worker").handle_destroyed = true;
    state.task_bindings.at("pending").handle = "%pending.merged";
    auto store_output = std::ostringstream {};
    orison::lowering::store_loop_carried_concurrency_state(carried_state, state, store_output);
    assert(
        store_output.str() ==
        "  store ptr null, ptr %tmp0\n"
        "  store ptr %pending.merged, ptr %tmp1\n"
    );

    auto load_output = std::ostringstream {};
    orison::lowering::load_loop_carried_concurrency_state(carried_state, state, load_output);
    assert(
        load_output.str() ==
        "  %tmp2 = load ptr, ptr %tmp0\n"
        "  %tmp3 = load ptr, ptr %tmp1\n"
    );
    assert(state.thread_bindings.at("worker").handle == "%tmp2");
    assert(!state.thread_bindings.at("worker").handle_destroyed);
    assert(state.thread_bindings.at("finished").handle_destroyed);
    assert(state.task_bindings.at("pending").handle == "%tmp3");
    assert(!state.task_bindings.at("pending").handle_destroyed);
    assert(state.next_temporary_index == 4);
}

}  // namespace

int main() {
    test_capture_environment_store_emitter();
    test_spawn_failure_check_emitter();
    test_register_concurrency_binding();
    test_queue_concurrency_function_definitions();
    test_result_completion_emitters();
    test_abandoned_handle_cleanup();
    test_loop_carried_concurrency_state();

    auto original_temp_root = std::filesystem::temp_directory_path();
    auto smoke_temp_root =
        original_temp_root / ("orison_concurrency_emitter_smoke_" + std::to_string(static_cast<long long>(::getpid())));
    std::filesystem::remove_all(smoke_temp_root);
    std::filesystem::create_directories(smoke_temp_root);
    auto smoke_temp_root_text = smoke_temp_root.string();
    assert(::setenv("TMPDIR", smoke_temp_root_text.c_str(), 1) == 0);

    auto path = std::filesystem::temp_directory_path() / "orison_concurrency_emitter_smoke.or";
    {
        auto output = std::ofstream(path);
        output << "package demo.concurrency_emitter\n"
                  "\n"
                  "async function compute(value: Int64) -> Int64\n"
                  "    let pending = task\n"
                  "        value + 1\n"
                  "\n"
                  "    await pending\n";
    }

    auto source = orison::source::SourceFile::read(path);
    assert(source.has_value());
    auto parser = orison::syntax::ModuleParser {};
    auto parse_result = parser.parse(*source);
    assert(!parse_result.diagnostics.has_errors());

    auto semantic_result = orison::semantics::ModuleSemanticAnalyzer {}.analyze(parse_result.module);
    assert(!semantic_result.has_errors());

    auto diagnostics = orison::diagnostics::DiagnosticBag {};
    auto lowering = orison::lowering::build_lowering_context(parse_result.module, diagnostics);
    assert(!diagnostics.has_errors());
    auto context = orison::lowering::LoweringEmissionContext {
        .lowering = lowering,
        .string_constants = orison::lowering::collect_string_constants(parse_result.module),
        .options = {},
    };

    auto state = orison::lowering::FunctionLoweringState {};
    state.immutable_bindings.emplace("value", orison::lowering::LoweredExpression {
        .type = "i64",
        .value = "%value",
        .signedness = orison::lowering::IntegerSignedness::signed_integer,
    });
    state.source_type_names.emplace("value", "Int64");

    auto const& task_expression = parse_result.module.functions[0].body_statements[0].expression;
    auto task_plan = orison::lowering::plan_concurrency_expression(
        task_expression,
        "compute",
        0,
        context,
        state,
        semantic_result
    );
    assert(task_plan.has_value());

    auto parent_failures = orison::lowering::LoweringFailures {};
    auto parent_session = orison::lowering::FunctionLoweringSession {
        .state = state,
        .failures = parent_failures,
        .semantics = &semantic_result,
        .enclosing_symbol_name = "compute",
    };
    auto thunk = orison::lowering::emit_concurrency_entry_thunk(
        *task_plan,
        task_expression,
        context,
        parent_session,
        diagnostics
    );
    assert(thunk.has_value());
    assert(
        *thunk ==
        "define private void @__orison_task_thunk.compute.4.0(ptr %environment, ptr %result_storage) {\n"
        "entry:\n"
        "  %tmp0 = getelementptr { i64 }, ptr %environment, i32 0, i32 0\n"
        "  %tmp1 = load i64, ptr %tmp0\n"
        "  %tmp2 = add i64 %tmp1, 1\n"
        "  store i64 %tmp2, ptr %result_storage\n"
        "  ret void\n"
        "}\n"
    );

    auto empty_expression = orison::syntax::ExpressionSyntax {};
    empty_expression.kind = orison::syntax::ExpressionKind::task;
    empty_expression.line = 20;
    auto missing_body_result = orison::lowering::emit_concurrency_entry_thunk(
        *task_plan,
        empty_expression,
        context,
        parent_session,
        diagnostics
    );
    assert(!missing_body_result.has_value());
    assert(diagnostics.has_errors());
    assert(diagnostics.entries().back().message == "lowering does not yet support this task body");

    std::filesystem::remove_all(smoke_temp_root);
    return 0;
}
