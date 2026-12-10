#pragma once

#include "orison/diagnostics/diagnostic_bag.hpp"
#include "orison/lowering/branch_binding_scope.hpp"
#include "orison/lowering/expression_emitter.hpp"
#include "orison/lowering/llvm_cfg.hpp"
#include "orison/lowering/llvm_names.hpp"
#include "orison/lowering/loop_lowering_support.hpp"
#include "orison/lowering/lowering_diagnostics.hpp"
#include "orison/lowering/lowering_emission_context.hpp"
#include "orison/syntax/module_parser.hpp"

#include <sstream>
#include <string_view>

namespace orison::lowering {

template <typename FailureLowerer>
auto lower_nonvalue_guard_statement(
    syntax::StatementSyntax const& statement,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    std::string_view unsupported_condition_diagnostic,
    FailureLowerer lower_failure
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
            append_expression_lowering_failure(
                unsupported_condition_diagnostic,
                session.failures.expression
            )
        );
        return StatementFlow::failed;
    }

    auto const block_index = next_llvm_block_index(session.state.next_block_index);
    auto const failure_block = llvm_block_name("guard.failure", block_index);
    auto const merge_block = llvm_block_name("guard.merge", block_index);
    emit_llvm_conditional_branch(output, condition->value, merge_block, failure_block);

    emit_llvm_block_label(output, failure_block);
    session.state.current_block = failure_block;
    auto failure_scope = BranchBindingScope(session.state);
    auto failure_flow = lower_failure();
    if (failure_flow == StatementFlow::failed) {
        return StatementFlow::failed;
    }
    if (failure_flow == StatementFlow::falls_through) {
        emit_llvm_branch(output, merge_block);
    }

    failure_scope.reset();
    emit_llvm_block_label(output, merge_block);
    session.state.current_block = merge_block;
    return StatementFlow::falls_through;
}

}  // namespace orison::lowering
