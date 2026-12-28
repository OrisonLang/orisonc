#pragma once

#include "orison/diagnostics/diagnostic_bag.hpp"
#include "orison/lowering/branch_binding_scope.hpp"
#include "orison/lowering/concurrency_emitter.hpp"
#include "orison/lowering/expression_emitter.hpp"
#include "orison/lowering/function_lowering_session.hpp"
#include "orison/lowering/llvm_cfg.hpp"
#include "orison/lowering/loop_lowering_support.hpp"
#include "orison/lowering/lowering_emission_context.hpp"
#include "orison/lowering/lowering_diagnostics.hpp"
#include "orison/lowering/type_lowering.hpp"
#include "orison/syntax/module_parser.hpp"

#include <cstddef>
#include <iterator>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace orison::lowering {

struct WhileLoopBlockPlan {
    std::string condition_block;
    std::string body_block;
    std::string exit_block;
};

auto plan_while_loop_blocks(FunctionLoweringState& state) -> WhileLoopBlockPlan;

auto while_loop_targets(
    WhileLoopBlockPlan const& plan,
    std::size_t defer_cleanup_depth,
    std::vector<ContinuingConcurrencyBranchState>* break_concurrency_states,
    LoopCarriedConcurrencyState const* carried_concurrency_state
)
    -> LoopTargets;

template <typename LowerBody>
auto lower_while_loop_statement(
    syntax::StatementSyntax const& statement,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    LowerBody&& lower_body
) -> StatementFlow {
    if (statement.kind != syntax::StatementKind::while_statement) {
        diagnostics.error(statement.line, "while lowering requires a while statement");
        return StatementFlow::failed;
    }
    if (statement.nested_statements.empty()) {
        diagnostics.error(statement.line, "while lowering requires a non-empty body");
        return StatementFlow::failed;
    }

    auto block_plan = plan_while_loop_blocks(session.state);
    auto initial_thread_bindings = session.state.thread_bindings;
    auto initial_task_bindings = session.state.task_bindings;
    auto initial_thread_binding_order = session.state.thread_binding_order;
    auto initial_task_binding_order = session.state.task_binding_order;
    auto break_concurrency_states = std::vector<ContinuingConcurrencyBranchState> {};
    auto carried_concurrency_state = initialize_loop_carried_concurrency_state(session.state, output);

    emit_llvm_branch(output, block_plan.condition_block);
    emit_llvm_block_label(output, block_plan.condition_block);
    session.state.current_block = block_plan.condition_block;
    load_loop_carried_concurrency_state(carried_concurrency_state, session.state, output);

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
            append_expression_lowering_failure(
                "lowering does not yet support this while condition",
                session.failures.expression
            )
        );
        return StatementFlow::failed;
    }
    store_loop_carried_concurrency_state(carried_concurrency_state, session.state, output);
    emit_llvm_conditional_branch(
        output,
        condition->value,
        block_plan.body_block,
        block_plan.exit_block
    );
    auto condition_exit_concurrency_state = ContinuingConcurrencyBranchState {
        .thread_bindings = session.state.thread_bindings,
        .task_bindings = session.state.task_bindings,
        .exit_block = session.state.current_block,
    };

    emit_llvm_block_label(output, block_plan.body_block);
    session.state.current_block = block_plan.body_block;
    auto loop_scope = LoopTargetScope {
        session.state,
        while_loop_targets(
            block_plan,
            session.state.defer_cleanup_scopes.size(),
            &break_concurrency_states,
            &carried_concurrency_state
        ),
    };
    auto body_scope = BranchBindingScope(session.state);
    load_loop_carried_concurrency_state(carried_concurrency_state, session.state, output);
    auto body_flow = lower_body();
    if (body_flow == StatementFlow::failed) {
        return StatementFlow::failed;
    }
    if (body_flow == StatementFlow::falls_through) {
        store_loop_carried_concurrency_state(carried_concurrency_state, session.state, output);
        emit_llvm_branch(output, block_plan.condition_block);
        body_scope.commit_ownership_transfers(session.state.ownership_transfers);
    }

    emit_llvm_block_label(output, block_plan.exit_block);
    session.state.current_block = block_plan.exit_block;
    auto exit_concurrency_states = std::vector<ContinuingConcurrencyBranchState> {};
    exit_concurrency_states.reserve(1 + break_concurrency_states.size());
    exit_concurrency_states.push_back(std::move(condition_exit_concurrency_state));
    exit_concurrency_states.insert(
        exit_concurrency_states.end(),
        std::make_move_iterator(break_concurrency_states.begin()),
        std::make_move_iterator(break_concurrency_states.end())
    );
    session.state.thread_binding_order = std::move(initial_thread_binding_order);
    session.state.task_binding_order = std::move(initial_task_binding_order);
    merge_continuing_concurrency_bindings(
        initial_thread_bindings,
        initial_task_bindings,
        exit_concurrency_states,
        session.state,
        output
    );
    return StatementFlow::falls_through;
}

}  // namespace orison::lowering
