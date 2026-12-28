#pragma once

#include "orison/diagnostics/diagnostic_bag.hpp"
#include "orison/lowering/concurrency_emitter.hpp"
#include "orison/lowering/deferred_cleanup.hpp"
#include "orison/lowering/dynamic_array_cleanup_plan.hpp"
#include "orison/lowering/function_lowering_session.hpp"
#include "orison/lowering/function_return_lowering.hpp"
#include "orison/lowering/lowered_value.hpp"
#include "orison/lowering/loop_lowering_support.hpp"
#include "orison/lowering/lowering_emission_context.hpp"
#include "orison/syntax/module_parser.hpp"

#include <algorithm>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace orison::lowering {

class LocalOwnedCleanupScope {
  public:
    explicit LocalOwnedCleanupScope(FunctionLoweringState& state)
        : state_(&state),
          owner_baseline_(state.active_owned_locals.size()) {
        for (auto const& cleanup_plan : state.dynamic_array_local_cleanup_plans) {
            auto const source_type = state.source_type_names.find(cleanup_plan.owner_name);
            if (source_type != state.source_type_names.end() &&
                source_type->second == cleanup_plan.source_type_name) {
                baseline_storages_.push_back(cleanup_plan.descriptor_storage_name);
            }
        }
        state.local_dynamic_array_cleanup_scope_baseline_storages.push_back(baseline_storages_);
        state.local_owned_scope_baselines.push_back(owner_baseline_);
    }

    LocalOwnedCleanupScope(LocalOwnedCleanupScope const&) = delete;
    auto operator=(LocalOwnedCleanupScope const&) -> LocalOwnedCleanupScope& = delete;

    ~LocalOwnedCleanupScope() {
        if (state_ == nullptr) {
            return;
        }
        std::erase_if(
            state_->dynamic_array_local_cleanup_plans,
            [&](DynamicArrayDescriptorCleanupPlan const& cleanup_plan) {
                auto const source_type = state_->source_type_names.find(cleanup_plan.owner_name);
                auto const direct_local = source_type != state_->source_type_names.end() &&
                    source_type->second == cleanup_plan.source_type_name;
                return direct_local &&
                    std::ranges::find(baseline_storages_, cleanup_plan.descriptor_storage_name) ==
                        baseline_storages_.end();
            }
        );
        for (auto index = owner_baseline_;
             index < state_->active_owned_locals.size();
             ++index) {
            auto const& owner_name = state_->active_owned_locals[index].owner_name;
            auto const descendant_prefix = owner_name + ".";
            std::erase_if(
                state_->ownership_transfers.consumed_owned_bindings,
                [&](std::string const& consumed_name) {
                    return consumed_name == owner_name || consumed_name.starts_with(descendant_prefix);
                }
            );
        }
        state_->active_owned_locals.resize(owner_baseline_);
        state_->local_dynamic_array_cleanup_scope_baseline_storages.pop_back();
        state_->local_owned_scope_baselines.pop_back();
    }

    auto new_direct_local_storages() const -> std::vector<std::string> {
        auto storages = std::vector<std::string> {};
        for (auto const& cleanup_plan : state_->dynamic_array_local_cleanup_plans) {
            auto const source_type = state_->source_type_names.find(cleanup_plan.owner_name);
            auto const direct_local = source_type != state_->source_type_names.end() &&
                source_type->second == cleanup_plan.source_type_name;
            if (direct_local &&
                std::ranges::find(baseline_storages_, cleanup_plan.descriptor_storage_name) ==
                    baseline_storages_.end()) {
                storages.push_back(cleanup_plan.descriptor_storage_name);
            }
        }
        return storages;
    }

    auto new_local_owner_names() const -> std::vector<std::string> {
        auto names = std::vector<std::string> {};
        for (auto index = state_->active_owned_locals.size();
             index > owner_baseline_;
             --index) {
            names.push_back(state_->active_owned_locals[index - 1].owner_name);
        }
        return names;
    }

  private:
    FunctionLoweringState* state_;
    std::vector<std::string> baseline_storages_;
    std::size_t owner_baseline_;
};

class SiblingStatementTailScope {
  public:
    SiblingStatementTailScope(
        FunctionLoweringState& state,
        std::span<syntax::StatementSyntax const* const> statements,
        std::size_t index
    ) : state_(&state),
        saved_tail_(std::move(state.sibling_statements_after_current)) {
        state.sibling_statements_after_current.clear();
        state.sibling_statements_after_current.reserve(statements.size() - index - 1);
        for (auto tail_index = index + 1; tail_index < statements.size(); ++tail_index) {
            state.sibling_statements_after_current.push_back(statements[tail_index]);
        }
        state.sibling_statements_after_current.insert(
            state.sibling_statements_after_current.end(),
            saved_tail_.begin(),
            saved_tail_.end()
        );
    }

    SiblingStatementTailScope(SiblingStatementTailScope const&) = delete;
    auto operator=(SiblingStatementTailScope const&) -> SiblingStatementTailScope& = delete;

    ~SiblingStatementTailScope() {
        if (state_ != nullptr) {
            state_->sibling_statements_after_current = std::move(saved_tail_);
        }
    }

  private:
    FunctionLoweringState* state_;
    std::vector<syntax::StatementSyntax const*> saved_tail_;
};

class FunctionStatementTailScope {
  public:
    FunctionStatementTailScope(
        FunctionLoweringState& state,
        std::span<syntax::StatementSyntax const* const> statements,
        std::size_t index
    ) : state_(&state),
        saved_tail_(std::move(state.function_statements_after_current)) {
        state.function_statements_after_current.clear();
        state.function_statements_after_current.reserve(statements.size() - index - 1);
        for (auto tail_index = index + 1; tail_index < statements.size(); ++tail_index) {
            state.function_statements_after_current.push_back(statements[tail_index]);
        }
    }

    FunctionStatementTailScope(FunctionStatementTailScope const&) = delete;
    auto operator=(FunctionStatementTailScope const&) -> FunctionStatementTailScope& = delete;

    ~FunctionStatementTailScope() {
        if (state_ != nullptr) {
            state_->function_statements_after_current = std::move(saved_tail_);
        }
    }

  private:
    FunctionLoweringState* state_;
    std::vector<syntax::StatementSyntax const*> saved_tail_;
};

auto lower_common_builtin_nonvalue_statement(
    syntax::StatementSyntax const& statement,
    std::optional<LoweredType> binding_type,
    std::string_view unsupported_let_diagnostic,
    std::string_view unsupported_var_diagnostic,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    DeferredCleanupBlockLowerer lower_cleanup_block
) -> std::optional<StatementFlow>;

template <typename LowerStatement>
auto lower_nonvalue_statement_block(
    std::span<syntax::StatementSyntax const* const> statements,
    std::string_view terminated_statement_diagnostic,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    DeferredCleanupBlockLowerer lower_cleanup_block,
    LowerStatement&& lower_statement
) -> StatementFlow {
    auto flow = StatementFlow::falls_through;
    auto const concurrency_baseline = session.state.concurrency_baseline();
    auto const cleanup_loop_workers = !session.state.loop_targets.empty();
    DeferredCleanupScope defer_scope(session.state);
    LocalOwnedCleanupScope local_cleanup_scope(session.state);
    for (auto index = std::size_t {0}; index < statements.size(); ++index) {
        auto const* statement = statements[index];
        if (statement == nullptr) {
            return StatementFlow::failed;
        }
        if (terminates_current_block(flow)) {
            diagnostics.error(statement->line, std::string(terminated_statement_diagnostic));
            return StatementFlow::failed;
        }

        auto const is_last_statement = index + 1 == statements.size();
        auto tail_scope = SiblingStatementTailScope {session.state, statements, index};
        auto const* previous_statement = session.state.loop_cleanup_statement;
        session.state.loop_cleanup_statement = cleanup_loop_workers ? statement : nullptr;
        flow = std::forward<LowerStatement>(lower_statement)(*statement, is_last_statement);
        session.state.loop_cleanup_statement = previous_statement;
        if (flow == StatementFlow::failed) {
            return StatementFlow::failed;
        }
    }
    if (flow == StatementFlow::falls_through &&
        !emit_deferred_cleanup_to_depth(
            defer_scope.cleanup_depth(),
            context,
            session,
            diagnostics,
            output,
            lower_cleanup_block
        )) {
        return StatementFlow::failed;
    }
    if (flow == StatementFlow::falls_through && cleanup_loop_workers &&
        !emit_abandoned_concurrency_handle_cleanup(context, session, diagnostics, output, concurrency_baseline)) {
        return StatementFlow::failed;
    }
    if (flow == StatementFlow::falls_through &&
        !emit_owned_local_cleanups_for_names(
            context,
            session,
            output,
            local_cleanup_scope.new_local_owner_names()
        )) {
        return StatementFlow::failed;
    }
    if (flow == StatementFlow::falls_through &&
        !emit_local_dynamic_array_cleanups_for_storages(
            context,
            session,
            output,
            local_cleanup_scope.new_direct_local_storages()
        )) {
        return StatementFlow::failed;
    }
    return flow;
}

template <typename InferBindingType, typename LowerRepeat, typename LowerFor, typename LowerUnsafe>
auto lower_common_nonvalue_statement(
    syntax::StatementSyntax const& statement,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    DeferredCleanupBlockLowerer lower_cleanup_block,
    InferBindingType&& infer_binding_type,
    std::string_view unsupported_let_diagnostic,
    std::string_view unsupported_var_diagnostic,
    LowerRepeat&& lower_repeat,
    LowerFor&& lower_for,
    LowerUnsafe&& lower_unsafe
) -> std::optional<StatementFlow> {
    auto binding_type = std::optional<LoweredType> {};
    if (statement.kind == syntax::StatementKind::let_binding ||
        statement.kind == syntax::StatementKind::var_binding) {
        auto type = std::forward<InferBindingType>(infer_binding_type)(statement, context, session.state);
        binding_type = type;
    }
    if (auto builtin = lower_common_builtin_nonvalue_statement(
            statement,
            binding_type,
            unsupported_let_diagnostic,
            unsupported_var_diagnostic,
            context,
            session,
            diagnostics,
            output,
            lower_cleanup_block
        )) {
        return builtin;
    }
    if (statement.kind == syntax::StatementKind::repeat_statement) {
        return std::forward<LowerRepeat>(lower_repeat)(statement);
    }
    if (statement.kind == syntax::StatementKind::for_statement) {
        return std::forward<LowerFor>(lower_for)(statement);
    }
    if (statement.kind == syntax::StatementKind::unsafe_statement) {
        return std::forward<LowerUnsafe>(lower_unsafe)(statement);
    }
    return std::nullopt;
}

}  // namespace orison::lowering
