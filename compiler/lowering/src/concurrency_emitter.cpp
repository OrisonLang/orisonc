#include "orison/lowering/concurrency_emitter.hpp"

#include "orison/lowering/concurrency_plan.hpp"
#include "orison/lowering/concurrency_runtime.hpp"
#include "orison/lowering/control_flow_emitter.hpp"
#include "orison/lowering/dynamic_array_cleanup_plan.hpp"
#include "orison/lowering/dynamic_array_runtime.hpp"
#include "orison/lowering/expression_emitter.hpp"
#include "orison/lowering/function_signature.hpp"
#include "orison/lowering/function_return_lowering.hpp"
#include "orison/lowering/llvm_cfg.hpp"
#include "orison/lowering/llvm_names.hpp"
#include "orison/lowering/lowering_diagnostics.hpp"
#include "orison/lowering/lowering_failure_lifecycle.hpp"
#include "orison/lowering/source_type_queries.hpp"
#include "orison/lowering/statement_emitter.hpp"
#include "orison/lowering/unit_deferred_cleanup.hpp"

#include "orison/semantics/drop_model.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

namespace orison::lowering {

auto merge_continuing_concurrency_bindings(
    std::unordered_map<std::string, ConcurrencyBinding> const& initial_thread_bindings,
    std::unordered_map<std::string, ConcurrencyBinding> const& initial_task_bindings,
    std::span<ContinuingConcurrencyBranchState const> branches,
    FunctionLoweringState& state,
    std::ostringstream& output
) -> void {
    auto merge_bindings = [&](auto const& initial_bindings,
                              auto binding_map_for_branch,
                              auto& merged_bindings) {
        merged_bindings = initial_bindings;
        for (auto& [name, merged_binding] : merged_bindings) {
            auto incoming_bindings = std::vector<std::pair<ConcurrencyBinding const*, std::string_view>> {};
            incoming_bindings.reserve(branches.size());
            for (auto const& branch : branches) {
                auto const& branch_bindings = binding_map_for_branch(branch);
                auto binding = branch_bindings.find(name);
                if (binding == branch_bindings.end()) {
                    incoming_bindings.clear();
                    break;
                }
                incoming_bindings.emplace_back(&binding->second, branch.exit_block);
            }
            if (incoming_bindings.empty()) {
                continue;
            }

            auto const& first_binding = *incoming_bindings.front().first;
            auto handles_match = std::ranges::all_of(
                incoming_bindings,
                [&](auto const& incoming) {
                    return incoming.first->handle == first_binding.handle;
                }
            );
            if (handles_match) {
                merged_binding = first_binding;
                continue;
            }

            auto merged_handle = next_llvm_temporary_name(state.next_temporary_index);
            output << "  " << merged_handle << " = phi ptr ";
            for (auto index = std::size_t {0}; index < incoming_bindings.size(); ++index) {
                if (index > 0) {
                    output << ", ";
                }
                output << "[" << incoming_bindings[index].first->handle << ", %"
                       << incoming_bindings[index].second << "]";
            }
            output << "\n";
            merged_binding.handle = std::move(merged_handle);
            merged_binding.handle_destroyed = false;
        }
    };

    merge_bindings(
        initial_thread_bindings,
        [](ContinuingConcurrencyBranchState const& branch) -> auto const& {
            return branch.thread_bindings;
        },
        state.thread_bindings
    );
    merge_bindings(
        initial_task_bindings,
        [](ContinuingConcurrencyBranchState const& branch) -> auto const& {
            return branch.task_bindings;
        },
        state.task_bindings
    );
}

auto initialize_loop_carried_concurrency_state(
    FunctionLoweringState& state,
    std::ostringstream& output
) -> LoopCarriedConcurrencyState {
    auto carried_state = LoopCarriedConcurrencyState {};
    auto initialize_bindings = [&](auto const& binding_order,
                                   auto const& bindings,
                                   auto& handle_storages) {
        for (auto const& name : binding_order) {
            auto binding = bindings.find(name);
            if (binding == bindings.end() || binding->second.handle_destroyed) {
                continue;
            }
            auto storage = next_llvm_temporary_name(state.next_temporary_index);
            state.function_entry_allocations.push_back("  " + storage + " = alloca ptr\n");
            output << "  store ptr " << binding->second.handle << ", ptr " << storage << "\n";
            handle_storages.emplace(name, std::move(storage));
        }
    };
    initialize_bindings(
        state.thread_binding_order,
        state.thread_bindings,
        carried_state.thread_handle_storages
    );
    initialize_bindings(
        state.task_binding_order,
        state.task_bindings,
        carried_state.task_handle_storages
    );
    return carried_state;
}

auto load_loop_carried_concurrency_state(
    LoopCarriedConcurrencyState const& carried_state,
    FunctionLoweringState& state,
    std::ostringstream& output
) -> void {
    auto load_bindings = [&](auto const& binding_order,
                             auto const& handle_storages,
                             auto& bindings) {
        for (auto const& name : binding_order) {
            auto storage = handle_storages.find(name);
            auto binding = bindings.find(name);
            if (storage == handle_storages.end() || binding == bindings.end()) {
                continue;
            }
            auto handle = next_llvm_temporary_name(state.next_temporary_index);
            output << "  " << handle << " = load ptr, ptr " << storage->second << "\n";
            binding->second.handle = std::move(handle);
            binding->second.handle_destroyed = false;
        }
    };
    load_bindings(
        state.thread_binding_order,
        carried_state.thread_handle_storages,
        state.thread_bindings
    );
    load_bindings(
        state.task_binding_order,
        carried_state.task_handle_storages,
        state.task_bindings
    );
}

auto store_loop_carried_concurrency_state(
    LoopCarriedConcurrencyState const& carried_state,
    FunctionLoweringState const& state,
    std::ostringstream& output
) -> void {
    auto store_bindings = [&](auto const& binding_order,
                              auto const& handle_storages,
                              auto const& bindings) {
        for (auto const& name : binding_order) {
            auto storage = handle_storages.find(name);
            auto binding = bindings.find(name);
            if (storage == handle_storages.end() || binding == bindings.end()) {
                continue;
            }
            output << "  store ptr " << binding->second.handle << ", ptr " << storage->second << "\n";
        }
    };
    store_bindings(
        state.thread_binding_order,
        carried_state.thread_handle_storages,
        state.thread_bindings
    );
    store_bindings(
        state.task_binding_order,
        carried_state.task_handle_storages,
        state.task_bindings
    );
}

namespace {

auto thread_body_result_expression(
    syntax::ExpressionSyntax const& expression
) -> syntax::ExpressionSyntax const* {
    if (expression.nested_statements.empty() ||
        expression.nested_statements.back() == nullptr) {
        return nullptr;
    }

    auto const& final_statement = *expression.nested_statements.back();
    if (final_statement.kind == syntax::StatementKind::expression_statement ||
        final_statement.kind == syntax::StatementKind::return_statement) {
        return &final_statement.expression;
    }
    return nullptr;
}

auto is_supported_concurrency_body_prefix(
    syntax::StatementSyntax const& statement
) -> bool {
    if (statement.kind == syntax::StatementKind::let_binding ||
        statement.kind == syntax::StatementKind::var_binding) {
        if (statement.kind == syntax::StatementKind::let_binding) {
            return true;
        }
        return statement.expression.kind != syntax::ExpressionKind::task &&
               statement.expression.kind != syntax::ExpressionKind::thread;
    }
    if (statement.kind == syntax::StatementKind::assignment_statement) {
        return true;
    }
    if (statement.kind == syntax::StatementKind::for_statement ||
        statement.kind == syntax::StatementKind::while_statement ||
        statement.kind == syntax::StatementKind::repeat_statement) {
        return true;
    }
    if (statement.kind == syntax::StatementKind::defer_statement) {
        return true;
    }
    if (statement.kind == syntax::StatementKind::unsafe_statement) {
        return true;
    }
    if (statement.kind == syntax::StatementKind::if_statement ||
        statement.kind == syntax::StatementKind::switch_statement ||
        statement.kind == syntax::StatementKind::guard_statement) {
        return true;
    }
    return statement.kind == syntax::StatementKind::expression_statement &&
           statement.expression.kind == syntax::ExpressionKind::call;
}

}  // namespace

auto emit_concurrency_handle_destroy(
    ConcurrencyBinding& binding,
    std::ostringstream& output
) -> void {
    auto destroy_call = concurrency_runtime_call(ConcurrencyRuntimeOperation::destroy_handle);
    output << "  call " << destroy_call.return_type << " @" << destroy_call.symbol_name
           << "(ptr " << binding.handle << ")\n";
    binding.handle = "null";
    binding.handle_destroyed = true;
}

auto emit_concurrency_result_load_and_destroy(
    ConcurrencyBinding& binding,
    FunctionLoweringState& state,
    std::ostringstream& output
) -> LoweredExpression {
    if (binding.result_type.type == "void") {
        emit_concurrency_handle_destroy(binding, output);
        return LoweredExpression {
            .type = "void",
            .value = {},
            .signedness = IntegerSignedness::not_integer,
        };
    }

    auto result_name = next_llvm_temporary_name(state.next_temporary_index);
    output << "  " << result_name << " = load " << binding.result_type.type
           << ", ptr " << binding.result_storage << "\n";
    if (!binding.handle_destroyed) {
        emit_concurrency_handle_destroy(binding, output);
    }
    return LoweredExpression {
        .type = binding.result_type.type,
        .value = std::move(result_name),
        .signedness = binding.result_type.signedness,
    };
}

auto emit_thread_join_result(
    ConcurrencyBinding& binding,
    std::string_view expected_llvm_type,
    FunctionLoweringState& state,
    LoweringFailures& failures,
    std::ostringstream& output
) -> std::optional<LoweredExpression> {
    if (binding.result_type.type != expected_llvm_type) {
        record_expression_lowering_failure(
            failures,
            ExpressionLoweringFailureReason::call_return_type_mismatch,
            "thread join returns " + binding.result_type.type +
                ", expected " + std::string(expected_llvm_type)
        );
        return std::nullopt;
    }
    auto join_call = concurrency_runtime_call(ConcurrencyRuntimeOperation::join_thread);
    output << "  call " << join_call.return_type << " @" << join_call.symbol_name
           << "(ptr " << binding.handle << ")\n";
    return emit_concurrency_result_load_and_destroy(binding, state, output);
}

auto emit_task_await_result(
    ConcurrencyBinding& binding,
    std::string_view expected_llvm_type,
    FunctionLoweringState& state,
    LoweringFailures& failures,
    std::ostringstream& output
) -> std::optional<LoweredExpression> {
    if (binding.result_type.type != expected_llvm_type) {
        record_expression_lowering_failure(
            failures,
            ExpressionLoweringFailureReason::call_return_type_mismatch,
            "task await returns " + binding.result_type.type +
                ", expected " + std::string(expected_llvm_type)
        );
        return std::nullopt;
    }
    if (!binding.resumed_ready) {
        auto await_call = concurrency_runtime_call(ConcurrencyRuntimeOperation::await_task);
        output << "  call " << await_call.return_type << " @" << await_call.symbol_name
               << "(ptr " << binding.handle << ")\n";
    }
    return emit_concurrency_result_load_and_destroy(binding, state, output);
}

auto emit_concurrency_spawn_failed(
    std::ostringstream& output
) -> void {
    auto spawn_failed_call = concurrency_runtime_call(ConcurrencyRuntimeOperation::spawn_failed);
    output << "  call " << spawn_failed_call.return_type << " @"
           << spawn_failed_call.symbol_name << "()\n";
}

auto emit_concurrency_spawn_failure_check(
    std::string_view handle_name,
    std::string_view spawn_failed_block,
    std::string_view spawn_ok_block,
    FunctionLoweringState& state,
    std::ostringstream& output
) -> void {
    auto const spawn_failure_check = next_llvm_temporary_name(state.next_temporary_index);
    output << "  " << spawn_failure_check << " = icmp eq ptr " << handle_name << ", null\n";
    emit_llvm_conditional_branch(output, spawn_failure_check, spawn_failed_block, spawn_ok_block);
    emit_llvm_block_label(output, spawn_failed_block);
    emit_concurrency_spawn_failed(output);
    emit_llvm_unreachable(output);
    emit_llvm_block_label(output, spawn_ok_block);
}

auto emit_concurrency_spawn(
    ConcurrencyExpressionPlan const& plan,
    std::string_view handle_name,
    std::string_view environment_storage,
    std::string_view result_storage,
    std::ostringstream& output
) -> void {
    auto runtime_call = concurrency_runtime_call(plan.spawn_operation);
    auto cleanup_pointer = plan.captures.empty()
        ? std::string {"null"}
        : "@" + plan.cleanup_symbol_name;
    output << "  " << handle_name << " = call " << runtime_call.return_type
           << " @" << runtime_call.symbol_name
           << "(ptr @" << plan.thunk_symbol_name
           << ", ptr " << environment_storage
           << ", ptr " << result_storage
           << ", i64 " << plan.result_storage.size_bytes
           << ", ptr " << cleanup_pointer << ")\n";
}

auto emit_concurrency_capture_environment_stores(
    ConcurrencyExpressionPlan const& plan,
    std::string_view environment_storage,
    FunctionLoweringState& state,
    std::ostringstream& output
) -> ConcurrencyCaptureStoreEmissionResult {
    for (auto const& capture : plan.captures) {
        if (capture.llvm_type.empty()) {
            return ConcurrencyCaptureStoreEmissionResult::unsupported_capture_type;
        }
        auto captured_value = state.immutable_bindings.find(capture.name);
        if (captured_value == state.immutable_bindings.end()) {
            return ConcurrencyCaptureStoreEmissionResult::missing_capture_source;
        }
        auto field_pointer = next_llvm_temporary_name(state.next_temporary_index);
        output << "  " << field_pointer << " = getelementptr " << plan.environment_layout.llvm_type
               << ", ptr " << environment_storage << ", i32 0, i32 " << capture.field_index << "\n";
        output << "  store " << capture.llvm_type << " " << captured_value->second.value
               << ", ptr " << field_pointer << "\n";
    }
    return ConcurrencyCaptureStoreEmissionResult::emitted;
}

auto register_concurrency_binding(
    ConcurrencyPlanKind kind,
    std::string const& binding_name,
    std::string handle_name,
    std::string result_storage,
    LoweredType result_type,
    std::string result_source_type_name,
    std::size_t source_line,
    FunctionLoweringState& state
) -> void {
    state.immutable_bindings[binding_name] = LoweredExpression {
        .type = std::string(concurrency_handle_llvm_type()),
        .value = handle_name,
        .signedness = IntegerSignedness::not_integer,
    };
    auto binding = ConcurrencyBinding {
        .handle = std::move(handle_name),
        .result_storage = std::move(result_storage),
        .result_type = std::move(result_type),
        .result_source_type_name = std::move(result_source_type_name),
        .source_line = source_line,
    };
    if (kind == ConcurrencyPlanKind::thread) {
        state.thread_bindings[binding_name] = std::move(binding);
        state.thread_binding_order.push_back(binding_name);
        return;
    }
    state.task_bindings[binding_name] = std::move(binding);
    state.task_binding_order.push_back(binding_name);
}

auto queue_concurrency_function_definitions(
    ConcurrencyExpressionPlan const& plan,
    std::string entry_thunk_definition,
    std::string cleanup_definition,
    std::size_t line,
    FunctionLoweringState& state
) -> void {
    state.pending_function_definitions.push_back(std::move(entry_thunk_definition));
    if (!plan.thunk_symbol_name.empty()) {
        state.pending_generated_module_symbols.push_back(GeneratedModuleSymbol {
            .symbol_name = plan.thunk_symbol_name,
            .category = "generated concurrency thunk",
            .line = line,
        });
    }
    if (!plan.captures.empty()) {
        state.pending_function_definitions.push_back(std::move(cleanup_definition));
        if (!plan.cleanup_symbol_name.empty()) {
            state.pending_generated_module_symbols.push_back(GeneratedModuleSymbol {
                .symbol_name = plan.cleanup_symbol_name,
                .category = "generated concurrency cleanup",
                .line = line,
            });
        }
    }
}

auto emit_concurrency_entry_thunk(
    ConcurrencyExpressionPlan const& plan,
    syntax::ExpressionSyntax const& expression,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& parent_session,
    diagnostics::DiagnosticBag& diagnostics
) -> std::optional<std::string> {
    auto const expression_name = plan.kind == ConcurrencyPlanKind::thread
        ? std::string_view {"thread"}
        : std::string_view {"task"};
    auto const* result_expression = thread_body_result_expression(expression);
    if (result_expression == nullptr) {
        diagnostics.error(
            expression.line,
            "lowering does not yet support this " + std::string(expression_name) + " body"
        );
        return std::nullopt;
    }

    auto output = std::ostringstream {};

    auto thunk_state = FunctionLoweringState {};
    auto thunk_failures = LoweringFailures {};
    auto thunk_signature = LoweredFunctionSignature {
        .return_type = plan.result_type.type,
        .source_return_type_name = plan.result_source_type_name,
        .return_signedness = plan.result_type.signedness,
        .symbol_name = plan.thunk_symbol_name,
    };
    auto thunk_session = FunctionLoweringSession {
        .state = thunk_state,
        .failures = thunk_failures,
        .semantics = parent_session.semantics,
        .enclosing_symbol_name = plan.thunk_symbol_name,
        .enclosing_signature = &thunk_signature,
        .indirect_return_storage_name = "%result_storage",
    };

    for (auto const& capture : plan.captures) {
        auto field_pointer = next_llvm_temporary_name(thunk_state.next_temporary_index);
        output << "  " << field_pointer << " = getelementptr "
               << plan.environment_layout.llvm_type
               << ", ptr %environment, i32 0, i32 " << capture.field_index << "\n";
        auto loaded_capture = next_llvm_temporary_name(thunk_state.next_temporary_index);
        output << "  " << loaded_capture << " = load " << capture.llvm_type
               << ", ptr " << field_pointer << "\n";
        auto capture_type = lowered_type_for_source_type_name(capture.source_type_name, context.lowering);
        thunk_state.immutable_bindings[capture.name] = LoweredExpression {
            .type = capture.llvm_type,
            .value = std::move(loaded_capture),
            .signedness = capture_type.has_value()
                ? capture_type->signedness
                : IntegerSignedness::not_integer,
        };
        thunk_state.source_type_names[capture.name] = capture.source_type_name;
    }

    for (auto index = std::size_t {0}; index + 1 < expression.nested_statements.size(); ++index) {
        auto const& statement = expression.nested_statements[index];
        if (statement == nullptr || !is_supported_concurrency_body_prefix(*statement)) {
            diagnostics.error(
                statement != nullptr ? statement->line : expression.line,
                "lowering does not yet support this " + std::string(expression_name) + " body statement"
            );
            return std::nullopt;
        }
    }

    auto lowered_result = lower_value_statement_block(
        expression.nested_statements,
        plan.result_type.type,
        plan.result_type.signedness,
        context,
        thunk_session,
        diagnostics,
        output,
        lower_final_control_flow_statement,
        lower_unit_deferred_cleanup_block
    );
    if (!lowered_result.has_value()) {
        diagnostics.error(
            result_expression->line,
            append_expression_lowering_failure(
                "lowering does not yet support this " + std::string(expression_name) + " body result",
                thunk_failures.expression
            )
        );
        return std::nullopt;
    }

    auto result_source_type_name = plan.result_source_type_name.empty()
        ? std::optional<std::string_view> {}
        : std::optional<std::string_view> {plan.result_source_type_name};
    if (!emit_function_return_cleanup_for_expression(
            *result_expression,
            result_source_type_name,
            context,
            thunk_session,
            diagnostics,
            output
        )) {
        return std::nullopt;
    }

    if (plan.result_type.type != "void") {
        output << "  store " << plan.result_type.type << " " << lowered_result->value
               << ", ptr %result_storage\n";
    }
    output << "  ret void\n";
    output << "}\n";

    parent_session.state.pending_function_definitions.insert(
        parent_session.state.pending_function_definitions.end(),
        std::make_move_iterator(thunk_state.pending_function_definitions.begin()),
        std::make_move_iterator(thunk_state.pending_function_definitions.end())
    );
    parent_session.state.pending_generated_module_symbols.insert(
        parent_session.state.pending_generated_module_symbols.end(),
        std::make_move_iterator(thunk_state.pending_generated_module_symbols.begin()),
        std::make_move_iterator(thunk_state.pending_generated_module_symbols.end())
    );
    auto definition = "define private void @" + plan.thunk_symbol_name +
        "(ptr %environment, ptr %result_storage) {\nentry:\n";
    for (auto const& allocation : thunk_state.function_entry_allocations) {
        definition += allocation;
    }
    definition += output.view();
    return definition;
}

auto emit_concurrency_cleanup_thunk(
    ConcurrencyExpressionPlan const& plan
) -> std::string {
    auto output = std::ostringstream {};
    output << "define private void @" << plan.cleanup_symbol_name << "(ptr %environment) {\n";
    output << "entry:\n";
    for (auto index = std::size_t {0}; index < plan.cleanup.owned_cleanup_candidates.size(); ++index) {
        auto const& candidate = plan.cleanup.owned_cleanup_candidates[index];
        auto const& action = plan.cleanup.owned_cleanup.actions[index];
        auto field_pointer = "%cleanup.field." + std::to_string(candidate.field_index);
        output << "  " << field_pointer << " = getelementptr " << plan.environment_layout.llvm_type
               << ", ptr %environment, i32 0, i32 " << candidate.field_index << "\n";
        output << "  ; cleanup candidate " << action.capture_name << ": " << action.source_type_name
               << " field " << action.field_index << " drop " << action.symbol_name << "\n";
        if (drop_calls_enabled(plan.cleanup.owned_cleanup)) {
            output << "  call void @" << action.symbol_name << "(ptr " << field_pointer << ")\n";
        }
    }
    output << "  ret void\n";
    output << "}\n";
    return output.str();
}

auto emit_abandoned_concurrency_handle_cleanup(
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    ConcurrencyBindingBaseline baseline
) -> bool {
    auto emit_binding_cleanup = [&context, &session, &diagnostics, &output](
        std::string const& binding_name,
        ConcurrencyBinding& binding,
        ConcurrencyRuntimeOperation synchronize_operation
    ) -> bool {
        auto sequence = dynamic_sequence_source_type(binding.result_source_type_name);
        if (!sequence.has_value() || sequence->kind != DynamicSequenceKind::dynamic_array) {
            auto const cleanup_symbol = semantics::owned_cleanup_abi_symbol_name(
                context.lowering.package_name,
                binding.result_source_type_name
            );
            if (std::ranges::find(
                    context.options.owned_cleanup_definition_symbols,
                    cleanup_symbol
                ) == context.options.owned_cleanup_definition_symbols.end()) {
                emit_concurrency_handle_destroy(binding, output);
                return true;
            }
            auto synchronize_call = concurrency_runtime_call(synchronize_operation);
            output << "  call " << synchronize_call.return_type << " @"
                   << synchronize_call.symbol_name << "(ptr " << binding.handle << ")\n";
            output << "  call void @" << cleanup_symbol << "(ptr "
                   << binding.result_storage << ")\n";
            emit_concurrency_handle_destroy(binding, output);
            return true;
        }
        auto cleanup_output = std::ostringstream {};
        if (!emit_dynamic_array_descriptor_cleanup_at_storage(
                context,
                session,
                cleanup_output,
                binding_name,
                binding.result_source_type_name,
                binding.result_storage
            )) {
            diagnostics.error(
                binding.source_line,
                "lowering could not prove cleanup for abandoned concurrency result of type " +
                    binding.result_source_type_name
            );
            return false;
        }
        auto synchronize_call = concurrency_runtime_call(synchronize_operation);
        output << "  call " << synchronize_call.return_type << " @"
               << synchronize_call.symbol_name << "(ptr " << binding.handle << ")\n";
        output << cleanup_output.str();
        emit_concurrency_handle_destroy(binding, output);
        return true;
    };

    auto const& threads = session.state.thread_binding_order;
    for (auto index = baseline.threads; index < threads.size(); ++index) {
        auto const& binding_name = threads[index];
        auto binding = session.state.thread_bindings.find(binding_name);
        if (binding == session.state.thread_bindings.end() ||
            binding->second.handle_destroyed) {
            continue;
        }

        if (!emit_binding_cleanup(
                binding_name,
                binding->second,
                ConcurrencyRuntimeOperation::join_thread
            )) {
            return false;
        }
    }
    auto const& tasks = session.state.task_binding_order;
    for (auto index = baseline.tasks; index < tasks.size(); ++index) {
        auto const& binding_name = tasks[index];
        auto binding = session.state.task_bindings.find(binding_name);
        if (binding == session.state.task_bindings.end() ||
            binding->second.handle_destroyed) {
            continue;
        }

        if (!emit_binding_cleanup(
                binding_name,
                binding->second,
                ConcurrencyRuntimeOperation::await_task
            )) {
            return false;
        }
    }
    return true;
}

}  // namespace orison::lowering
