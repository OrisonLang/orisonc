#pragma once

#include "orison/diagnostics/diagnostic_bag.hpp"
#include "orison/lowering/branch_binding_scope.hpp"
#include "orison/lowering/conditional_plan.hpp"
#include "orison/lowering/concurrency_emitter.hpp"
#include "orison/lowering/expression_emitter.hpp"
#include "orison/lowering/llvm_cfg.hpp"
#include "orison/lowering/llvm_names.hpp"
#include "orison/lowering/loop_lowering_support.hpp"
#include "orison/lowering/lowering_diagnostics.hpp"
#include "orison/lowering/lowering_emission_context.hpp"
#include "orison/lowering/ownership_transfer.hpp"
#include "orison/syntax/module_parser.hpp"

#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace orison::lowering {

template <typename ThenLowerer, typename ElseLowerer>
auto lower_nonvalue_if_statement(
    syntax::StatementSyntax const& statement,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    std::string_view unsupported_condition_diagnostic,
    bool emit_merge_for_fully_terminated,
    ThenLowerer lower_then,
    ElseLowerer lower_else
) -> StatementFlow {
    auto condition = lower_expression(
        statement.expression,
        "i1",
        IntegerSignedness::not_integer,
        context,
        session,
        output
    );
    if (!condition.has_value()) {
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(unsupported_condition_diagnostic, session.failures.expression)
        );
        return StatementFlow::failed;
    }

    auto plan = plan_conditional(
        ConditionalPlanKind::if_statement,
        next_llvm_block_index(session.state.next_block_index)
    );
    auto const has_else = !statement.alternate_statements.empty();
    auto initial_thread_bindings = session.state.thread_bindings;
    auto initial_task_bindings = session.state.task_bindings;
    auto initial_thread_binding_order = session.state.thread_binding_order;
    auto initial_task_binding_order = session.state.task_binding_order;
    auto initial_exit_block = session.state.current_block;
    auto binding_scope = BranchBindingScope(session.state);
    auto fallthrough_ownership_transfers = std::vector<OwnershipTransferState> {};
    auto continuing_concurrency_states = std::vector<ContinuingConcurrencyBranchState> {};
    emit_llvm_conditional_branch(
        output,
        condition->value,
        plan.then_block,
        has_else ? plan.else_block : plan.merge_block
    );

    emit_llvm_block_label(output, plan.then_block);
    session.state.current_block = plan.then_block;
    auto then_flow = lower_then();
    if (then_flow == StatementFlow::failed) {
        return StatementFlow::failed;
    }
    if (then_flow == StatementFlow::falls_through) {
        fallthrough_ownership_transfers.push_back(session.state.ownership_transfers);
        continuing_concurrency_states.push_back(ContinuingConcurrencyBranchState {
            .thread_bindings = session.state.thread_bindings,
            .task_bindings = session.state.task_bindings,
            .exit_block = session.state.current_block,
        });
        emit_llvm_branch(output, plan.merge_block);
    }

    auto else_flow = StatementFlow::falls_through;
    if (has_else) {
        binding_scope.reset();
        session.state.thread_bindings = initial_thread_bindings;
        session.state.task_bindings = initial_task_bindings;
        session.state.thread_binding_order = initial_thread_binding_order;
        session.state.task_binding_order = initial_task_binding_order;
        emit_llvm_block_label(output, plan.else_block);
        session.state.current_block = plan.else_block;
        else_flow = lower_else();
        if (else_flow == StatementFlow::failed) {
            return StatementFlow::failed;
        }
        if (else_flow == StatementFlow::falls_through) {
            fallthrough_ownership_transfers.push_back(session.state.ownership_transfers);
            continuing_concurrency_states.push_back(ContinuingConcurrencyBranchState {
                .thread_bindings = session.state.thread_bindings,
                .task_bindings = session.state.task_bindings,
                .exit_block = session.state.current_block,
            });
            emit_llvm_branch(output, plan.merge_block);
        }
    } else {
        fallthrough_ownership_transfers.push_back(binding_scope.saved_ownership_transfers());
        continuing_concurrency_states.push_back(ContinuingConcurrencyBranchState {
            .thread_bindings = initial_thread_bindings,
            .task_bindings = initial_task_bindings,
            .exit_block = std::move(initial_exit_block),
        });
    }

    auto const fully_terminated =
        terminates_current_block(then_flow) && has_else && terminates_current_block(else_flow);
    auto const terminated_flow =
        then_flow == StatementFlow::returns_from_function &&
            else_flow == StatementFlow::returns_from_function
        ? StatementFlow::returns_from_function
        : StatementFlow::terminated;
    if (fully_terminated && !emit_merge_for_fully_terminated) {
        return terminated_flow;
    }

    auto merged_transfers = merge_ownership_transfer_states(fallthrough_ownership_transfers);
    if (!merged_transfers.has_value()) {
        diagnostics.error(
            statement.line,
            "if branch ownership mismatch: owned transfers must match across all continuing branches"
        );
        return StatementFlow::failed;
    }
    binding_scope.commit_ownership_transfers(std::move(*merged_transfers));
    emit_llvm_block_label(output, plan.merge_block);
    session.state.current_block = plan.merge_block;
    if (fully_terminated) {
        emit_llvm_unreachable(output);
        return terminated_flow;
    }
    session.state.thread_binding_order = initial_thread_binding_order;
    session.state.task_binding_order = initial_task_binding_order;
    merge_continuing_concurrency_bindings(
        initial_thread_bindings,
        initial_task_bindings,
        continuing_concurrency_states,
        session.state,
        output
    );
    return StatementFlow::falls_through;
}

}  // namespace orison::lowering
