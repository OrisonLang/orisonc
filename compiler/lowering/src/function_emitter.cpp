#include "orison/lowering/control_flow_emitter.hpp"
#include "orison/lowering/addressable_binding.hpp"
#include "orison/lowering/aggregate_path.hpp"
#include "orison/lowering/branch_binding_scope.hpp"
#include "orison/lowering/cleanup_plan_owner.hpp"
#include "orison/lowering/concurrency_emitter.hpp"
#include "orison/lowering/concurrency_plan.hpp"
#include "orison/lowering/concurrency_runtime.hpp"
#include "orison/lowering/coroutine_plan.hpp"
#include "orison/lowering/dynamic_array_cleanup_plan.hpp"
#include "orison/lowering/dynamic_array_runtime.hpp"
#include "orison/lowering/expression_emitter.hpp"
#include "orison/lowering/for_loop_lowering.hpp"
#include "orison/lowering/function_emitter.hpp"
#include "orison/lowering/function_lowering_session.hpp"
#include "orison/lowering/function_return_lowering.hpp"
#include "orison/lowering/generic_call_resolution.hpp"
#include "orison/lowering/llvm_cfg.hpp"
#include "orison/lowering/lowering_context.hpp"
#include "orison/lowering/lowering_diagnostics.hpp"
#include "orison/lowering/lowering_emission_context.hpp"
#include "orison/lowering/lowering_failure_lifecycle.hpp"
#include "orison/lowering/loop_lowering_support.hpp"
#include "orison/lowering/llvm_names.hpp"
#include "orison/lowering/member_call_receiver.hpp"
#include "orison/lowering/nonvalue_if_lowering.hpp"
#include "orison/lowering/nonvalue_guard_lowering.hpp"
#include "orison/lowering/nonvalue_switch_lowering.hpp"
#include "orison/lowering/ownership_transfer.hpp"
#include "orison/lowering/repeat_loop_lowering.hpp"
#include "orison/lowering/statement_body_lowering.hpp"
#include "orison/lowering/statement_emitter.hpp"
#include "orison/lowering/statement_pointer_adapter.hpp"
#include "orison/lowering/source_type_queries.hpp"
#include "orison/lowering/string_constants.hpp"
#include "orison/lowering/type_lowering.hpp"
#include "orison/lowering/unit_deferred_cleanup.hpp"
#include "orison/lowering/unsafe_block_lowering.hpp"
#include "orison/lowering/while_emitter.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <memory>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace orison::lowering {
namespace {

using EmissionContext = LoweringEmissionContext;

auto lower_unit_statement_block(
    std::span<syntax::StatementSyntax const*> statements,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow;

auto lower_unit_statement_block(
    std::vector<syntax::StatementSyntax> const& statements,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow;

auto lower_unit_statement_block(
    std::vector<syntax::StatementSyntax const*> const& statements,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow;

auto lower_unit_statement_block(
    std::vector<std::unique_ptr<syntax::StatementSyntax>> const& statements,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow;

auto lower_unit_statement(
    syntax::StatementSyntax const& statement,
    bool is_last_statement,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow;

auto append_generic_record_constructor_inference_detail(
    std::string message,
    syntax::ExpressionSyntax const& expression,
    EmissionContext const& context,
    FunctionLoweringSession const& session
) -> std::string {
    if (auto detail = generic_record_constructor_inference_failure_detail(
            expression,
            context.lowering,
            session.state
        )) {
        message += ": ";
        message += *detail;
    }
    return message;
}

auto append_ternary_source_type_mismatch_detail(
    std::string message,
    syntax::ExpressionSyntax const& expression,
    EmissionContext const& context,
    FunctionLoweringSession const& session
) -> std::string {
    if (expression.kind != syntax::ExpressionKind::ternary ||
        expression.right == nullptr ||
        expression.alternate == nullptr) {
        return message;
    }

    auto then_source_type = source_type_name_for_expression(
        *expression.right,
        context.lowering,
        session.state
    );
    auto else_source_type = source_type_name_for_expression(
        *expression.alternate,
        context.lowering,
        session.state
    );
    if (!then_source_type.has_value() ||
        !else_source_type.has_value() ||
        *then_source_type == *else_source_type) {
        return message;
    }

    message += ": let initializer has incompatible ternary arm source types: ";
    message += *then_source_type;
    message += " and ";
    message += *else_source_type;
    return message;
}

auto lower_unit_if_statement(
    syntax::StatementSyntax const& statement,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow;

auto lower_unit_switch_statement(
    syntax::StatementSyntax const& statement,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow;

auto lower_function_repeat_statement(
    syntax::StatementSyntax const& statement,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow;

auto lower_guard_statement_block(
    std::span<syntax::StatementSyntax const*> statements,
    std::string_view return_llvm_type,
    IntegerSignedness return_signedness,
    std::optional<std::string_view> return_source_type_name,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow;

auto lower_function_for_statement(
    syntax::StatementSyntax const& statement,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow;

auto lower_function_unsafe_statement(
    syntax::StatementSyntax const& statement,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow;

auto statement_returns_from_function_on_every_path(
    syntax::StatementSyntax const& statement
) -> bool;

auto statement_block_returns_from_function_on_every_path(
    std::vector<syntax::StatementSyntax> const& statements
) -> bool {
    return !statements.empty() && statement_returns_from_function_on_every_path(statements.back());
}

auto switch_case_returns_from_function_on_every_path(
    syntax::SwitchCaseSyntax const& switch_case
) -> bool {
    return !switch_case.statements.empty() &&
           statement_returns_from_function_on_every_path(*switch_case.statements.back());
}

auto statement_returns_from_function_on_every_path(
    syntax::StatementSyntax const& statement
) -> bool {
    if (statement.kind == syntax::StatementKind::return_statement) {
        return true;
    }
    if (statement.kind == syntax::StatementKind::unsafe_statement) {
        return statement_block_returns_from_function_on_every_path(statement.nested_statements);
    }
    if (statement.kind == syntax::StatementKind::if_statement) {
        return !statement.alternate_statements.empty() &&
               statement_block_returns_from_function_on_every_path(statement.nested_statements) &&
               statement_block_returns_from_function_on_every_path(statement.alternate_statements);
    }
    if (statement.kind == syntax::StatementKind::switch_statement) {
        return !statement.switch_cases.empty() &&
               std::ranges::all_of(
                   statement.switch_cases,
                   switch_case_returns_from_function_on_every_path
               );
    }
    return false;
}

auto lower_guard_statement(
    syntax::StatementSyntax const& statement,
    std::string_view return_llvm_type,
    IntegerSignedness return_signedness,
    std::optional<std::string_view> return_source_type_name,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow;

auto lower_nonvoid_if_statement(
    syntax::StatementSyntax const& statement,
    std::string_view return_llvm_type,
    IntegerSignedness return_signedness,
    std::optional<std::string_view> return_source_type_name,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow;

auto lower_nonvoid_switch_statement(
    syntax::StatementSyntax const& statement,
    std::string_view return_llvm_type,
    IntegerSignedness return_signedness,
    std::optional<std::string_view> return_source_type_name,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow;

struct RecurBackedgeIncoming {
    std::string predecessor;
    std::vector<LoweredExpression> arguments;
};

auto lower_direct_final_recur_statement(
    syntax::StatementSyntax const& statement,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    std::vector<RecurBackedgeIncoming>& backedge_incomings
) -> bool;

auto is_empty_expression(syntax::ExpressionSyntax const& expression) -> bool {
    return expression.text.empty() && expression.arguments.empty() && expression.nested_statements.empty() &&
           expression.left == nullptr && expression.right == nullptr && expression.alternate == nullptr;
}

auto is_explicit_unit_expression(syntax::ExpressionSyntax const& expression) -> bool {
    return expression.kind == syntax::ExpressionKind::name && expression.text == "unit";
}

auto is_concurrency_expression(syntax::ExpressionSyntax const& expression) -> bool {
    return expression.kind == syntax::ExpressionKind::task ||
           expression.kind == syntax::ExpressionKind::thread ||
           (expression.kind == syntax::ExpressionKind::unary && expression.text == "await");
}

auto concurrency_expression_name(syntax::ExpressionSyntax const& expression) -> std::string {
    if (expression.kind == syntax::ExpressionKind::task) {
        return "task";
    }
    if (expression.kind == syntax::ExpressionKind::thread) {
        return "thread";
    }
    if (expression.kind == syntax::ExpressionKind::unary && expression.text == "await") {
        return "await";
    }
    return expression.text;
}

void prescan_runtime_indexed_member_cleanup_readiness_statement(
    syntax::StatementSyntax const& statement,
    EmissionContext const& context,
    FunctionLoweringState& state
);

auto same_runtime_indexed_member_cleanup_prescan_key(
    RuntimeIndexedPartialOwner const& lhs,
    RuntimeIndexedPartialOwner const& rhs
) -> bool {
    return lhs.owner_name == rhs.owner_name &&
        lhs.index_expression_text == rhs.index_expression_text &&
        lhs.element_source_type_name == rhs.element_source_type_name &&
        lhs.moved_source_type_name == rhs.moved_source_type_name &&
        lhs.moved_member_path == rhs.moved_member_path;
}

auto has_runtime_indexed_member_cleanup_prescan_record(
    FunctionLoweringState const& state,
    RuntimeIndexedPartialOwner const& candidate
) -> bool {
    return std::ranges::any_of(
        state.ownership_transfers.runtime_indexed_partial_owners,
        [&](RuntimeIndexedPartialOwner const& recorded) {
            return same_runtime_indexed_member_cleanup_prescan_key(recorded, candidate);
        }
    );
}

auto has_runtime_indexed_member_cleanup_argument_path(
    syntax::ExpressionSyntax const& argument,
    FunctionLoweringState const& state
) -> bool {
    auto path = collect_named_aggregate_path(argument);
    if (!path.has_value() ||
        path->base_expression == nullptr ||
        path->steps.size() < 2 ||
        path->steps.front().kind != AggregatePathStepKind::index ||
        path->steps.front().index_expression == nullptr) {
        return false;
    }

    auto source_type = state.source_type_names.find(path->base_expression->text);
    if (source_type == state.source_type_names.end()) {
        return false;
    }

    return dynamic_array_element_source_type_name(source_type->second).has_value();
}

void prescan_runtime_indexed_member_cleanup_readiness_expression(
    syntax::ExpressionSyntax const& expression,
    EmissionContext const& context,
    FunctionLoweringState& state
) {
    if (expression.kind == syntax::ExpressionKind::call &&
        expression.left != nullptr &&
        expression.left->kind == syntax::ExpressionKind::name) {
        if (auto record = context.lowering.records.find(expression.left->text);
            record != context.lowering.records.end()) {
            auto const argument_count = std::min(expression.arguments.size(), record->second.fields.size());
            for (auto index = std::size_t {0}; index < argument_count; ++index) {
                if (!has_runtime_indexed_member_cleanup_argument_path(
                        expression.arguments[index],
                        state
                    )) {
                    continue;
                }
                auto owner = runtime_indexed_partial_owner_for_constructor_argument(
                    expression.arguments[index],
                    record->second.fields[index].source_type_name,
                    context.lowering,
                    state
                );
                if (owner.has_value() && !has_runtime_indexed_member_cleanup_prescan_record(state, *owner)) {
                    owner->constructor_move_enabled = true;
                    owner->source_line = expression.arguments[index].line;
                    record_runtime_indexed_partial_owner(
                        state.ownership_transfers,
                        *owner,
                        state.current_block,
                        context.options.enable_runtime_indexed_cleanup_emission,
                        context.options.enable_runtime_indexed_member_cleanup_ir_mutation_request,
                        context.options.enable_runtime_indexed_member_cleanup_production_gate_request,
                        context.options.enable_runtime_indexed_member_cleanup_apply_authorization_request,
                        context.options.enable_runtime_indexed_member_cleanup_rewrite_execution_request
                    );
                }
            }
        }
    }

    for (auto const& argument : expression.arguments) {
        prescan_runtime_indexed_member_cleanup_readiness_expression(argument, context, state);
    }
    if (expression.left != nullptr) {
        prescan_runtime_indexed_member_cleanup_readiness_expression(*expression.left, context, state);
    }
    if (expression.right != nullptr) {
        prescan_runtime_indexed_member_cleanup_readiness_expression(*expression.right, context, state);
    }
    if (expression.alternate != nullptr) {
        prescan_runtime_indexed_member_cleanup_readiness_expression(*expression.alternate, context, state);
    }
    for (auto const& nested_statement : expression.nested_statements) {
        if (nested_statement != nullptr) {
            prescan_runtime_indexed_member_cleanup_readiness_statement(*nested_statement, context, state);
        }
    }
}

void prescan_runtime_indexed_member_cleanup_readiness_statement(
    syntax::StatementSyntax const& statement,
    EmissionContext const& context,
    FunctionLoweringState& state
) {
    if ((statement.kind == syntax::StatementKind::let_binding ||
         statement.kind == syntax::StatementKind::var_binding) &&
        !statement.annotated_type.name.empty()) {
        state.source_type_names[statement.name] = render_source_type_name(statement.annotated_type);
    }

    prescan_runtime_indexed_member_cleanup_readiness_expression(statement.expression, context, state);
    prescan_runtime_indexed_member_cleanup_readiness_expression(statement.assignment_target, context, state);
    for (auto const& nested_statement : statement.nested_statements) {
        prescan_runtime_indexed_member_cleanup_readiness_statement(nested_statement, context, state);
    }
    for (auto const& alternate_statement : statement.alternate_statements) {
        prescan_runtime_indexed_member_cleanup_readiness_statement(alternate_statement, context, state);
    }
    for (auto const& switch_case : statement.switch_cases) {
        prescan_runtime_indexed_member_cleanup_readiness_expression(switch_case.pattern, context, state);
        for (auto const& nested_statement : switch_case.statements) {
            if (nested_statement != nullptr) {
                prescan_runtime_indexed_member_cleanup_readiness_statement(*nested_statement, context, state);
            }
        }
    }
}

void prescan_runtime_indexed_member_cleanup_readiness(
    std::vector<syntax::StatementSyntax> const& statements,
    EmissionContext const& context,
    FunctionLoweringState& state
) {
    if (!context.options.enable_runtime_indexed_cleanup_emission ||
        !context.options.enable_runtime_indexed_constructor_move ||
        runtime_indexed_member_cleanup_rewrite_enabled(context.options)) {
        return;
    }

    for (auto const& statement : statements) {
        prescan_runtime_indexed_member_cleanup_readiness_statement(statement, context, state);
    }
}

auto is_thread_join_expression(
    syntax::ExpressionSyntax const& expression,
    FunctionLoweringState const& state
) -> bool {
    if (expression.kind != syntax::ExpressionKind::call ||
        expression.left == nullptr ||
        expression.left->kind != syntax::ExpressionKind::member_access ||
        expression.left->text != "join" ||
        expression.left->left == nullptr ||
        expression.left->left->kind != syntax::ExpressionKind::name) {
        return false;
    }
    return state.thread_bindings.contains(expression.left->left->text);
}

auto source_type_has_dynamic_array_cleanup_descendant(
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t depth = 0
) -> bool {
    if (depth > 16) {
        return false;
    }
    auto sequence = dynamic_sequence_source_type(source_type_name);
    if (sequence.has_value() && sequence->kind == DynamicSequenceKind::dynamic_array) {
        return true;
    }
    if (auto element_source_type = array_element_source_type_name(source_type_name)) {
        return source_type_has_dynamic_array_cleanup_descendant(
            *element_source_type,
            context,
            depth + 1
        );
    }
    auto const choice = context.choices.find(std::string {source_type_name});
    if (choice != context.choices.end()) {
        return std::ranges::any_of(
            choice->second.variants,
            [&](LoweredChoiceVariant const& variant) {
                return std::ranges::any_of(
                    variant.payloads,
                    [&](LoweredChoicePayload const& payload) {
                        return source_type_has_dynamic_array_cleanup_descendant(
                            payload.source_type_name,
                            context,
                            depth + 1
                        );
                    }
                );
            }
        );
    }
    auto const record = context.records.find(std::string {source_type_name});
    if (record == context.records.end()) {
        return false;
    }
    return std::ranges::any_of(
        record->second.fields,
        [&](LoweredRecordField const& field) {
            return source_type_has_dynamic_array_cleanup_descendant(
                field.source_type_name,
                context,
                depth + 1
            );
        }
    );
}

auto is_supported_owned_recur_choice_parameter(
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t depth
) -> bool;

auto is_supported_owned_recur_fixed_array_parameter(
    std::string_view source_type_name,
    LoweringContext const& context
) -> bool;

auto is_supported_owned_recur_record_parameter(
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t depth = 0
) -> bool {
    if (depth > 16) {
        return false;
    }
    auto const record = context.records.find(std::string {source_type_name});
    if (record == context.records.end() || record->second.fields.empty() ||
        !source_type_has_dynamic_array_cleanup_descendant(source_type_name, context, depth)) {
        return false;
    }
    return std::ranges::all_of(
        record->second.fields,
        [&](LoweredRecordField const& field) {
            if (is_trivially_finalizable_source_type(field.source_type_name, context)) {
                return true;
            }
            auto element_source_type = dynamic_array_element_source_type_name(field.source_type_name);
            if (element_source_type.has_value()) {
                return is_scalar_or_nonowning_source_type(*element_source_type) ||
                    context.records.contains(*element_source_type) ||
                    (context.choices.contains(*element_source_type) &&
                     (is_trivially_finalizable_source_type(*element_source_type, context) ||
                      is_supported_owned_recur_choice_parameter(
                          *element_source_type,
                          context,
                          depth + 1
                      )));
            }
            if (context.choices.contains(field.source_type_name)) {
                return is_supported_owned_recur_choice_parameter(
                    field.source_type_name,
                    context,
                    depth + 1
                );
            }
            if (array_element_source_type_name(field.source_type_name).has_value()) {
                return is_supported_owned_recur_fixed_array_parameter(
                    field.source_type_name,
                    context
                );
            }
            return is_supported_owned_recur_record_parameter(
                field.source_type_name,
                context,
                depth + 1
            );
        }
    );
}

auto is_supported_owned_recur_fixed_array_parameter(
    std::string_view source_type_name,
    LoweringContext const& context
) -> bool {
    auto element_source_type = array_element_source_type_name(source_type_name);
    if (!element_source_type.has_value()) {
        return false;
    }

    while (auto nested_element_source_type = array_element_source_type_name(*element_source_type)) {
        element_source_type = std::move(nested_element_source_type);
    }

    if (is_supported_owned_recur_record_parameter(*element_source_type, context)) {
        return true;
    }
    if (context.choices.contains(*element_source_type)) {
        return is_supported_owned_recur_choice_parameter(*element_source_type, context, 0);
    }
    return maybe_payload_source_type_name(*element_source_type).has_value() &&
        !is_trivially_finalizable_source_type(*element_source_type, context);
}

auto is_supported_owned_recur_choice_parameter(
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t depth = 0
) -> bool {
    if (depth > 16) {
        return false;
    }
    auto const choice = context.choices.find(std::string {source_type_name});
    if (choice == context.choices.end() || choice->second.llvm_type_name == "i32") {
        return false;
    }

    auto has_owned_payload = false;
    for (auto const& variant : choice->second.variants) {
        for (auto const& payload : variant.payloads) {
            if (is_trivially_finalizable_source_type(payload.source_type_name, context)) {
                continue;
            }
            auto element_source_type = dynamic_array_element_source_type_name(payload.source_type_name);
            if (element_source_type.has_value() &&
                (is_scalar_or_nonowning_source_type(*element_source_type) ||
                 context.records.contains(*element_source_type))) {
                has_owned_payload = true;
                continue;
            }
            if (is_supported_owned_recur_record_parameter(payload.source_type_name, context) ||
                is_supported_owned_recur_fixed_array_parameter(payload.source_type_name, context)) {
                has_owned_payload = true;
                continue;
            }
            if (context.choices.contains(payload.source_type_name) &&
                is_supported_owned_recur_choice_parameter(
                    payload.source_type_name,
                    context,
                    depth + 1
                )) {
                has_owned_payload = true;
                continue;
            }
            return false;
        }
    }
    return has_owned_payload;
}

auto owned_cleanup_symbol_available(
    std::string_view source_type_name,
    std::string_view package_name,
    LlvmIrEmissionOptions const& options
) -> std::optional<std::string> {
    auto symbol_name = semantics::owned_cleanup_abi_symbol_name(package_name, source_type_name);
    if (std::ranges::find(options.owned_cleanup_definition_symbols, symbol_name) !=
        options.owned_cleanup_definition_symbols.end()) {
        return symbol_name;
    }
    auto const external_authorization = std::ranges::find_if(
        options.semantic_owned_cleanup_lowering_authorizations,
        [&](semantics::OwnedCleanupLoweringAuthorization const& authorization) {
            return authorization.authorized &&
                authorization.site.source_type_name == source_type_name &&
                !authorization.site.abi_symbol_name.empty();
        }
    );
    return external_authorization == options.semantic_owned_cleanup_lowering_authorizations.end()
        ? std::nullopt
        : std::optional<std::string> {external_authorization->site.abi_symbol_name};
}

auto owner_has_runtime_indexed_cleanup_plan(
    std::string_view owner_name,
    FunctionLoweringState const& state
) -> bool {
    return std::ranges::any_of(
        state.ownership_transfers.runtime_indexed_cleanup_emission_plans,
        [&](RuntimeIndexedCleanupEmissionPlan const& plan) {
            return plan.owner_name == owner_name;
        }
    );
}

auto owner_contains_runtime_indexed_cleanup_plan(
    std::string_view owner_name,
    FunctionLoweringState const& state
) -> bool {
    auto owner_prefix = std::string {owner_name};
    owner_prefix += ".";
    return std::ranges::any_of(
        state.ownership_transfers.runtime_indexed_cleanup_emission_plans,
        [&](RuntimeIndexedCleanupEmissionPlan const& plan) {
            return plan.owner_name == owner_name || plan.owner_name.starts_with(owner_prefix);
        }
    );
}

auto owner_has_local_dynamic_array_cleanup_plan(
    std::string_view owner_name,
    FunctionLoweringSession const& session
) -> bool {
    return owner_has_local_dynamic_array_cleanup_plan(owner_name, session.state);
}

void remove_local_dynamic_array_cleanup_plans_for_owner(
    std::string_view owner_name,
    FunctionLoweringSession& session
) {
    remove_local_dynamic_array_cleanup_plans_for_owner(owner_name, session.state);
}

void remove_runtime_indexed_owner_local_dynamic_array_cleanup_plans(FunctionLoweringSession& session) {
    auto owner_names = std::vector<std::string> {};
    owner_names.reserve(session.state.ownership_transfers.runtime_indexed_cleanup_emission_plans.size());
    for (auto const& plan : session.state.ownership_transfers.runtime_indexed_cleanup_emission_plans) {
        owner_names.push_back(plan.owner_name);
    }
    std::ranges::sort(owner_names);
    auto const duplicate = std::ranges::unique(owner_names);
    owner_names.erase(duplicate.begin(), duplicate.end());
    for (auto const& owner_name : owner_names) {
        remove_local_dynamic_array_cleanup_plans_for_owner(owner_name, session);
    }
}

auto emit_owned_cleanup_record_local_cleanups_impl(
    EmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output,
    std::vector<std::string> const* owner_filter
) -> bool {
    auto candidates = owner_filter == nullptr
        ? std::vector<std::string> {}
        : *owner_filter;
    if (owner_filter == nullptr) {
        candidates.reserve(session.state.source_type_names.size());
        for (auto const& [name, _] : session.state.source_type_names) {
            candidates.push_back(name);
        }
        std::ranges::sort(candidates);
    }

    auto names = std::vector<std::string> {};
    names.reserve(candidates.size());
    for (auto const& name : candidates) {
        auto const source_type = session.state.source_type_names.find(name);
        if (source_type == session.state.source_type_names.end()) {
            continue;
        }
        auto const is_parameter =
            std::ranges::find(session.state.parameter_names, name) != session.state.parameter_names.end();
        if (is_parameter && !session.state.owned_recur_record_parameter_names.contains(name)) {
            continue;
        }
        if (consumed_owned_binding_or_descendant_name(session.state.ownership_transfers, name).has_value()) {
            continue;
        }
        if (owner_contains_runtime_indexed_cleanup_plan(name, session.state)) {
            continue;
        }
        auto const record = context.lowering.records.find(source_type->second);
        if (record == context.lowering.records.end()) {
            continue;
        }
        if (!source_type_has_dynamic_array_cleanup_descendant(source_type->second, context.lowering)) {
            continue;
        }
        if (owner_filter == nullptr && !is_parameter &&
            !owner_has_local_dynamic_array_cleanup_plan(name, session)) {
            continue;
        }
        if (!owned_cleanup_symbol_available(
                source_type->second,
                context.lowering.package_name,
                context.options
            ).has_value()) {
            continue;
        }
        if (!aggregate_storage_for_name(name, session.state).has_value()) {
            continue;
        }
        names.push_back(name);
    }

    for (auto const& name : names) {
        auto const source_type = session.state.source_type_names.find(name);
        if (source_type == session.state.source_type_names.end()) {
            continue;
        }
        auto const record = context.lowering.records.find(source_type->second);
        auto const storage = aggregate_storage_for_name(name, session.state);
        auto const symbol = owned_cleanup_symbol_available(
            source_type->second,
            context.lowering.package_name,
            context.options
        );
        if (record == context.lowering.records.end() || !storage.has_value() || !symbol.has_value()) {
            continue;
        }

        output << "  call void @" << *symbol << "(ptr " << *storage << ")\n";
        output << "  store " << record->second.llvm_type_name << " zeroinitializer, ptr " << *storage << "\n";
        remove_local_dynamic_array_cleanup_plans_for_owner(name, session);
        mark_owned_binding_consumed(session.state.ownership_transfers, name);
    }
    return true;
}

auto emit_moved_owned_recur_record_field_zeros(
    EmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output,
    LoweredRecordLayout const& record,
    std::string const& owner_name,
    std::string const& storage
) -> bool {
    for (auto const& field : record.fields) {
        auto const field_owner_name = owner_name + "." + field.name;
        if (!consumed_owned_binding_or_descendant_name(
                session.state.ownership_transfers,
                field_owner_name
            ).has_value()) {
            continue;
        }
        auto const field_address = "%" + owner_name + ".recur.cleanup." + field.name +
            ".moved.addr" + std::to_string(session.state.next_temporary_index++);
        output << "  " << field_address << " = getelementptr " << record.llvm_type_name
               << ", ptr " << storage << ", i32 0, i32 " << field.index << "\n";
        if (is_owned_binding_consumed(session.state.ownership_transfers, field_owner_name)) {
            output << "  store " << field.llvm_type
                   << " zeroinitializer, ptr " << field_address << "\n";
            continue;
        }
        auto const nested_record = context.lowering.records.find(field.source_type_name);
        if (nested_record == context.lowering.records.end() ||
            !emit_moved_owned_recur_record_field_zeros(
                context,
                session,
                output,
                nested_record->second,
                field_owner_name,
                field_address
            )) {
            return false;
        }
    }
    return true;
}

auto emit_owned_recur_record_parameter_cleanups_for_names(
    EmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output,
    std::vector<std::string> const& names
) -> bool {

    for (auto const& name : names) {
        auto const source_type = session.state.source_type_names.find(name);
        if (source_type == session.state.source_type_names.end() ||
            !is_supported_owned_recur_record_parameter(source_type->second, context.lowering)) {
            return false;
        }
        auto const record = context.lowering.records.find(source_type->second);
        auto const storage = aggregate_storage_for_name(name, session.state);
        auto const symbol = owned_cleanup_symbol_available(
            source_type->second,
            context.lowering.package_name,
            context.options
        );
        if (record == context.lowering.records.end() || !storage.has_value() || !symbol.has_value()) {
            return false;
        }
        if (!emit_moved_owned_recur_record_field_zeros(
                context,
                session,
                output,
                record->second,
                name,
                *storage
            )) {
            return false;
        }
        output << "  call void @" << *symbol << "(ptr " << *storage << ")\n";
        output << "  store " << record->second.llvm_type_name
               << " zeroinitializer, ptr " << *storage << "\n";
        remove_local_dynamic_array_cleanup_plans_for_owner(name, session);
        mark_owned_binding_consumed(session.state.ownership_transfers, name);
    }
    return true;
}

auto emit_fixed_array_owned_leaf_cleanups(
    EmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output,
    std::string const& owner_name,
    std::string_view source_type_name,
    std::string_view llvm_type_name,
    std::string_view storage_name
) -> bool;

auto emit_owned_recur_fixed_array_parameter_cleanups_for_names(
    EmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output,
    std::vector<std::string> const& names
) -> bool {
    for (auto const& name : names) {
        auto const source_type = session.state.source_type_names.find(name);
        if (source_type == session.state.source_type_names.end() ||
            !is_supported_owned_recur_fixed_array_parameter(source_type->second, context.lowering)) {
            return false;
        }
        auto const element_source_type = array_element_source_type_name(source_type->second);
        auto const array_type = lowered_type_for_source_type_name(source_type->second, context.lowering);
        auto const storage = aggregate_storage_for_name(name, session.state);
        if (!element_source_type.has_value() || !array_type.has_value() || !storage.has_value()) {
            return false;
        }
        auto leaf_source_type = element_source_type;
        while (auto nested_element_source_type = array_element_source_type_name(*leaf_source_type)) {
            leaf_source_type = std::move(nested_element_source_type);
        }
        auto const recursively_lowered_leaf =
            array_element_source_type_name(*element_source_type).has_value() ||
            context.lowering.choices.contains(*leaf_source_type) ||
            maybe_payload_source_type_name(*leaf_source_type).has_value();
        if (recursively_lowered_leaf) {
            if (!emit_fixed_array_owned_leaf_cleanups(
                    context,
                    session,
                    output,
                    name,
                    source_type->second,
                    array_type->type,
                    *storage
                )) {
                return false;
            }
            remove_local_dynamic_array_cleanup_plans_for_owner(name, session);
            mark_owned_binding_consumed(session.state.ownership_transfers, name);
            continue;
        }
        auto const parsed_array_type = parse_llvm_array_type(array_type->type);
        auto const element_record = context.lowering.records.find(*element_source_type);
        auto const symbol = owned_cleanup_symbol_available(
            *element_source_type,
            context.lowering.package_name,
            context.options
        );
        if (!parsed_array_type.has_value() || element_record == context.lowering.records.end() ||
            !symbol.has_value()) {
            return false;
        }

        for (auto index = std::size_t {0}; index < parsed_array_type->length; ++index) {
            auto const element_owner_name = name + ".element" + std::to_string(index);
            auto const element_pointer = "%" + name + ".recur.cleanup.element" +
                std::to_string(index) + ".addr" +
                std::to_string(session.state.next_temporary_index++);
            output << "  " << element_pointer << " = getelementptr " << array_type->type
                   << ", ptr " << *storage << ", i64 0, i64 " << index << "\n";
            if (is_owned_binding_consumed(session.state.ownership_transfers, element_owner_name)) {
                output << "  store " << parsed_array_type->element_type
                       << " zeroinitializer, ptr " << element_pointer << "\n";
            } else if (!emit_moved_owned_recur_record_field_zeros(
                           context,
                           session,
                           output,
                           element_record->second,
                           element_owner_name,
                           element_pointer
                       )) {
                return false;
            }
            output << "  call void @" << *symbol << "(ptr " << element_pointer << ")\n";
            output << "  store " << parsed_array_type->element_type
                   << " zeroinitializer, ptr " << element_pointer << "\n";
        }
        remove_local_dynamic_array_cleanup_plans_for_owner(name, session);
        mark_owned_binding_consumed(session.state.ownership_transfers, name);
    }
    return true;
}

auto emit_fixed_array_owned_leaf_cleanups(
    EmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output,
    std::string const& owner_name,
    std::string_view source_type_name,
    std::string_view llvm_type_name,
    std::string_view storage_name
) -> bool {
    auto const element_source_type = array_element_source_type_name(source_type_name);
    auto const parsed_array_type = parse_llvm_array_type(llvm_type_name);
    if (!element_source_type.has_value() || !parsed_array_type.has_value()) {
        return false;
    }

    for (auto index = std::size_t {0}; index < parsed_array_type->length; ++index) {
        auto const element_owner_name = owner_name + ".element" + std::to_string(index);
        auto const element_pointer = "%" + owner_name + ".nested_owned_cleanup.element" +
            std::to_string(index) + ".addr" +
            std::to_string(session.state.next_temporary_index++);
        output << "  " << element_pointer << " = getelementptr " << llvm_type_name
               << ", ptr " << storage_name << ", i64 0, i64 " << index << "\n";

        if (is_owned_binding_consumed(session.state.ownership_transfers, element_owner_name)) {
            output << "  store " << parsed_array_type->element_type
                   << " zeroinitializer, ptr " << element_pointer << "\n";
            continue;
        }

        if (array_element_source_type_name(*element_source_type).has_value()) {
            if (!emit_fixed_array_owned_leaf_cleanups(
                    context,
                    session,
                    output,
                    element_owner_name,
                    *element_source_type,
                    parsed_array_type->element_type,
                    element_pointer
                )) {
                return false;
            }
            continue;
        } else if (maybe_payload_source_type_name(*element_source_type).has_value()) {
            if (!emit_maybe_dynamic_array_payload_cleanup_at_storage(
                    context,
                    session,
                    output,
                    element_owner_name,
                    *element_source_type,
                    element_pointer
                )) {
                return false;
            }
        } else {
            auto const symbol = owned_cleanup_symbol_available(
                *element_source_type,
                context.lowering.package_name,
                context.options
            );
            auto const record = context.lowering.records.find(*element_source_type);
            if (!symbol.has_value()) {
                return false;
            }
            if (record != context.lowering.records.end()) {
                if (!emit_moved_owned_recur_record_field_zeros(
                        context,
                        session,
                        output,
                        record->second,
                        element_owner_name,
                        element_pointer
                    )) {
                    return false;
                }
            } else if (!context.lowering.choices.contains(*element_source_type)) {
                return false;
            }
            output << "  call void @" << *symbol << "(ptr " << element_pointer << ")\n";
        }
        output << "  store " << parsed_array_type->element_type
               << " zeroinitializer, ptr " << element_pointer << "\n";
    }
    return true;
}

auto emit_owned_cleanup_fixed_array_local_cleanups_impl(
    EmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output,
    std::vector<std::string> const* owner_filter
) -> bool {
    auto candidates = owner_filter == nullptr
        ? std::vector<std::string> {}
        : *owner_filter;
    if (owner_filter == nullptr) {
        candidates.reserve(session.state.source_type_names.size());
        for (auto const& [name, _] : session.state.source_type_names) {
            candidates.push_back(name);
        }
        std::ranges::sort(candidates);
    }

    auto names = std::vector<std::string> {};
    names.reserve(candidates.size());
    for (auto const& name : candidates) {
        auto const source_type = session.state.source_type_names.find(name);
        if (source_type == session.state.source_type_names.end()) {
            continue;
        }
        auto const is_parameter =
            std::ranges::find(session.state.parameter_names, name) != session.state.parameter_names.end();
        if (is_parameter && !session.state.owned_recur_fixed_array_parameter_names.contains(name)) {
            continue;
        }
        if (consumed_owned_binding_or_descendant_name(session.state.ownership_transfers, name).has_value()) {
            continue;
        }
        if (owner_has_runtime_indexed_cleanup_plan(name, session.state)) {
            continue;
        }
        auto element_source_type = array_element_source_type_name(source_type->second);
        if (!element_source_type.has_value()) {
            continue;
        }
        auto leaf_element_source_type = element_source_type;
        while (leaf_element_source_type.has_value()) {
            auto nested_element_source_type = array_element_source_type_name(
                *leaf_element_source_type
            );
            if (!nested_element_source_type.has_value()) {
                break;
            }
            leaf_element_source_type = std::move(nested_element_source_type);
        }
        auto const direct_owned_choice_element =
            context.lowering.choices.contains(*element_source_type) &&
            !is_trivially_finalizable_source_type(*element_source_type, context.lowering);
        auto const direct_owned_maybe_element =
            maybe_payload_source_type_name(*element_source_type).has_value() &&
            !is_trivially_finalizable_source_type(*element_source_type, context.lowering);
        auto const nested_owned_choice_element =
            array_element_source_type_name(*element_source_type).has_value() &&
            leaf_element_source_type.has_value() &&
            context.lowering.choices.contains(*leaf_element_source_type) &&
            !is_trivially_finalizable_source_type(*leaf_element_source_type, context.lowering);
        auto const nested_owned_maybe_element =
            array_element_source_type_name(*element_source_type).has_value() &&
            leaf_element_source_type.has_value() &&
            maybe_payload_source_type_name(*leaf_element_source_type).has_value() &&
            !is_trivially_finalizable_source_type(*leaf_element_source_type, context.lowering);
        auto const record_element = leaf_element_source_type.has_value() &&
            context.lowering.records.contains(*leaf_element_source_type);
        if (!record_element && !direct_owned_choice_element && !direct_owned_maybe_element &&
            !nested_owned_choice_element && !nested_owned_maybe_element) {
            continue;
        }
        if (!direct_owned_choice_element && !direct_owned_maybe_element &&
            !nested_owned_choice_element && !nested_owned_maybe_element &&
            !source_type_has_dynamic_array_cleanup_descendant(*element_source_type, context.lowering)) {
            continue;
        }
        if (!is_parameter && !direct_owned_choice_element && !direct_owned_maybe_element &&
            !nested_owned_choice_element && !nested_owned_maybe_element &&
            !owner_has_local_dynamic_array_cleanup_plan(name, session)) {
            continue;
        }
        if (!aggregate_storage_for_name(name, session.state).has_value()) {
            continue;
        }
        names.push_back(name);
    }

    for (auto const& name : names) {
        auto const source_type = session.state.source_type_names.find(name);
        if (source_type == session.state.source_type_names.end()) {
            continue;
        }
        auto const element_source_type = array_element_source_type_name(source_type->second);
        auto const array_type = lowered_type_for_source_type_name(source_type->second, context.lowering);
        auto const storage = aggregate_storage_for_name(name, session.state);
        if (!element_source_type.has_value() || !array_type.has_value() || !storage.has_value()) {
            continue;
        }
        auto const parsed_array_type = parse_llvm_array_type(array_type->type);
        auto const symbol = owned_cleanup_symbol_available(
            *element_source_type,
            context.lowering.package_name,
            context.options
        );
        if (!parsed_array_type.has_value()) {
            continue;
        }

        auto conditional_leaf_source_type = element_source_type;
        while (conditional_leaf_source_type.has_value()) {
            auto nested_element_source_type = array_element_source_type_name(
                *conditional_leaf_source_type
            );
            if (!nested_element_source_type.has_value()) {
                break;
            }
            conditional_leaf_source_type = std::move(nested_element_source_type);
        }
        auto const nested_owned_conditional_element =
            array_element_source_type_name(*element_source_type).has_value() &&
            conditional_leaf_source_type.has_value() &&
            ((context.lowering.choices.contains(*conditional_leaf_source_type) &&
              !is_trivially_finalizable_source_type(
                  *conditional_leaf_source_type,
                  context.lowering
              )) ||
             (maybe_payload_source_type_name(*conditional_leaf_source_type).has_value() &&
              !is_trivially_finalizable_source_type(
                  *conditional_leaf_source_type,
                  context.lowering
              )));
        auto const recurrent_nested_owned_record_element =
            session.state.owned_recur_fixed_array_parameter_names.contains(name) &&
            array_element_source_type_name(*element_source_type).has_value() &&
            conditional_leaf_source_type.has_value() &&
            context.lowering.records.contains(*conditional_leaf_source_type);
        auto const direct_owned_maybe_element =
            maybe_payload_source_type_name(*element_source_type).has_value() &&
            !is_trivially_finalizable_source_type(*element_source_type, context.lowering);
        if (nested_owned_conditional_element || recurrent_nested_owned_record_element) {
            if (!emit_fixed_array_owned_leaf_cleanups(
                    context,
                    session,
                    output,
                    name,
                    source_type->second,
                    array_type->type,
                    *storage
                )) {
                return false;
            }
        } else if (direct_owned_maybe_element) {
            for (auto index = std::size_t {0}; index < parsed_array_type->length; ++index) {
                auto const element_owner_name = name + ".element" + std::to_string(index);
                auto element_pointer = "%" + name + ".owned_cleanup.element" +
                    std::to_string(index) + ".addr" +
                    std::to_string(session.state.next_temporary_index++);
                output << "  " << element_pointer << " = getelementptr " << array_type->type
                       << ", ptr " << *storage << ", i64 0, i64 " << index << "\n";
                if (!emit_maybe_dynamic_array_payload_cleanup_at_storage(
                        context,
                        session,
                        output,
                        element_owner_name,
                        *element_source_type,
                        element_pointer
                    )) {
                    return false;
                }
                output << "  store " << parsed_array_type->element_type
                       << " zeroinitializer, ptr " << element_pointer << "\n";
            }
        } else if (symbol.has_value()) {
            for (auto index = std::size_t {0}; index < parsed_array_type->length; ++index) {
                auto element_pointer = "%" + name + ".owned_cleanup.element" +
                    std::to_string(index) + ".addr" +
                    std::to_string(session.state.next_temporary_index++);
                output << "  " << element_pointer << " = getelementptr " << array_type->type
                       << ", ptr " << *storage << ", i64 0, i64 " << index << "\n";
                output << "  call void @" << *symbol << "(ptr " << element_pointer << ")\n";
                output << "  store " << parsed_array_type->element_type
                       << " zeroinitializer, ptr " << element_pointer << "\n";
            }
        } else {
            auto descendant_owner_names = std::vector<std::string> {};
            auto const descendant_prefix = name + ".";
            for (auto const& cleanup_plan : session.state.dynamic_array_local_cleanup_plans) {
                if (cleanup_plan.owner_name.starts_with(descendant_prefix)) {
                    descendant_owner_names.push_back(cleanup_plan.owner_name);
                }
            }
            if (!emit_local_dynamic_array_cleanups_for_names(
                    context,
                    session,
                    output,
                    descendant_owner_names
                )) {
                return false;
            }
        }
        remove_local_dynamic_array_cleanup_plans_for_owner(name, session);
        mark_owned_binding_consumed(session.state.ownership_transfers, name);
    }
    return true;
}

auto emit_owned_cleanup_fixed_array_local_cleanups(
    EmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output
) -> bool {
    return emit_owned_cleanup_fixed_array_local_cleanups_impl(
        context,
        session,
        output,
        nullptr
    );
}

auto emit_owned_cleanup_local_cleanups(
    EmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output
) -> bool {
    return emit_owned_cleanup_record_local_cleanups_impl(context, session, output, nullptr) &&
        emit_owned_cleanup_fixed_array_local_cleanups(context, session, output);
}

auto emit_scoped_owned_local_cleanups(
    EmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output
) -> bool {
    auto emitted_storages = std::vector<std::string> {};
    for (auto scope = session.state.local_owned_scope_baselines.rbegin();
         scope != session.state.local_owned_scope_baselines.rend();
         ++scope) {
        auto scoped_names = std::vector<std::string> {};
        for (auto index = session.state.active_owned_locals.size();
             index > *scope;
             --index) {
            auto const& local = session.state.active_owned_locals[index - 1];
            if (std::ranges::find(emitted_storages, local.storage) == emitted_storages.end()) {
                scoped_names.push_back(local.owner_name);
                emitted_storages.push_back(local.storage);
            }
        }
        if (!emit_owned_local_cleanups_for_names(
                context, session, output, scoped_names
            )) {
            return false;
        }
    }

    return true;
}

auto emit_remaining_owned_local_cleanups(
    EmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output
) -> bool {
    auto remaining_names = std::vector<std::string> {};
    for (auto local = session.state.active_owned_locals.rbegin();
         local != session.state.active_owned_locals.rend();
         ++local) {
        remaining_names.push_back(local->owner_name);
    }
    return emit_owned_local_cleanups_for_names(
        context,
        session,
        output,
        remaining_names
    );
}

auto emit_function_return_cleanup(
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> bool {
    if (!emit_abandoned_concurrency_handle_cleanup(context, session, diagnostics, output)) {
        return false;
    }
    if (!emit_deferred_cleanup_to_depth(
        0,
        context,
        session,
        diagnostics,
        output,
        lower_unit_deferred_cleanup_block
    )) {
        return false;
    }
    if (!emit_scoped_owned_local_cleanups(context, session, output)) {
        return false;
    }
    remove_runtime_indexed_owner_local_dynamic_array_cleanup_plans(session);
    auto emitted_storages = std::vector<std::string> {};
    for (auto scope = session.state.local_dynamic_array_cleanup_scope_baseline_storages.rbegin();
         scope != session.state.local_dynamic_array_cleanup_scope_baseline_storages.rend();
         ++scope) {
        auto scoped_storages = std::vector<std::string> {};
        for (auto const& cleanup_plan : session.state.dynamic_array_local_cleanup_plans) {
            auto const source_type = session.state.source_type_names.find(cleanup_plan.owner_name);
            auto const direct_local = source_type != session.state.source_type_names.end() &&
                source_type->second == cleanup_plan.source_type_name;
            if (direct_local &&
                std::ranges::find(*scope, cleanup_plan.descriptor_storage_name) == scope->end() &&
                std::ranges::find(emitted_storages, cleanup_plan.descriptor_storage_name) ==
                    emitted_storages.end()) {
                scoped_storages.push_back(cleanup_plan.descriptor_storage_name);
            }
        }
        if (!emit_local_dynamic_array_cleanups_for_storages(
                context,
                session,
                output,
                scoped_storages
            )) {
            return false;
        }
        emitted_storages.insert(
            emitted_storages.end(),
            scoped_storages.begin(),
            scoped_storages.end()
        );
    }
    if (!emit_remaining_owned_local_cleanups(context, session, output)) {
        return false;
    }
    if (!emit_owned_cleanup_local_cleanups(context, session, output)) {
        return false;
    }
    auto remaining_storages = std::vector<std::string> {};
    for (auto const& cleanup_plan : session.state.dynamic_array_local_cleanup_plans) {
        if (std::ranges::find(emitted_storages, cleanup_plan.descriptor_storage_name) ==
            emitted_storages.end()) {
            remaining_storages.push_back(cleanup_plan.descriptor_storage_name);
        }
    }
    if (!emit_local_dynamic_array_cleanups_for_storages(
            context,
            session,
            output,
            remaining_storages
        )) {
        return false;
    }
    if (!emit_choice_dynamic_array_payload_cleanups(context, session, output)) {
        return false;
    }
    if (!emit_maybe_dynamic_array_payload_cleanups(context, session, output)) {
        return false;
    }
    return emit_bound_dynamic_array_parameter_cleanups(context, session, output);
}

auto emit_tail_call_after_function_return_cleanup(
    std::size_t line,
    std::ostringstream const& tail_call_output,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> bool {
    auto const tail_call_ir = tail_call_output.str();
    auto tail_call_marker = tail_call_ir.rfind(" = musttail call ");
    if (tail_call_marker == std::string::npos) {
        tail_call_marker = tail_call_ir.rfind("  musttail call void ");
    }
    if (tail_call_marker == std::string::npos) {
        diagnostics.error(line, "guaranteed tail call lowering did not emit a musttail instruction");
        return false;
    }

    auto const preceding_newline = tail_call_ir.rfind('\n', tail_call_marker);
    auto const tail_call_start = preceding_newline == std::string::npos ? 0 : preceding_newline + 1;
    auto const tail_call_end = tail_call_ir.find('\n', tail_call_marker);
    if (tail_call_end == std::string::npos || tail_call_end + 1 != tail_call_ir.size()) {
        diagnostics.error(line, "guaranteed tail call lowering requires one final musttail instruction");
        return false;
    }

    output << tail_call_ir.substr(0, tail_call_start);
    if (!emit_function_return_cleanup(context, session, diagnostics, output)) {
        return false;
    }
    output << tail_call_ir.substr(tail_call_start);
    return true;
}

void emit_lowered_function_return(
    LoweredExpression const& lowered,
    bool guaranteed_tail_call,
    FunctionLoweringSession const& session,
    std::ostringstream& output
) {
    if (!session.indirect_return_storage_name.empty()) {
        output << "  store " << lowered.type << " " << lowered.value
               << ", ptr " << session.indirect_return_storage_name << "\n";
        output << "  ret void\n";
        return;
    }
    auto const* signature = session.enclosing_signature;
    if (signature != nullptr && signature->returns_via_sret) {
        if (!guaranteed_tail_call) {
            output << "  store " << lowered.type << " " << lowered.value
                   << ", ptr %__orison_return\n";
        }
        output << "  ret void\n";
        return;
    }
    if (lowered.type == "void") {
        output << "  ret void\n";
        return;
    }
    output << "  ret " << lowered.type << " " << lowered.value << "\n";
}

auto matching_dynamic_array_descriptor_summary_binding(
    semantics::SemanticAnalysisResult const* semantic_result,
    std::string_view owner_name,
    std::string_view source_type_name,
    semantics::DynamicArrayDescriptorBindingKind binding_kind
) -> semantics::SemanticDynamicArrayDescriptorSummary const*;

void release_returned_dynamic_array_local_cleanup(
    syntax::ExpressionSyntax const& expression,
    std::optional<std::string_view> return_source_type_name,
    semantics::SemanticAnalysisResult const* semantic_result,
    LoweringContext const& context,
    LlvmIrEmissionOptions const& options,
    FunctionLoweringState& state
) {
    release_moved_owned_cleanup_expression(expression, context, state);

    if (!return_source_type_name.has_value() ||
        dynamic_array_element_source_type_name(*return_source_type_name) == std::nullopt ||
        expression.kind != syntax::ExpressionKind::name) {
        return;
    }

    auto source_type = state.source_type_names.find(expression.text);
    if (source_type == state.source_type_names.end() || source_type->second != *return_source_type_name) {
        return;
    }

    if (std::ranges::find(state.parameter_names, expression.text) != state.parameter_names.end()) {
        auto const storage = aggregate_storage_for_name(expression.text, state);
        auto const parameter_descriptor = matching_dynamic_array_descriptor_summary_binding(
            semantic_result,
            expression.text,
            *return_source_type_name,
            semantics::DynamicArrayDescriptorBindingKind::parameter_binding
        );
        auto const* parameter_lifetime_plan = storage.has_value()
            ? matching_bound_dynamic_array_parameter_lifetime_plan(
                  options.dynamic_array_descriptor_lifetime_plans,
                  expression.text,
                  *return_source_type_name,
                  *storage
              )
            : nullptr;
        if (parameter_descriptor != nullptr || parameter_lifetime_plan != nullptr) {
            mark_owned_binding_consumed(state.ownership_transfers, expression.text);
        }
        return;
    }

    auto const descriptor = matching_dynamic_array_descriptor_summary_binding(
        semantic_result,
        expression.text,
        *return_source_type_name,
        semantics::DynamicArrayDescriptorBindingKind::returned_binding
    );
    if (descriptor == nullptr) {
        return;
    }

    for (auto cleanup_plan = state.dynamic_array_local_cleanup_plans.begin();
         cleanup_plan != state.dynamic_array_local_cleanup_plans.end();
        ++cleanup_plan) {
        if (!options.dynamic_array_descriptor_lifetime_plans.empty()) {
            if (matching_returned_dynamic_array_descriptor_lifetime_plan(
                    options.dynamic_array_descriptor_lifetime_plans,
                    descriptor->owner_name,
                    *cleanup_plan
                ) != nullptr) {
                state.dynamic_array_local_cleanup_plans.erase(cleanup_plan);
                return;
            }
            continue;
        }

        auto lifetime_plan = plan_dynamic_array_returned_descriptor_lifetime(
            descriptor->owner_name,
            descriptor->source_type_name,
            *cleanup_plan
        );
        if (lifetime_plan.has_value() && lifetime_plan->caller_owns_returned_cleanup) {
            state.dynamic_array_local_cleanup_plans.erase(cleanup_plan);
            return;
        }
    }
}

void release_returned_choice_dynamic_array_payload_cleanup(
    syntax::ExpressionSyntax const& expression,
    std::optional<std::string_view> return_source_type_name,
    LoweringContext const& context,
    FunctionLoweringState& state
) {
    if (!return_source_type_name.has_value()) {
        return;
    }

    auto choice = context.choices.find(std::string {*return_source_type_name});
    if (choice == context.choices.end()) {
        return;
    }

    if (expression.kind == syntax::ExpressionKind::name) {
        auto source_type = state.source_type_names.find(expression.text);
        if (source_type != state.source_type_names.end() &&
            source_type->second == *return_source_type_name) {
            mark_owned_binding_consumed(state.ownership_transfers, expression.text);
        }
        return;
    }

    if (expression.kind != syntax::ExpressionKind::call ||
        expression.left == nullptr ||
        expression.left->kind != syntax::ExpressionKind::name) {
        return;
    }

    auto const& variant_name = expression.left->text;
    for (auto const& variant : choice->second.variants) {
        if (variant.name != variant_name || variant.payloads.size() != expression.arguments.size()) {
            continue;
        }
        for (auto index = std::size_t {0}; index < variant.payloads.size(); ++index) {
            auto const& argument = expression.arguments[index];
            auto const& payload = variant.payloads[index];
            if (argument.kind != syntax::ExpressionKind::name ||
                dynamic_array_element_source_type_name(payload.source_type_name) == std::nullopt) {
                continue;
            }
            auto source_type = state.source_type_names.find(argument.text);
            if (source_type != state.source_type_names.end() &&
                source_type->second == payload.source_type_name) {
                mark_owned_binding_consumed(state.ownership_transfers, argument.text);
            }
        }
        return;
    }
}

auto infer_unit_expression_type(
    syntax::ExpressionSyntax const& expression,
    EmissionContext const& context,
    FunctionLoweringState const& state
) -> std::optional<LoweredType> {
    auto inferred = infer_expression_type(expression, context, state);
    if (inferred.has_value()) {
        return inferred;
    }
    if (expression.kind == syntax::ExpressionKind::integer_literal) {
        return LoweredType {
            .type = "i64",
            .signedness = IntegerSignedness::signed_integer,
        };
    }
    if (expression.kind == syntax::ExpressionKind::boolean_literal) {
        return LoweredType {
            .type = "i1",
            .signedness = IntegerSignedness::not_integer,
        };
    }
    if (expression.kind == syntax::ExpressionKind::string_literal) {
        return LoweredType {
            .type = "ptr",
            .signedness = IntegerSignedness::not_integer,
        };
    }
    return std::nullopt;
}

auto is_receiver_self_source_type(std::string_view type_name) -> bool {
    return type_name == "This" || type_name == "shared.This" || type_name == "exclusive.This";
}

auto is_exclusive_receiver_parameter(
    syntax::FunctionSyntax const& function,
    syntax::ParameterSyntax const& parameter
) -> bool {
    return parameter.name == "this" &&
        (parameter.type.name == "exclusive.This" || function.has_exclusive_receiver_parameter);
}

auto is_pointer_backed_receiver_parameter(
    syntax::FunctionSyntax const& function,
    syntax::ParameterSyntax const& parameter,
    std::string_view llvm_type
) -> bool {
    return llvm_type == "ptr" && parameter.name == "this" &&
        (is_receiver_self_source_type(parameter.type.name) ||
         function.has_exclusive_receiver_parameter ||
         function.has_shared_receiver_parameter);
}

auto owned_aggregate_projection_return_diagnostic(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    LoweringEmissionContext const& emission_context,
    FunctionLoweringState& state
) -> std::string {
    auto plan = describe_named_aggregate_projection_access(
        expression,
        context,
        state,
        AggregateProjectionAccessIntent::value_read
    );
    if (plan.status == AggregateProjectionAccessStatus::requires_explicit_boundary) {
        plan = describe_named_aggregate_projection_access(
            expression,
            context,
            state,
            AggregateProjectionAccessIntent::explicit_transfer
        );
    }
    if (emission_context.options.collect_aggregate_projection_access_metadata &&
        plan.status != AggregateProjectionAccessStatus::not_named_aggregate_path) {
        state.aggregate_projection_access_plans.push_back(plan);
    }
    return aggregate_projection_access_diagnostic(plan);
}

auto dynamic_array_parameter_element_cleanup_proven(
    std::string_view parameter_name,
    std::string_view source_type_name,
    std::string_view package_name,
    LlvmIrEmissionOptions const& options
) -> bool {
    if (parameter_name == "this") {
        return true;
    }

    auto sequence = dynamic_sequence_source_type(source_type_name);
    if (!sequence.has_value() ||
        sequence->kind != DynamicSequenceKind::dynamic_array ||
        is_scalar_or_nonowning_source_type(sequence->element_source_type_name)) {
        return true;
    }
    if (options.fixture_enable_dynamic_array_parameter_descriptors) {
        return true;
    }

    auto const expected_owner_name = std::string {parameter_name} + ".element";
    auto const expected_symbol_name = semantics::owned_cleanup_abi_symbol_name(
        package_name,
        sequence->element_source_type_name
    );
    auto const fixture_symbol_name =
        semantics::owned_cleanup_abi_symbol_name(sequence->element_source_type_name);
    if (std::ranges::find(options.owned_cleanup_definition_symbols, expected_symbol_name) !=
        options.owned_cleanup_definition_symbols.end()) {
        return true;
    }
    return std::ranges::any_of(options.semantic_owned_cleanup_lowering_authorizations, [&](auto const& authorization) {
        return authorization.authorized &&
            authorization.site.owner_name == expected_owner_name &&
            authorization.site.source_type_name == sequence->element_source_type_name &&
            (authorization.site.abi_symbol_name == expected_symbol_name ||
             authorization.site.abi_symbol_name == fixture_symbol_name);
    });
}

auto specialization_part_for_source_type(std::string source_type_name) -> std::string {
    for (auto& character : source_type_name) {
        if (!std::isalnum(static_cast<unsigned char>(character))) {
            character = '_';
        }
    }
    return source_type_name;
}

auto concrete_source_type_for_specialization_suffix(
    std::string_view symbol_name,
    LoweringContext const& context
) -> std::optional<std::string> {
    auto const delimiter = symbol_name.rfind("__");
    if (delimiter == std::string_view::npos) {
        return std::nullopt;
    }

    auto const suffix = symbol_name.substr(delimiter + 2);
    for (auto const source_type_name : {
             std::string_view {"Bool"},
             std::string_view {"UInt8"},
             std::string_view {"UInt16"},
             std::string_view {"UInt32"},
             std::string_view {"UInt64"},
             std::string_view {"Int8"},
             std::string_view {"Int16"},
             std::string_view {"Int32"},
             std::string_view {"Int64"},
             std::string_view {"IntSize"},
         }) {
        if (specialization_part_for_source_type(std::string {source_type_name}) == suffix) {
            return std::string {source_type_name};
        }
    }

    for (auto const& [source_type_name, layout] : context.records) {
        (void)layout;
        if (specialization_part_for_source_type(source_type_name) == suffix) {
            return source_type_name;
        }
    }
    for (auto const& [source_type_name, layout] : context.choices) {
        (void)layout;
        if (specialization_part_for_source_type(source_type_name) == suffix) {
            return source_type_name;
        }
    }
    return std::nullopt;
}

auto concrete_dynamic_array_parameter_source_type(
    std::string source_type_name,
    LoweredFunctionSignature const& signature,
    LoweringContext const& context
) -> std::string {
    auto sequence = dynamic_sequence_source_type(source_type_name);
    if (!sequence.has_value() ||
        sequence->kind != DynamicSequenceKind::dynamic_array ||
        llvm_type_for_source_type_name(sequence->element_source_type_name, context).has_value()) {
        return source_type_name;
    }

    auto concrete_element_source_type =
        concrete_source_type_for_specialization_suffix(signature.symbol_name, context);
    if (!concrete_element_source_type.has_value()) {
        return source_type_name;
    }
    return "DynamicArray<" + *concrete_element_source_type + ">";
}

auto matching_dynamic_array_descriptor_summary_binding(
    semantics::SemanticAnalysisResult const* semantic_result,
    std::string_view owner_name,
    std::string_view source_type_name,
    semantics::DynamicArrayDescriptorBindingKind binding_kind
) -> semantics::SemanticDynamicArrayDescriptorSummary const* {
    if (semantic_result == nullptr) {
        return nullptr;
    }

    auto const match = std::ranges::find_if(
        semantic_result->semantic_module.dynamic_array_descriptors,
        [&](semantics::SemanticDynamicArrayDescriptorSummary const& descriptor) {
            return descriptor.owner_name == owner_name &&
                dynamic_array_descriptor_lifetime_source_type_matches(descriptor.source_type_name, source_type_name) &&
                descriptor.binding_kind == binding_kind;
        }
    );
    if (match == semantic_result->semantic_module.dynamic_array_descriptors.end()) {
        return nullptr;
    }
    return std::addressof(*match);
}

void seed_bound_dynamic_array_parameter_cleanup_owner(
    std::string_view parameter_name,
    std::string_view source_type_name,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session
) {
    if (parameter_name == "this") {
        return;
    }

    auto sequence = dynamic_sequence_source_type(source_type_name);
    if (!sequence.has_value() ||
        sequence->kind != DynamicSequenceKind::dynamic_array) {
        return;
    }

    auto storage = aggregate_storage_for_name(parameter_name, session.state);
    if (!storage.has_value()) {
        return;
    }

    auto lifetime_plan = std::optional<DynamicArrayBoundParameterLifetimePlan> {};
    if (!context.options.dynamic_array_descriptor_lifetime_plans.empty()) {
        if (matching_bound_dynamic_array_parameter_lifetime_plan(
                context.options.dynamic_array_descriptor_lifetime_plans,
                parameter_name,
                source_type_name,
                *storage
            ) == nullptr) {
            return;
        }
        lifetime_plan = plan_dynamic_array_bound_parameter_lifetime(
            parameter_name,
            source_type_name,
            *storage,
            dynamic_array_parameter_element_cleanup_proven(
                parameter_name,
                source_type_name,
                context.lowering.package_name,
                context.options
            ),
            context.lowering
        );
    } else if (auto const descriptor = matching_dynamic_array_descriptor_summary_binding(
                   session.semantics,
                   parameter_name,
                   source_type_name,
                   semantics::DynamicArrayDescriptorBindingKind::parameter_binding
               );
        descriptor != nullptr) {
        lifetime_plan = plan_dynamic_array_bound_parameter_lifetime(
            parameter_name,
            source_type_name,
            *storage,
            dynamic_array_parameter_element_cleanup_proven(
                parameter_name,
                source_type_name,
                context.lowering.package_name,
                context.options
            ),
            context.lowering
        );
    } else if (dynamic_array_parameter_element_cleanup_proven(
                   parameter_name,
                   source_type_name,
                   context.lowering.package_name,
                   context.options
               )) {
        lifetime_plan = plan_dynamic_array_bound_parameter_lifetime(
            parameter_name,
            source_type_name,
            *storage,
            true,
            context.lowering
        );
    }
    if (!lifetime_plan.has_value()) {
        return;
    }

    session.state.dynamic_array_iterable_cleanup_owner_plans.push_back(
        std::move(lifetime_plan->descriptor_cleanup)
    );
}

auto unsupported_dynamic_array_parameter_diagnostic(
    syntax::ParameterSyntax const& parameter
) -> std::optional<std::string> {
    auto source_type_name = render_source_type_name(parameter.type);
    auto sequence = dynamic_sequence_source_type(source_type_name);
    if (!sequence.has_value() ||
        sequence->kind != DynamicSequenceKind::dynamic_array ||
        is_scalar_or_nonowning_source_type(sequence->element_source_type_name)) {
        return std::nullopt;
    }

    return "lowering DynamicArray parameter '" + parameter.name + "' with owned element type " +
        sequence->element_source_type_name + " requires ownership/drop proof before production lowering";
}

auto dynamic_array_owned_parameter_has_owned_cleanup_proof(
    syntax::ParameterSyntax const& parameter,
    std::string_view package_name,
    LlvmIrEmissionOptions const& options
) -> bool {
    return dynamic_array_parameter_element_cleanup_proven(
        parameter.name,
        render_source_type_name(parameter.type),
        package_name,
        options
    );
}

auto infer_unit_binding_type(
    syntax::StatementSyntax const& statement,
    EmissionContext const& context,
    FunctionLoweringState const& state,
    semantics::SemanticAnalysisResult const* semantics
) -> std::optional<LoweredType> {
    if (!statement.annotated_type.name.empty()) {
        return lowered_type_for_source_type_name(
            render_source_type_name(statement.annotated_type),
            context.lowering
        );
    }

    auto inferred_type = semantic_concurrency_result_type(statement.expression, context, semantics);
    if (!inferred_type.has_value()) {
        inferred_type = infer_unit_expression_type(statement.expression, context, state);
    }
    if (!inferred_type.has_value() || inferred_type->type.empty()) {
        return std::nullopt;
    }
    if (inferred_type->type == "void" &&
        statement.expression.kind != syntax::ExpressionKind::task &&
        statement.expression.kind != syntax::ExpressionKind::thread) {
        return std::nullopt;
    }
    return inferred_type;
}

auto lower_unit_statement_block(
    std::span<syntax::StatementSyntax const*> statements,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow {
    return lower_nonvalue_statement_block(
        statements,
        "lowering does not yet support statements after a terminating Unit statement",
        context,
        session,
        diagnostics,
        output,
        lower_unit_deferred_cleanup_block,
        [&](syntax::StatementSyntax const& statement, bool is_last_statement) {
            return lower_unit_statement(statement, is_last_statement, context, session, diagnostics, output);
        }
    );
}

auto lower_unit_statement_block(
    std::vector<syntax::StatementSyntax> const& statements,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow {
    auto statement_pointers = statement_pointers_for(statements);
    return lower_unit_statement_block(statement_pointers, context, session, diagnostics, output);
}

auto lower_unit_statement_block(
    std::vector<syntax::StatementSyntax const*> const& statements,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow {
    return lower_nonvalue_statement_block(
        statement_pointer_span(statements),
        "lowering does not yet support statements after a terminating Unit statement",
        context,
        session,
        diagnostics,
        output,
        lower_unit_deferred_cleanup_block,
        [&](syntax::StatementSyntax const& statement, bool is_last_statement) {
            return lower_unit_statement(statement, is_last_statement, context, session, diagnostics, output);
        }
    );
}

auto lower_unit_statement_block(
    std::vector<std::unique_ptr<syntax::StatementSyntax>> const& statements,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow {
    auto statement_pointers = statement_pointers_for(statements);
    return lower_unit_statement_block(statement_pointers, context, session, diagnostics, output);
}

auto lower_unit_if_statement(
    syntax::StatementSyntax const& statement,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow {
    return lower_nonvalue_if_statement(
        statement,
        context,
        session,
        diagnostics,
        output,
        "lowering does not yet support this Unit if condition",
        true,
        [&]() {
            return lower_unit_statement_block(statement.nested_statements, context, session, diagnostics, output);
        },
        [&]() {
            return lower_unit_statement_block(
                statement.alternate_statements,
                context,
                session,
                diagnostics,
                output
            );
        }
    );
}

auto lower_unit_switch_statement(
    syntax::StatementSyntax const& statement,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow {
    if (auto detail = generic_specialization_source_ambiguity_detail(
            statement.expression,
            context.lowering,
            session.state
        )) {
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering does not yet support this Unit switch subject",
                ExpressionLoweringFailure {
                    .reason = ExpressionLoweringFailureReason::ambiguous_generic_specialization,
                    .detail = *detail,
                }
            )
        );
        return StatementFlow::failed;
    }

    auto subject_type = infer_unit_expression_type(statement.expression, context, session.state);
    if (!subject_type.has_value()) {
        diagnostics.error(statement.line, "lowering does not yet support this Unit switch subject");
        return StatementFlow::failed;
    }

    return lower_nonvalue_switch_statement(
        statement,
        *subject_type,
        context,
        session,
        diagnostics,
        output,
        "lowering does not yet support this Unit switch subject",
        "lowering does not yet support this Unit switch statement",
        [&](LoweredSwitchCasePlan const& planned_case) {
            return lower_unit_statement_block(
                planned_case.syntax->statements,
                context,
                session,
                diagnostics,
                output
            );
        }
    );
}

auto lower_function_repeat_statement(
    syntax::StatementSyntax const& statement,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow {
    if (session.enclosing_signature == nullptr) {
        diagnostics.error(statement.line, "repeat return lowering requires an enclosing function signature");
        return StatementFlow::failed;
    }

    auto const& signature = *session.enclosing_signature;
    auto source_return_type_name = signature.source_return_type_name.empty()
        ? std::optional<std::string_view> {}
        : std::optional<std::string_view> {signature.source_return_type_name};
    auto body_statements = statement_pointers_for(statement.nested_statements);
    return lower_repeat_statement(
        statement,
        context,
        session,
        diagnostics,
        output,
        [&]() {
            return lower_guard_statement_block(
                body_statements,
                signature.return_type,
                signature.return_signedness,
                source_return_type_name,
                context,
                session,
                diagnostics,
                output
            );
        }
    );
}

auto lower_function_for_statement(
    syntax::StatementSyntax const& statement,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow {
    if (session.enclosing_signature == nullptr) {
        diagnostics.error(statement.line, "for return lowering requires an enclosing function signature");
        return StatementFlow::failed;
    }

    auto const& signature = *session.enclosing_signature;
    auto source_return_type_name = signature.source_return_type_name.empty()
        ? std::optional<std::string_view> {}
        : std::optional<std::string_view> {signature.source_return_type_name};
    auto body_statements = statement_pointers_for(statement.nested_statements);
    auto lower_body = [&]() {
        return lower_guard_statement_block(
            body_statements,
            signature.return_type,
            signature.return_signedness,
            source_return_type_name,
            context,
            session,
            diagnostics,
            output
        );
    };

    if (auto detail = generic_specialization_source_ambiguity_detail(
            statement.expression,
            context.lowering,
            session.state
        )) {
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering does not yet support this for iterable",
                ExpressionLoweringFailure {
                    .reason = ExpressionLoweringFailureReason::ambiguous_generic_specialization,
                    .detail = *detail,
                }
            )
        );
        return StatementFlow::failed;
    }

    if (statement.expression.kind != syntax::ExpressionKind::array_literal) {
        auto source_type_name =
            source_type_name_for_expression(statement.expression, context.lowering, session.state);
        auto dynamic_sequence = source_type_name.has_value()
            ? dynamic_sequence_source_type(*source_type_name)
            : std::nullopt;
        if (dynamic_sequence.has_value() &&
            (dynamic_sequence_for_lowering_enabled(*dynamic_sequence, context.options) ||
             dynamic_sequence->kind == DynamicSequenceKind::dynamic_array)) {
            return lower_sequence_for_statement(
                statement,
                context,
                session,
                diagnostics,
                output,
                lower_body
            );
        }
        return lower_fixed_array_for_statement(
            statement,
            context,
            session,
            diagnostics,
            output,
            lower_body
        );
    }

    return lower_array_literal_for_statement(
        statement,
        context,
        session,
        diagnostics,
        output,
        infer_unit_expression_type,
        lower_body
    );
}

auto lower_function_unsafe_statement(
    syntax::StatementSyntax const& statement,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow {
    if (session.enclosing_signature == nullptr) {
        diagnostics.error(statement.line, "unsafe return lowering requires an enclosing function signature");
        return StatementFlow::failed;
    }

    auto const& signature = *session.enclosing_signature;
    auto source_return_type_name = signature.source_return_type_name.empty()
        ? std::optional<std::string_view> {}
        : std::optional<std::string_view> {signature.source_return_type_name};
    auto body_statements = statement_pointers_for(statement.nested_statements);
    return lower_unsafe_block(session, [&]() {
        return lower_guard_statement_block(
            body_statements,
            signature.return_type,
            signature.return_signedness,
            source_return_type_name,
            context,
            session,
            diagnostics,
            output
        );
    });
}

auto lower_guard_return_statement(
    syntax::StatementSyntax const& statement,
    std::string_view return_llvm_type,
    IntegerSignedness return_signedness,
    std::optional<std::string_view> return_source_type_name,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow {
    if (return_llvm_type == "void") {
        if (!is_empty_expression(statement.expression) && !is_explicit_unit_expression(statement.expression)) {
            diagnostics.error(statement.line, "Unit guard failure return expression must be unit");
            return StatementFlow::failed;
        }
        if (!emit_function_return_cleanup(context, session, diagnostics, output)) {
            return StatementFlow::failed;
        }
        output << "  ret void\n";
        return StatementFlow::returns_from_function;
    }

    if (is_empty_expression(statement.expression)) {
        diagnostics.error(statement.line, "lowering does not yet support bare return statements in non-Unit guard failure blocks");
        return StatementFlow::failed;
    }

    auto tail_call_output = std::ostringstream {};
    auto& expression_output = statement.expression.is_tail_call ? tail_call_output : output;
    auto lowered = lower_expression(
        statement.expression,
        return_llvm_type,
        return_signedness,
        context,
        session,
        expression_output,
        return_source_type_name
    );
    if (!lowered.has_value()) {
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering does not yet support this guard failure return",
                session.failures.expression
            )
        );
        return StatementFlow::failed;
    }

    release_returned_dynamic_array_local_cleanup(
        statement.expression,
        return_source_type_name,
        session.semantics,
        context.lowering,
        context.options,
        session.state
    );
    release_returned_choice_dynamic_array_payload_cleanup(
        statement.expression,
        return_source_type_name,
        context.lowering,
        session.state
    );
    if (statement.expression.is_tail_call) {
        if (!emit_tail_call_after_function_return_cleanup(
                statement.line,
                tail_call_output,
                context,
                session,
                diagnostics,
                output
            )) {
            return StatementFlow::failed;
        }
    } else if (!emit_function_return_cleanup(context, session, diagnostics, output)) {
        return StatementFlow::failed;
    }
    emit_lowered_function_return(*lowered, statement.expression.is_tail_call, session, output);
    return StatementFlow::returns_from_function;
}

auto lower_guard_statement_block(
    std::span<syntax::StatementSyntax const*> statements,
    std::string_view return_llvm_type,
    IntegerSignedness return_signedness,
    std::optional<std::string_view> return_source_type_name,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow {
    return lower_nonvalue_statement_block(
        statements,
        "lowering does not yet support statements after a terminating guard failure statement",
        context,
        session,
        diagnostics,
        output,
        lower_unit_deferred_cleanup_block,
        [&](syntax::StatementSyntax const& statement, bool is_last_statement) {
            if (statement.kind == syntax::StatementKind::return_statement) {
                return lower_guard_return_statement(
                    statement,
                    return_llvm_type,
                    return_signedness,
                    return_source_type_name,
                    context,
                    session,
                    diagnostics,
                    output
                );
            }
            if (statement.kind == syntax::StatementKind::if_statement) {
                return lower_nonvoid_if_statement(
                    statement,
                    return_llvm_type,
                    return_signedness,
                    return_source_type_name,
                    context,
                    session,
                    diagnostics,
                    output
                );
            }
            if (statement.kind == syntax::StatementKind::switch_statement) {
                return lower_nonvoid_switch_statement(
                    statement,
                    return_llvm_type,
                    return_signedness,
                    return_source_type_name,
                    context,
                    session,
                    diagnostics,
                    output
                );
            }
            if (statement.kind == syntax::StatementKind::guard_statement) {
                return lower_guard_statement(
                    statement,
                    return_llvm_type,
                    return_signedness,
                    return_source_type_name,
                    context,
                    session,
                    diagnostics,
                    output
                );
            }
            return lower_unit_statement(statement, is_last_statement, context, session, diagnostics, output);
        }
    );
}

auto lower_guard_statement_block(
    std::vector<syntax::StatementSyntax> const& statements,
    std::string_view return_llvm_type,
    IntegerSignedness return_signedness,
    std::optional<std::string_view> return_source_type_name,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow {
    auto statement_pointers = statement_pointers_for(statements);
    return lower_guard_statement_block(
        statement_pointers,
        return_llvm_type,
        return_signedness,
        return_source_type_name,
        context,
        session,
        diagnostics,
        output
    );
}

auto lower_guard_statement_block(
    std::vector<std::unique_ptr<syntax::StatementSyntax>> const& statements,
    std::string_view return_llvm_type,
    IntegerSignedness return_signedness,
    std::optional<std::string_view> return_source_type_name,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow {
    auto statement_pointers = statement_pointers_for(statements);
    return lower_guard_statement_block(
        statement_pointers,
        return_llvm_type,
        return_signedness,
        return_source_type_name,
        context,
        session,
        diagnostics,
        output
    );
}

auto lower_guard_statement(
    syntax::StatementSyntax const& statement,
    std::string_view return_llvm_type,
    IntegerSignedness return_signedness,
    std::optional<std::string_view> return_source_type_name,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow {
    return lower_nonvalue_guard_statement(
        statement,
        context,
        session,
        diagnostics,
        output,
        "lowering does not yet support this guard condition",
        [&]() {
            return lower_guard_statement_block(
                statement.nested_statements,
                return_llvm_type,
                return_signedness,
                return_source_type_name,
                context,
                session,
                diagnostics,
                output
            );
        }
    );
}

auto lower_nonvoid_if_statement(
    syntax::StatementSyntax const& statement,
    std::string_view return_llvm_type,
    IntegerSignedness return_signedness,
    std::optional<std::string_view> return_source_type_name,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow {
    return lower_nonvalue_if_statement(
        statement,
        context,
        session,
        diagnostics,
        output,
        "lowering does not yet support this non-void if condition",
        true,
        [&]() {
            return lower_guard_statement_block(
                statement.nested_statements,
                return_llvm_type,
                return_signedness,
                return_source_type_name,
                context,
                session,
                diagnostics,
                output
            );
        },
        [&]() {
            return lower_guard_statement_block(
                statement.alternate_statements,
                return_llvm_type,
                return_signedness,
                return_source_type_name,
                context,
                session,
                diagnostics,
                output
            );
        }
    );
}

auto lower_nonvoid_switch_statement(
    syntax::StatementSyntax const& statement,
    std::string_view return_llvm_type,
    IntegerSignedness return_signedness,
    std::optional<std::string_view> return_source_type_name,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow {
    if (auto detail = generic_specialization_source_ambiguity_detail(
            statement.expression,
            context.lowering,
            session.state
        )) {
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering does not yet support this non-void switch subject",
                ExpressionLoweringFailure {
                    .reason = ExpressionLoweringFailureReason::ambiguous_generic_specialization,
                    .detail = *detail,
                }
            )
        );
        return StatementFlow::failed;
    }

    auto subject_type = infer_unit_expression_type(statement.expression, context, session.state);
    if (!subject_type.has_value()) {
        diagnostics.error(statement.line, "lowering does not yet support this non-void switch subject");
        return StatementFlow::failed;
    }

    return lower_nonvalue_switch_statement(
        statement,
        *subject_type,
        context,
        session,
        diagnostics,
        output,
        "lowering does not yet support this non-void switch subject",
        "lowering does not yet support this non-void switch statement",
        [&](LoweredSwitchCasePlan const& planned_case) {
            return lower_guard_statement_block(
                planned_case.syntax->statements,
                return_llvm_type,
                return_signedness,
                return_source_type_name,
                context,
                session,
                diagnostics,
                output
            );
        }
    );
}

auto lower_unit_statement(
    syntax::StatementSyntax const& statement,
    bool is_last_statement,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow {
    auto common_flow = lower_common_nonvalue_statement(
        statement,
        context,
        session,
        diagnostics,
        output,
        lower_unit_deferred_cleanup_block,
        [&](syntax::StatementSyntax const& binding_statement,
            EmissionContext const& binding_context,
            FunctionLoweringState const& binding_state) {
            return infer_unit_binding_type(
                binding_statement,
                binding_context,
                binding_state,
                session.semantics
            );
        },
        "lowering does not yet support this Unit let binding",
        "lowering does not yet support this Unit var binding",
        [&](syntax::StatementSyntax const& nested_statement) {
            return lower_function_repeat_statement(nested_statement, context, session, diagnostics, output);
        },
        [&](syntax::StatementSyntax const& nested_statement) {
            return lower_function_for_statement(nested_statement, context, session, diagnostics, output);
        },
        [&](syntax::StatementSyntax const& nested_statement) {
            return lower_function_unsafe_statement(nested_statement, context, session, diagnostics, output);
        }
    );
    if (common_flow.has_value()) {
        return *common_flow;
    }
    if (statement.kind == syntax::StatementKind::return_statement) {
        if (!is_empty_expression(statement.expression) && !is_explicit_unit_expression(statement.expression)) {
            diagnostics.error(statement.line, "Unit return expression must be unit");
            return StatementFlow::failed;
        }
        if (!emit_function_return_cleanup(context, session, diagnostics, output)) {
            return StatementFlow::failed;
        }
        output << "  ret void\n";
        return StatementFlow::returns_from_function;
    }
    if (statement.kind == syntax::StatementKind::switch_statement) {
        return lower_unit_switch_statement(statement, context, session, diagnostics, output);
    }
    if (statement.kind == syntax::StatementKind::guard_statement) {
        return lower_guard_statement(
            statement,
            "void",
            IntegerSignedness::not_integer,
            std::nullopt,
            context,
            session,
            diagnostics,
            output
        );
    }
    if (statement.kind == syntax::StatementKind::if_statement) {
        return lower_unit_if_statement(statement, context, session, diagnostics, output);
    }
    if (is_last_statement && statement.kind == syntax::StatementKind::expression_statement &&
        is_explicit_unit_expression(statement.expression)) {
        return StatementFlow::falls_through;
    }
    if (is_last_statement && statement.kind == syntax::StatementKind::expression_statement &&
        statement.expression.kind == syntax::ExpressionKind::unary &&
        statement.expression.text == "await") {
        auto lowered = lower_expression(
            statement.expression,
            "void",
            IntegerSignedness::not_integer,
            context,
            session,
            output
        );
        if (!lowered.has_value()) {
            diagnostics.error(
                statement.line,
                append_expression_lowering_failure(
                    "lowering does not yet support this Unit task await",
                    session.failures.expression
                )
            );
            return StatementFlow::failed;
        }
        return StatementFlow::falls_through;
    }

    diagnostics.error(statement.line, "lowering does not yet support this statement");
    return StatementFlow::failed;
}

void preserve_function_emission_metadata(
    FunctionLoweringState const& state,
    FunctionEmissionResult* result,
    std::vector<ConsumedDescriptorFinalizationPlan>* consumed_descriptor_finalization_plans
) {
    if (consumed_descriptor_finalization_plans == nullptr) {
        return;
    }
    if (result != nullptr) {
        result->final_block_name = state.current_block;
        result->emitted_dynamic_array_cleanup_obligations =
            state.emitted_dynamic_array_cleanup_obligations;
        result->emitted_dynamic_array_cleanup_sequence_plans =
            state.emitted_dynamic_array_cleanup_sequence_plans;
        result->emitted_dynamic_array_cleanup_sequence_verifications =
            state.emitted_dynamic_array_cleanup_sequence_verifications;
        result->emitted_dynamic_array_cleanup_emission_capabilities =
            state.emitted_dynamic_array_cleanup_emission_capabilities;
        result->aggregate_projection_access_plans =
            state.aggregate_projection_access_plans;
        result->computed_dynamic_array_inserted_cleanup_handoffs =
            state.computed_dynamic_array_inserted_cleanup_handoffs;
        result->computed_dynamic_array_cleanup_call_operands =
            state.computed_dynamic_array_cleanup_call_operands;
        result->generated_module_symbols =
            state.pending_generated_module_symbols;
        result->runtime_indexed_cleanup_capabilities =
            state.ownership_transfers.runtime_indexed_cleanup_capabilities;
        result->runtime_indexed_cleanup_emission_plans =
            state.ownership_transfers.runtime_indexed_cleanup_emission_plans;
        result->runtime_indexed_member_cleanup_emission_gates =
            state.ownership_transfers.runtime_indexed_member_cleanup_emission_gates;
        result->runtime_indexed_member_cleanup_ir_insertion_plans =
            state.ownership_transfers.runtime_indexed_member_cleanup_ir_insertion_plans;
        result->runtime_indexed_member_cleanup_ir_composition_plans =
            state.ownership_transfers.runtime_indexed_member_cleanup_ir_composition_plans;
        result->runtime_indexed_member_cleanup_cfg_slices =
            state.ownership_transfers.runtime_indexed_member_cleanup_cfg_slices;
        result->runtime_indexed_member_cleanup_function_rewrite_candidates =
            state.ownership_transfers.runtime_indexed_member_cleanup_function_rewrite_candidates;
        result->runtime_indexed_member_cleanup_function_rewrite_edit_script_plans =
            state.ownership_transfers.runtime_indexed_member_cleanup_function_rewrite_edit_script_plans;
        for (auto& plan : result->runtime_indexed_member_cleanup_function_rewrite_edit_script_plans) {
            plan.function_symbol_name = result->function_symbol_name;
        }
        result->runtime_indexed_member_cleanup_function_rewrite_edit_script_validations =
            state.ownership_transfers.runtime_indexed_member_cleanup_function_rewrite_edit_script_validations;
        result->runtime_indexed_member_cleanup_function_rewrite_staged_apply_plans =
            state.ownership_transfers.runtime_indexed_member_cleanup_function_rewrite_staged_apply_plans;
        result->runtime_indexed_member_cleanup_module_mutation_gates =
            state.ownership_transfers.runtime_indexed_member_cleanup_module_mutation_gates;
        result->runtime_indexed_member_cleanup_production_readiness =
            state.ownership_transfers.runtime_indexed_member_cleanup_production_readiness;
        result->runtime_indexed_member_cleanup_promotion_checklists =
            state.ownership_transfers.runtime_indexed_member_cleanup_promotion_checklists;
        result->runtime_indexed_member_cleanup_promotion_seams =
            state.ownership_transfers.runtime_indexed_member_cleanup_promotion_seams;
        result->runtime_indexed_member_cleanup_typed_promotion_gates =
            state.ownership_transfers.runtime_indexed_member_cleanup_typed_promotion_gates;
        result->runtime_indexed_member_cleanup_mutation_operation_plans =
            state.ownership_transfers.runtime_indexed_member_cleanup_mutation_operation_plans;
        result->runtime_indexed_member_cleanup_mutation_operation_validations =
            state.ownership_transfers.runtime_indexed_member_cleanup_mutation_operation_validations;
        result->runtime_indexed_member_cleanup_mutation_conflict_detections =
            state.ownership_transfers.runtime_indexed_member_cleanup_mutation_conflict_detections;
        result->runtime_indexed_member_cleanup_mutation_apply_authorizations =
            state.ownership_transfers.runtime_indexed_member_cleanup_mutation_apply_authorizations;
        result->runtime_indexed_member_cleanup_mutation_apply_previews =
            state.ownership_transfers.runtime_indexed_member_cleanup_mutation_apply_previews;
        result->runtime_indexed_member_cleanup_mutation_post_apply_verifications =
            state.ownership_transfers.runtime_indexed_member_cleanup_mutation_post_apply_verifications;
        result->runtime_indexed_member_cleanup_mutation_promotion_summaries =
            state.ownership_transfers.runtime_indexed_member_cleanup_mutation_promotion_summaries;
        result->runtime_indexed_member_cleanup_mutation_production_readiness =
            state.ownership_transfers.runtime_indexed_member_cleanup_mutation_production_readiness;
        result->runtime_indexed_member_cleanup_mutation_readiness_verdicts =
            state.ownership_transfers.runtime_indexed_member_cleanup_mutation_readiness_verdicts;
        result->runtime_indexed_member_cleanup_mutation_rewrite_authorizations =
            state.ownership_transfers.runtime_indexed_member_cleanup_mutation_rewrite_authorizations;
        result->runtime_indexed_member_cleanup_mutation_rewrite_execution_plans =
            state.ownership_transfers.runtime_indexed_member_cleanup_mutation_rewrite_execution_plans;
        for (auto& plan : result->runtime_indexed_member_cleanup_mutation_rewrite_execution_plans) {
            plan.function_symbol_name = result->function_symbol_name;
        }
        result->runtime_indexed_member_cleanup_mutation_rewrite_execution_verdicts =
            state.ownership_transfers.runtime_indexed_member_cleanup_mutation_rewrite_execution_verdicts;
        result->runtime_indexed_member_cleanup_mutation_rewrite_promotion_statuses =
            state.ownership_transfers.runtime_indexed_member_cleanup_mutation_rewrite_promotion_statuses;
        if (!state.ownership_transfers.runtime_indexed_partial_owners.empty() ||
            !state.ownership_transfers.runtime_indexed_cleanup_skip_plans.empty() ||
            !state.ownership_transfers.runtime_indexed_cleanup_proof_gates.empty() ||
            !state.ownership_transfers.runtime_indexed_cleanup_emission_sketches.empty() ||
            !state.ownership_transfers.runtime_indexed_cleanup_capabilities.empty() ||
            !state.ownership_transfers.runtime_indexed_cleanup_emission_plans.empty()) {
            result->runtime_indexed_cleanup_audit_lines =
                runtime_indexed_cleanup_audit_report(state.ownership_transfers);
        }
    }
    consumed_descriptor_finalization_plans->insert(
        consumed_descriptor_finalization_plans->end(),
        state.consumed_descriptor_finalization_plans.begin(),
        state.consumed_descriptor_finalization_plans.end()
    );
}

void finish_function_emission(
    FunctionLoweringState const& state,
    FunctionEmissionResult* result,
    std::vector<ConsumedDescriptorFinalizationPlan>* consumed_descriptor_finalization_plans,
    std::ostringstream& output
) {
    output << "}\n";
    for (auto const& definition : state.pending_function_definitions) {
        output << "\n" << definition;
    }
    preserve_function_emission_metadata(state, result, consumed_descriptor_finalization_plans);
}

auto lower_direct_final_recur_statement(
    syntax::StatementSyntax const& statement,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    std::vector<RecurBackedgeIncoming>& backedge_incomings
) -> bool {
    if (statement.arguments.size() != function.parameters.size()) {
        diagnostics.error(statement.line, "recur argument count does not match the enclosing function parameter count");
        return false;
    }

    auto arguments = std::vector<LoweredExpression> {};
    arguments.reserve(statement.arguments.size());
    for (auto index = std::size_t {0}; index < statement.arguments.size(); ++index) {
        auto source_type_name = index < signature.parameter_source_type_names.size()
            ? std::optional<std::string_view> {signature.parameter_source_type_names[index]}
            : std::optional<std::string_view> {};
        auto argument = lower_expression(
            statement.arguments[index],
            signature.parameter_types[index],
            signature.parameter_signedness[index],
            context,
            session,
            output,
            source_type_name
        );
        if (!argument.has_value()) {
            diagnostics.error(
                statement.line,
                append_expression_lowering_failure(
                    "lowering does not yet support this recur argument",
                    session.failures.expression
                )
            );
            return false;
        }
        arguments.push_back(std::move(*argument));
        if (source_type_name.has_value() &&
            dynamic_array_element_source_type_name(*source_type_name).has_value()) {
            release_moved_owned_cleanup_expression(
                statement.arguments[index],
                context.lowering,
                session.state
            );
        } else if (source_type_name.has_value() &&
                   is_supported_owned_recur_record_parameter(*source_type_name, context.lowering)) {
            release_moved_owned_cleanup_expression(
                statement.arguments[index],
                context.lowering,
                session.state
            );
            if (statement.arguments[index].kind == syntax::ExpressionKind::name &&
                statement.arguments[index].text == function.parameters[index].name) {
                mark_owned_binding_consumed(
                    session.state.ownership_transfers,
                    function.parameters[index].name
                );
            }
        } else if (source_type_name.has_value() &&
                   is_supported_owned_recur_fixed_array_parameter(*source_type_name, context.lowering)) {
            release_moved_owned_cleanup_expression(
                statement.arguments[index],
                context.lowering,
                session.state
            );
            if (statement.arguments[index].kind == syntax::ExpressionKind::name &&
                statement.arguments[index].text == function.parameters[index].name) {
                mark_owned_binding_consumed(
                    session.state.ownership_transfers,
                    function.parameters[index].name
                );
            }
        } else if (source_type_name.has_value() &&
                   is_supported_owned_recur_choice_parameter(*source_type_name, context.lowering)) {
            release_moved_owned_cleanup_expression(
                statement.arguments[index],
                context.lowering,
                session.state
            );
            if (statement.arguments[index].kind == syntax::ExpressionKind::name &&
                statement.arguments[index].text == function.parameters[index].name) {
                mark_owned_binding_consumed(
                    session.state.ownership_transfers,
                    function.parameters[index].name
                );
            }
        }
    }

    auto recurrence_cleanup_output = std::ostringstream {};
    auto recurrence_cleanup_owners = std::vector<std::string> {};
    auto pending_local_cleanup_count = std::size_t {0};
    auto recurrence_local_cleanup_supported = true;
    for (auto const& cleanup_plan : session.state.dynamic_array_local_cleanup_plans) {
        if (is_owned_binding_consumed(session.state.ownership_transfers, cleanup_plan.owner_name)) {
            continue;
        }
        ++pending_local_cleanup_count;
        auto sequence = dynamic_sequence_source_type(cleanup_plan.source_type_name);
        if (sequence.has_value() &&
            sequence->kind == DynamicSequenceKind::dynamic_array &&
            std::ranges::find(session.state.parameter_names, cleanup_plan.owner_name) ==
                session.state.parameter_names.end()) {
            if (std::ranges::find(recurrence_cleanup_owners, cleanup_plan.owner_name) !=
                recurrence_cleanup_owners.end()) {
                recurrence_local_cleanup_supported = false;
            } else {
                recurrence_cleanup_owners.push_back(cleanup_plan.owner_name);
            }
        } else {
            recurrence_local_cleanup_supported = false;
        }
    }
    if (pending_local_cleanup_count > 0) {
        if (!recurrence_local_cleanup_supported ||
            recurrence_cleanup_owners.size() != pending_local_cleanup_count) {
            diagnostics.error(statement.line, "recur currently requires no pending automatic cleanup");
            return false;
        }
        if (!emit_local_dynamic_array_cleanups_for_names(
                context,
                session,
                recurrence_cleanup_output,
                recurrence_cleanup_owners
            )) {
            return false;
        }
        if (recurrence_cleanup_output.str().empty()) {
            diagnostics.error(statement.line, "recur currently requires no pending automatic cleanup");
            return false;
        }
    }

    auto recurrence_record_parameter_cleanup_owners = std::vector<std::string> {};
    for (auto const& parameter : function.parameters) {
        auto source_type = session.state.source_type_names.find(parameter.name);
        if (source_type != session.state.source_type_names.end() &&
            is_supported_owned_recur_record_parameter(source_type->second, context.lowering) &&
            !is_owned_binding_consumed(session.state.ownership_transfers, parameter.name)) {
            recurrence_record_parameter_cleanup_owners.push_back(parameter.name);
        }
    }
    if (!emit_owned_recur_record_parameter_cleanups_for_names(
            context,
            session,
            recurrence_cleanup_output,
            recurrence_record_parameter_cleanup_owners
        )) {
        diagnostics.error(statement.line, "recur could not finalize a replaced owned record parameter");
        return false;
    }

    auto recurrence_fixed_array_parameter_cleanup_owners = std::vector<std::string> {};
    for (auto const& parameter : function.parameters) {
        auto source_type = session.state.source_type_names.find(parameter.name);
        if (source_type != session.state.source_type_names.end() &&
            is_supported_owned_recur_fixed_array_parameter(source_type->second, context.lowering) &&
            !is_owned_binding_consumed(session.state.ownership_transfers, parameter.name)) {
            recurrence_fixed_array_parameter_cleanup_owners.push_back(parameter.name);
        }
    }
    if (!emit_owned_recur_fixed_array_parameter_cleanups_for_names(
            context,
            session,
            recurrence_cleanup_output,
            recurrence_fixed_array_parameter_cleanup_owners
        )) {
        diagnostics.error(statement.line, "recur could not finalize a replaced owned fixed-array parameter");
        return false;
    }

    auto recurrence_choice_cleanup_owners = std::vector<std::string> {};
    for (auto const& [name, source_type_name] : session.state.source_type_names) {
        if (is_supported_owned_recur_choice_parameter(source_type_name, context.lowering) &&
            !is_owned_binding_consumed(session.state.ownership_transfers, name)) {
            recurrence_choice_cleanup_owners.push_back(name);
        }
    }
    std::ranges::sort(recurrence_choice_cleanup_owners);
    if (!emit_choice_dynamic_array_payload_cleanups_for_names(
            context,
            session,
            recurrence_cleanup_output,
            recurrence_choice_cleanup_owners
        )) {
        diagnostics.error(statement.line, "recur could not finalize a replaced owned choice parameter");
        return false;
    }

    auto recurrence_parameter_cleanup_owners = std::vector<std::string> {};
    for (auto const& parameter : function.parameters) {
        auto source_type = session.state.source_type_names.find(parameter.name);
        if (source_type != session.state.source_type_names.end() &&
            dynamic_array_element_source_type_name(source_type->second).has_value() &&
            !is_owned_binding_consumed(session.state.ownership_transfers, parameter.name)) {
            recurrence_parameter_cleanup_owners.push_back(parameter.name);
        }
    }
    if (!emit_bound_dynamic_array_parameter_cleanups_for_names(
            context,
            session,
            recurrence_cleanup_output,
            recurrence_parameter_cleanup_owners
        )) {
        diagnostics.error(statement.line, "recur could not finalize a replaced owned parameter");
        return false;
    }

    auto state_after_recurrence_cleanup = session.state;
    auto remaining_cleanup_output = std::ostringstream {};
    if (!emit_function_return_cleanup(context, session, diagnostics, remaining_cleanup_output)) {
        return false;
    }
    session.state = std::move(state_after_recurrence_cleanup);
    if (!remaining_cleanup_output.str().empty()) {
        diagnostics.error(statement.line, "recur currently requires no pending automatic cleanup");
        return false;
    }

    output << recurrence_cleanup_output.str();
    emit_llvm_branch(output, "recur.backedge");
    backedge_incomings.push_back(RecurBackedgeIncoming {
        .predecessor = session.state.current_block,
        .arguments = std::move(arguments),
    });
    return true;
}

auto emit_recur_backedge(
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::vector<RecurBackedgeIncoming> const& backedge_incomings,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> bool {
    if (backedge_incomings.empty()) {
        diagnostics.error(function.line, "recur lowering did not record a backedge predecessor");
        return false;
    }

    emit_llvm_block_label(output, "recur.backedge");
    for (auto index = std::size_t {0}; index < function.parameters.size(); ++index) {
        output << "  " << llvm_local_value_name(function.parameters[index].name + ".recur.next")
               << " = phi " << signature.parameter_types[index];
        for (auto incoming_index = std::size_t {0}; incoming_index < backedge_incomings.size(); ++incoming_index) {
            auto const& incoming = backedge_incomings[incoming_index];
            if (incoming.arguments.size() != function.parameters.size()) {
                diagnostics.error(function.line, "recur lowering recorded an invalid backedge argument count");
                return false;
            }
            output << (incoming_index == 0 ? " " : ", ")
                   << "[ " << incoming.arguments[index].value << ", %" << incoming.predecessor << " ]";
        }
        output << "\n";
    }
    emit_llvm_branch(output, "recur.header");
    session.state.current_block = "recur.backedge";
    return true;
}

auto final_statement_recur_count(syntax::StatementSyntax const& statement) -> std::size_t {
    if (statement.kind == syntax::StatementKind::recur_statement) {
        return 1;
    }
    if (statement.kind == syntax::StatementKind::unsafe_statement) {
        return statement.nested_statements.empty()
            ? 0
            : final_statement_recur_count(statement.nested_statements.back());
    }
    if (statement.kind == syntax::StatementKind::if_statement) {
        auto block_recur_count = [](std::vector<syntax::StatementSyntax> const& statements) -> std::size_t {
            return statements.empty() ? 0 : final_statement_recur_count(statements.back());
        };
        return block_recur_count(statement.nested_statements) +
            block_recur_count(statement.alternate_statements);
    }
    if (statement.kind != syntax::StatementKind::switch_statement) {
        return 0;
    }

    auto count = std::size_t {0};
    for (auto const& switch_case : statement.switch_cases) {
        if (!switch_case.statements.empty() && switch_case.statements.back() != nullptr) {
            count += final_statement_recur_count(*switch_case.statements.back());
        }
    }
    return count;
}

auto lower_final_recur_value_statement(
    syntax::StatementSyntax const& statement,
    std::string_view return_llvm_type,
    IntegerSignedness return_signedness,
    std::optional<std::string_view> return_source_type_name,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow {
    if (statement.kind == syntax::StatementKind::return_statement) {
        return lower_guard_return_statement(
            statement,
            return_llvm_type,
            return_signedness,
            return_source_type_name,
            context,
            session,
            diagnostics,
            output
        );
    }
    if (statement.kind != syntax::StatementKind::expression_statement) {
        return StatementFlow::failed;
    }

    auto lowered = lower_expression(
        statement.expression,
        return_llvm_type,
        return_signedness,
        context,
        session,
        output,
        return_source_type_name
    );
    if (!lowered.has_value()) {
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering does not yet support this recurrent final control-flow value",
                session.failures.expression
            )
        );
        return StatementFlow::failed;
    }

    release_returned_dynamic_array_local_cleanup(
        statement.expression,
        return_source_type_name,
        session.semantics,
        context.lowering,
        context.options,
        session.state
    );
    release_returned_choice_dynamic_array_payload_cleanup(
        statement.expression,
        return_source_type_name,
        context.lowering,
        session.state
    );
    if (!emit_function_return_cleanup(context, session, diagnostics, output)) {
        return StatementFlow::failed;
    }
    emit_lowered_function_return(*lowered, false, session, output);
    return StatementFlow::returns_from_function;
}

auto lower_final_recur_if_statement(
    syntax::StatementSyntax const& statement,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::optional<std::string_view> return_source_type_name,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    std::vector<RecurBackedgeIncoming>& backedge_incomings
) -> StatementFlow;

auto lower_final_recur_switch_statement(
    syntax::StatementSyntax const& statement,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::optional<std::string_view> return_source_type_name,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    std::vector<RecurBackedgeIncoming>& backedge_incomings
) -> StatementFlow;

auto lower_final_recur_unsafe_statement(
    syntax::StatementSyntax const& statement,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::optional<std::string_view> return_source_type_name,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    std::vector<RecurBackedgeIncoming>& backedge_incomings
) -> StatementFlow;

auto lower_final_recur_arm(
    std::span<syntax::StatementSyntax const* const> statements,
    std::string_view control_flow_name,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::optional<std::string_view> return_source_type_name,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    std::vector<RecurBackedgeIncoming>& backedge_incomings
) -> StatementFlow {
    if (statements.empty() || statements.back() == nullptr) {
        diagnostics.error(
            function.line,
            "scalar recur lowering requires a terminating statement in each final " +
                std::string(control_flow_name) + " arm"
        );
        return StatementFlow::failed;
    }

    for (auto index = std::size_t {0}; index + 1 < statements.size(); ++index) {
        auto const* prefix_statement = statements[index];
        if (prefix_statement == nullptr) {
            diagnostics.error(function.line, "scalar recur lowering found an invalid prefix statement");
            return StatementFlow::failed;
        }
        auto tail_scope = SiblingStatementTailScope {session.state, statements, index};
        auto flow = lower_unit_statement(
            *prefix_statement,
            false,
            context,
            session,
            diagnostics,
            output
        );
        if (flow == StatementFlow::failed) {
            return StatementFlow::failed;
        }
        if (terminates_current_block(flow)) {
            diagnostics.error(
                prefix_statement->line,
                "scalar recur lowering requires prefix statements to fall through"
            );
            return StatementFlow::failed;
        }
    }

    auto const& arm_statement = *statements.back();
    if (arm_statement.kind == syntax::StatementKind::recur_statement) {
        return lower_direct_final_recur_statement(
            arm_statement,
            function,
            signature,
            context,
            session,
            diagnostics,
            output,
            backedge_incomings
        ) ? StatementFlow::terminated : StatementFlow::failed;
    }
    if (arm_statement.kind == syntax::StatementKind::return_statement ||
        arm_statement.kind == syntax::StatementKind::expression_statement) {
        return lower_final_recur_value_statement(
            arm_statement,
            signature.return_type,
            signature.return_signedness,
            return_source_type_name,
            context,
            session,
            diagnostics,
            output
        );
    }
    if (arm_statement.kind == syntax::StatementKind::if_statement ||
        arm_statement.kind == syntax::StatementKind::switch_statement ||
        arm_statement.kind == syntax::StatementKind::unsafe_statement) {
        if (arm_statement.kind == syntax::StatementKind::if_statement) {
            return lower_final_recur_if_statement(
                arm_statement,
                function,
                signature,
                return_source_type_name,
                context,
                session,
                diagnostics,
                output,
                backedge_incomings
            );
        }
        if (arm_statement.kind == syntax::StatementKind::unsafe_statement) {
            return lower_final_recur_unsafe_statement(
                arm_statement,
                function,
                signature,
                return_source_type_name,
                context,
                session,
                diagnostics,
                output,
                backedge_incomings
            );
        }
        return lower_final_recur_switch_statement(
            arm_statement,
            function,
            signature,
            return_source_type_name,
            context,
            session,
            diagnostics,
            output,
            backedge_incomings
        );
    }
    diagnostics.error(
        arm_statement.line,
        "scalar recur lowering currently requires a value, return, or recur in each final " +
            std::string(control_flow_name) + " arm"
    );
    return StatementFlow::failed;
}

auto lower_final_recur_unsafe_statement(
    syntax::StatementSyntax const& statement,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::optional<std::string_view> return_source_type_name,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    std::vector<RecurBackedgeIncoming>& backedge_incomings
) -> StatementFlow {
    auto statements = statement_pointers_for(statement.nested_statements);
    return lower_unsafe_block(session, [&]() {
        return lower_final_recur_arm(
            statement_pointer_span(statements),
            "unsafe",
            function,
            signature,
            return_source_type_name,
            context,
            session,
            diagnostics,
            output,
            backedge_incomings
        );
    });
}

auto lower_final_recur_if_statement(
    syntax::StatementSyntax const& statement,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::optional<std::string_view> return_source_type_name,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    std::vector<RecurBackedgeIncoming>& backedge_incomings
) -> StatementFlow {
    if (statement.alternate_statements.empty()) {
        diagnostics.error(statement.line, "scalar recur lowering requires an else arm in a final if");
        return StatementFlow::failed;
    }
    return lower_nonvalue_if_statement(
        statement,
        context,
        session,
        diagnostics,
        output,
        "lowering does not yet support this recurrent final if condition",
        false,
        [&]() {
            auto statements = statement_pointers_for(statement.nested_statements);
            return lower_final_recur_arm(
                statement_pointer_span(statements),
                "if",
                function,
                signature,
                return_source_type_name,
                context,
                session,
                diagnostics,
                output,
                backedge_incomings
            );
        },
        [&]() {
            auto statements = statement_pointers_for(statement.alternate_statements);
            return lower_final_recur_arm(
                statement_pointer_span(statements),
                "if",
                function,
                signature,
                return_source_type_name,
                context,
                session,
                diagnostics,
                output,
                backedge_incomings
            );
        }
    );
}

auto lower_final_recur_switch_statement(
    syntax::StatementSyntax const& statement,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::optional<std::string_view> return_source_type_name,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    std::vector<RecurBackedgeIncoming>& backedge_incomings
) -> StatementFlow {
    auto subject_type = infer_unit_expression_type(statement.expression, context, session.state);
    if (!subject_type.has_value()) {
        diagnostics.error(statement.line, "lowering does not yet support this recurrent final switch subject");
        return StatementFlow::failed;
    }
    return lower_nonvalue_switch_statement(
        statement,
        *subject_type,
        context,
        session,
        diagnostics,
        output,
        "lowering does not yet support this recurrent final switch subject",
        "lowering does not yet support this recurrent final switch statement",
        [&](LoweredSwitchCasePlan const& planned_case) {
            auto statements = statement_pointers_for(planned_case.syntax->statements);
            return lower_final_recur_arm(
                statement_pointer_span(statements),
                "switch",
                function,
                signature,
                return_source_type_name,
                context,
                session,
                diagnostics,
                output,
                backedge_incomings
            );
        }
    );
}

auto emit_async_main(
    syntax::FunctionSyntax const& function,
    CoroutinePlan const& plan,
    EmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> bool {
    using Kind = CoroutineFieldKind;
    auto const& body = function.body_statements;
    auto& state = session.state;
    std::unordered_map<std::string, ConcurrencyExpressionPlan> tasks;
    for (auto const& statement : body) {
        if (statement.expression.kind != syntax::ExpressionKind::task) {
            continue;
        }
        auto task = plan_concurrency_expression(statement.expression, session.enclosing_symbol_name,
                                                tasks.size(), context, state, *session.semantics);
        if (!task || !tasks.emplace(statement.name, std::move(*task)).second) {
            return false;
        }
    }
    auto frame = layout_coroutine_frame(plan, tasks, context.lowering);
    if (!frame) {
        return false;
    }
    auto const& first = plan.suspensions.front();
    auto const resume_name = tasks.at(first.awaited_task.name).thunk_symbol_name + ".resume";
    state.pending_generated_module_symbols.push_back(GeneratedModuleSymbol {
        .symbol_name = resume_name, .category = "generated coroutine resume", .line = first.line,
    });
    struct TaskSlots {
        std::string handle;
        std::string result = "null";
        std::string environment = "null";
    };
    std::unordered_map<std::string, TaskSlots> slots;
    auto slot = [](std::size_t index) { return "%coro.slot." + std::to_string(index); };
    auto const registration = concurrency_runtime_call(ConcurrencyRuntimeOperation::register_continuation);
    auto const wait = concurrency_runtime_call(ConcurrencyRuntimeOperation::wait_main);
    auto const complete = concurrency_runtime_call(ConcurrencyRuntimeOperation::complete_main);

    // Only the wrapper waits. Keep its completion word separate from the resume index.
    auto const bytes = frame->storage.size_bytes;
    auto const done_address = "  %coro.done = getelementptr i8, ptr %coro.frame, i64 " +
                              std::to_string(bytes) + "\n";
    // A producer may still write its result while scope exit is suspended.
    auto const exit_address = "  %coro.exit.slot = getelementptr i8, ptr %coro.frame, i64 " +
                              std::to_string(bytes + 4) + "\n";
    output << "  %coro.frame = alloca [" << bytes + 8 << " x i8], align "
           << frame->storage.alignment_bytes << "\n" << done_address << exit_address
           << "  store i32 0, ptr %coro.done\n  store i32 0, ptr %coro.frame\n"
           << "  call void @" << resume_name << "(ptr %coro.frame)\n"
           << "  call void @" << wait.symbol_name << "(ptr %coro.done)\n"
           << "  %coro.exit = load i32, ptr %coro.exit.slot\n  ret i32 %coro.exit\n";

    std::ostringstream resume;
    resume << "define internal void @" << resume_name << "(ptr %coro.frame) {\nentry:\n"
           << done_address << exit_address;
    for (std::size_t i = 1; i < frame->fields.size(); ++i) {
        auto const& field = frame->fields[i];
        auto address = "  " + slot(i) + " = getelementptr i8, ptr %coro.frame, i64 " +
                       std::to_string(frame->storage.field_offsets[i]) + "\n";
        resume << address;
        if (field.kind == Kind::task_handle) {
            slots[field.binding].handle = slot(i);
        } else if (field.kind == Kind::task_environment) {
            slots[field.binding].environment = slot(i);
        } else if (field.kind == Kind::task_result) {
            slots[field.binding].result = slot(i);
        }
    }
    resume << "  %coro.state = load i32, ptr %coro.frame\n"
           << "  switch i32 %coro.state, label %coro.failed [ i32 0, label %coro.start\n";
    for (std::size_t i = 1; i <= plan.suspensions.size(); ++i) {
        resume << "    i32 " << i << ", label %coro.ready." << i << "\n";
    }
    resume << "  ]\ncoro.failed:\n";
    emit_concurrency_spawn_failed(resume);
    resume << "  unreachable\ncoro.suspended:\n  ret void\ncoro.start:\n";
    state.current_block = "coro.start";
    std::size_t next = 0;
    auto save_exit = [&]() {
        auto exit = lower_expression(body.back().expression, "i32", IntegerSignedness::signed_integer,
                                     context, session, resume, "Int32");
        if (!exit) {
            return false;
        }
        resume << "  store i32 " << exit->value << ", ptr %coro.exit.slot\n";
        return true;
    };
    auto emit_until = [&](std::size_t end) {
        for (; next < end; ++next) {
            auto const& statement = body[next];
            if (statement.expression.kind != syntax::ExpressionKind::task) {
                if (!lower_let_statement(statement, "i32", IntegerSignedness::signed_integer,
                                         context, session, diagnostics, resume)) {
                    return false;
                }
                continue;
            }
            auto const& task = tasks.at(statement.name);
            auto const& storage = slots.at(statement.name);
            auto thunk = emit_concurrency_entry_thunk(task, statement.expression, context, session, diagnostics);
            if (!thunk || emit_concurrency_capture_environment_stores(task, storage.environment, state, resume) !=
                              ConcurrencyCaptureStoreEmissionResult::emitted) {
                return false;
            }
            queue_concurrency_function_definitions(task, std::move(*thunk), emit_concurrency_cleanup_thunk(task),
                                                   statement.line, state);
            auto id = std::to_string(next);
            auto handle = "%coro.task." + id;
            emit_concurrency_spawn(task, handle, storage.environment, storage.result, resume);
            state.current_block = "coro.spawned." + id;
            emit_concurrency_spawn_failure_check(handle, "coro.spawn_failed." + id, state.current_block, state, resume);
            resume << "  store ptr " << handle << ", ptr " << storage.handle << "\n";
        }
        return true;
    };
    for (std::size_t i = 0; i < plan.suspensions.size(); ++i) {
        auto const& point = plan.suspensions[i];
        auto const suffix = "." + std::to_string(i + 1);
        if (!emit_until(point.statement_index)) {
            return false;
        }
        if (point.scope_exit && (i == 0 || !plan.suspensions[i - 1].scope_exit) && !save_exit()) {
            return false;
        }
        auto const& storage = slots.at(point.awaited_task.name);
        auto const& live = frame->live_fields[i];
        for (auto index : live) {
            auto const& field = frame->fields[index];
            if (field.kind != Kind::live_value) {
                continue;
            }
            auto value = state.immutable_bindings.find(field.binding);
            if (value == state.immutable_bindings.end() || value->second.type != field.llvm_type) {
                return false;
            }
            resume << "  store " << field.llvm_type << " " << value->second.value << ", ptr " << slot(index) << "\n";
        }
        auto const& statement = body[point.statement_index];
        bool const conjunction = statement.expression.text == "and";
        resume << "  %coro.pending" << suffix << " = load ptr, ptr " << storage.handle << "\n";
        if (point.conditional) {
            if (point.scope_exit) {
                resume << "  %coro.consumed" << suffix << " = icmp eq ptr %coro.pending" << suffix << ", null\n"
                       << "  br i1 %coro.consumed" << suffix << ", label %coro.merge" << suffix
                       << ", label %coro.register" << suffix << "\n";
            } else {
                auto const& left = state.immutable_bindings.at(statement.expression.left->text);
                resume << "  br i1 " << left.value << ", label %coro." << (conjunction ? "register" : "skip")
                       << suffix << ", label %coro." << (conjunction ? "skip" : "register") << suffix << "\n"
                       << "coro.skip" << suffix << ":\n  br label %coro.merge" << suffix << "\n";
            }
            resume << "coro.register" << suffix << ":\n";
        }
        // On registration another worker may resume immediately. Only inspect status afterward.
        resume << "  store i32 " << i + 1 << ", ptr %coro.frame\n"
               << "  %coro.status" << suffix << " = call i32 @" << registration.symbol_name
               << "(ptr %coro.pending" << suffix << ", ptr @" << resume_name << ", ptr %coro.frame)\n"
               << "  switch i32 %coro.status" << suffix << ", label %coro.failed [ i32 0, label %coro.ready"
               << suffix << " i32 1, label %coro.suspended ]\n";
        state.current_block = "coro.ready" + suffix;
        resume << state.current_block << ":\n";
        auto handle = "%coro.handle" + suffix;
        resume << "  " << handle << " = load ptr, ptr " << storage.handle << "\n";
        auto binding = ConcurrencyBinding {
            .handle = handle, .result_storage = storage.result,
            .result_type = tasks.at(point.awaited_task.name).result_type,
        };
        if (point.conditional) {
            state.current_block = "coro.merge" + suffix;
            if (point.scope_exit) {
                emit_concurrency_handle_destroy(binding, resume);
                resume << "  br label %" << state.current_block << "\n" << state.current_block << ":\n";
                continue;
            }
            auto result = emit_concurrency_result_load_and_destroy(binding, state, resume);
            resume << "  store ptr null, ptr " << storage.handle << "\n"
                   << "  br label %" << state.current_block << "\n" << state.current_block << ":\n"
                   << "  %coro.bool" << suffix << " = phi i1 [ " << (conjunction ? "false" : "true")
                   << ", %coro.skip" << suffix << " ], [ " << result.value << ", %coro.ready" << suffix << " ]\n";
        }
        // A queued continuation runs in a new invocation. Only frame values survive.
        state.addressable_bindings.clear();
        state.immutable_bindings.clear();
        for (auto index : live) {
            auto const& field = frame->fields[index];
            if (field.kind != Kind::live_value) {
                continue;
            }
            auto name = "%coro.live." + std::to_string(index) + suffix;
            resume << "  " << name << " = load " << field.llvm_type << ", ptr " << slot(index) << "\n";
            state.immutable_bindings.emplace(field.binding, LoweredExpression {
                .type = field.llvm_type, .value = name,
                .signedness = integer_signedness_for(syntax::TypeSyntax {.name = state.source_type_names.at(field.binding)}),
            });
        }
        if (point.scope_exit) {
            emit_concurrency_handle_destroy(binding, resume);
            continue;
        }
        next = point.statement_index + 1;
        if (point.conditional) {
            state.immutable_bindings.emplace(statement.name, LoweredExpression {
                .type = "i1", .value = "%coro.bool" + suffix, .signedness = IntegerSignedness::not_integer,
            });
            state.source_type_names.emplace(statement.name, "Bool");
            continue;
        }
        if (binding.result_type.type == "void") {
            emit_concurrency_handle_destroy(binding, resume);
            continue;
        }
        if (next == body.size() || statement.expression.kind != syntax::ExpressionKind::unary ||
            statement.expression.text != "await") {
            // The continuation has synchronized this task. Let expression lowering consume it.
            binding.result_source_type_name = point.awaited_task.source_type;
            binding.resumed_ready = true;
            bool const more_operands = i + 1 < plan.suspensions.size() &&
                !plan.suspensions[i + 1].scope_exit &&
                plan.suspensions[i + 1].statement_index == point.statement_index;
            if (more_operands) {
                // Only the frame-owned result survives the next operand's suspension.
                emit_concurrency_handle_destroy(binding, resume);
            }
            state.task_bindings.emplace(point.awaited_task.name, std::move(binding));
            if (!more_operands && next != body.size()) {
                auto type = lowered_type_for_source_type_name(point.binding_source_type, context.lowering);
                if (!type || !lower_let_statement(statement, type->type, type->signedness,
                                                  context, session, diagnostics, resume)) {
                    return false;
                }
                state.source_type_names[statement.name] = point.binding_source_type;
            }
            continue;
        }
        auto const& name = statement.name;
        state.immutable_bindings.emplace(name, emit_concurrency_result_load_and_destroy(binding, state, resume));
        state.source_type_names.emplace(name, point.awaited_task.source_type);
    }
    if (!plan.suspensions.back().scope_exit && (!emit_until(body.size() - 1) || !save_exit())) {
        return false;
    }
    resume << "  call void @" << complete.symbol_name << "(ptr %coro.done)\n  ret void\n}\n";
    state.pending_function_definitions.push_back(resume.str());
    return true;
}

void emit_function_body(
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    EmissionContext const& context,
    semantics::SemanticAnalysisResult const* semantic_result,
    diagnostics::DiagnosticBag& diagnostics,
    FunctionLoweringState& state,
    std::ostringstream& header,
    std::ostringstream& output,
    FunctionEmissionResult* result,
    std::vector<ConsumedDescriptorFinalizationPlan>* consumed_descriptor_finalization_plans
) {
    if (!function.generic_parameters.empty()) {
        diagnostics.error(function.line, "lowering does not yet support generic functions");
        return;
    }
    if (signature.return_type.empty()) {
        if (auto choice_diagnostic = unsupported_choice_abi_diagnostic(
                function.return_type,
                context.lowering,
                "function return type"
            )) {
            diagnostics.error(function.line, *choice_diagnostic);
            return;
        }
        diagnostics.error(function.line, "lowering does not yet support this function return type");
        return;
    }
    if (signature.parameter_types.size() != function.parameters.size() ||
        signature.parameter_signedness.size() != function.parameters.size()) {
        diagnostics.error(function.line, "lowering does not yet support this function parameter type");
        return;
    }
    for (auto index = std::size_t {0}; index < signature.parameter_types.size(); ++index) {
        auto const& parameter_type = signature.parameter_types[index];
        if (parameter_type.empty() || parameter_type == "void") {
            if (index < function.parameters.size()) {
                if (auto diagnostic = unsupported_dynamic_array_parameter_diagnostic(function.parameters[index])) {
                    diagnostics.error(function.line, *diagnostic);
                    return;
                }
                if (auto choice_diagnostic = unsupported_choice_abi_diagnostic(
                        function.parameters[index].type,
                        context.lowering,
                        "function parameter type"
                    )) {
                    diagnostics.error(function.line, *choice_diagnostic);
                    return;
                }
            }
            diagnostics.error(function.line, "lowering does not yet support this function parameter type");
            return;
        }
        if (index < function.parameters.size() &&
            !dynamic_array_owned_parameter_has_owned_cleanup_proof(
                function.parameters[index],
                context.lowering.package_name,
                context.options
            )) {
            if (auto diagnostic = unsupported_dynamic_array_parameter_diagnostic(function.parameters[index])) {
                diagnostics.error(function.line, *diagnostic);
                return;
            }
        }
    }

    auto const has_direct_final_recur =
        !function.body_statements.empty() &&
        function.body_statements.back().kind == syntax::StatementKind::recur_statement;
    auto const final_switch_recur_count = function.body_statements.empty()
        ? std::size_t {0}
        : function.body_statements.back().kind == syntax::StatementKind::switch_statement
            ? final_statement_recur_count(function.body_statements.back())
            : std::size_t {0};
    auto const final_if_recur_count = function.body_statements.empty()
        ? std::size_t {0}
        : function.body_statements.back().kind == syntax::StatementKind::if_statement
            ? final_statement_recur_count(function.body_statements.back())
            : std::size_t {0};
    auto const final_unsafe_recur_count = function.body_statements.empty()
        ? std::size_t {0}
        : function.body_statements.back().kind == syntax::StatementKind::unsafe_statement
            ? final_statement_recur_count(function.body_statements.back())
            : std::size_t {0};
    auto const has_final_recur =
        has_direct_final_recur || final_switch_recur_count > 0 || final_if_recur_count > 0 ||
        final_unsafe_recur_count > 0;
    if (has_final_recur) {
        for (auto index = std::size_t {0}; index < function.parameters.size(); ++index) {
            auto const source_type_name = index < signature.parameter_source_type_names.size()
                ? signature.parameter_source_type_names[index]
                : render_source_type_name(function.parameters[index].type);
            auto const& llvm_type = signature.parameter_types[index];
            auto const scalar_llvm_type = llvm_type == "ptr" || llvm_type == "float" || llvm_type == "double" ||
                (llvm_type.starts_with("i") && llvm_type.size() > 1);
            auto sequence = dynamic_sequence_source_type(source_type_name);
            auto const owned_dynamic_array_parameter =
                sequence.has_value() && sequence->kind == DynamicSequenceKind::dynamic_array;
            auto const nonowning_view_parameter =
                sequence.has_value() &&
                (sequence->kind == DynamicSequenceKind::view ||
                 sequence->kind == DynamicSequenceKind::shared_view ||
                 sequence->kind == DynamicSequenceKind::exclusive_view);
            auto const trivially_finalizable_aggregate_parameter =
                (context.lowering.records.contains(source_type_name) ||
                 context.lowering.choices.contains(source_type_name) ||
                 array_element_source_type_name(source_type_name).has_value()) &&
                is_trivially_finalizable_source_type(source_type_name, context.lowering);
            auto const supported_owned_record_parameter =
                is_supported_owned_recur_record_parameter(source_type_name, context.lowering);
            auto const supported_owned_fixed_array_parameter =
                is_supported_owned_recur_fixed_array_parameter(source_type_name, context.lowering);
            auto const supported_owned_choice_parameter =
                is_supported_owned_recur_choice_parameter(source_type_name, context.lowering);
            if ((!scalar_llvm_type || !is_scalar_or_nonowning_source_type(source_type_name)) &&
                !owned_dynamic_array_parameter && !nonowning_view_parameter &&
                !trivially_finalizable_aggregate_parameter &&
                !supported_owned_record_parameter && !supported_owned_fixed_array_parameter &&
                !supported_owned_choice_parameter) {
                diagnostics.error(
                    function.body_statements.back().line,
                    "recur lowering does not yet support parameter type '" + source_type_name + "'"
                );
                return;
            }
        }
    }

    header << "define " << (signature.returns_via_sret ? "void" : signature.return_type) << " @"
           << signature.symbol_name << "(";
    if (signature.returns_via_sret) {
        header << "ptr sret(" << signature.return_type << ") %__orison_return";
    }
    for (auto index = std::size_t {0}; index < function.parameters.size(); ++index) {
        if (index > 0 || signature.returns_via_sret) {
            header << ", ";
        }
        header << signature.parameter_types[index] << " "
               << llvm_local_value_name(function.parameters[index].name);
    }
    header << ") {\nentry:\n";
    if (has_final_recur) {
        emit_llvm_branch(output, "recur.header");
        emit_llvm_block_label(output, "recur.header");
        for (auto index = std::size_t {0}; index < function.parameters.size(); ++index) {
            output << "  " << llvm_local_value_name(function.parameters[index].name + ".recur.current")
                   << " = phi " << signature.parameter_types[index] << " [ "
                   << llvm_local_value_name(function.parameters[index].name) << ", %entry ], [ "
                   << llvm_local_value_name(function.parameters[index].name + ".recur.next")
                   << ", %recur.backedge ]\n";
        }
    }

    if (has_final_recur) {
        state.current_block = "recur.header";
    }
    auto failures = LoweringFailures {};
    auto session = FunctionLoweringSession {
        .state = state,
        .failures = failures,
        .semantics = semantic_result,
        .enclosing_symbol_name = signature.symbol_name,
        .enclosing_signature = &signature,
    };
    auto recur_backedge_incomings = std::vector<RecurBackedgeIncoming> {};
    for (auto index = std::size_t {0}; index < function.parameters.size(); ++index) {
        state.parameter_names.push_back(function.parameters[index].name);
        state.local_name_counts[function.parameters[index].name] = 1;
        state.immutable_bindings.emplace(function.parameters[index].name, LoweredExpression {
            .type = signature.parameter_types[index],
            .value = has_final_recur
                ? llvm_local_value_name(function.parameters[index].name + ".recur.current")
                : llvm_local_value_name(function.parameters[index].name),
            .signedness = signature.parameter_signedness[index],
        });
        auto source_type_name =
            index < signature.parameter_source_type_names.size() && !signature.parameter_source_type_names[index].empty()
                ? signature.parameter_source_type_names[index]
                : render_source_type_name(function.parameters[index].type);
        if (is_receiver_self_source_type(source_type_name)) {
            if (auto concrete_source_type =
                    source_type_name_for_llvm_type(signature.parameter_types[index], context.lowering)) {
                source_type_name = std::move(*concrete_source_type);
            }
        }
        source_type_name = concrete_dynamic_array_parameter_source_type(
            std::move(source_type_name),
            signature,
            context.lowering
        );
        state.source_type_names.emplace(function.parameters[index].name, std::move(source_type_name));
        if (has_final_recur && is_supported_owned_recur_record_parameter(
                state.source_type_names.at(function.parameters[index].name),
                context.lowering
            )) {
            state.owned_recur_record_parameter_names.insert(function.parameters[index].name);
        }
        if (has_final_recur && is_supported_owned_recur_fixed_array_parameter(
                state.source_type_names.at(function.parameters[index].name),
                context.lowering
            )) {
            state.owned_recur_fixed_array_parameter_names.insert(function.parameters[index].name);
        }
        if (is_exclusive_receiver_parameter(function, function.parameters[index])) {
            state.exclusive_receiver_bindings.insert(function.parameters[index].name);
        }
        if (is_pointer_backed_receiver_parameter(
                function,
                function.parameters[index],
                signature.parameter_types[index]
            )) {
            auto addressable_receiver_type = std::optional<std::string> {};
            auto const& receiver_source_type =
                state.source_type_names.at(function.parameters[index].name);
            auto sequence = dynamic_sequence_source_type(receiver_source_type);
            if (sequence.has_value() && sequence->kind == DynamicSequenceKind::dynamic_array) {
                addressable_receiver_type = std::string {dynamic_array_descriptor_llvm_type()};
            } else if (auto record = context.lowering.records.find(receiver_source_type);
                       record != context.lowering.records.end()) {
                addressable_receiver_type = record->second.llvm_type_name;
            }
            if (addressable_receiver_type.has_value()) {
                state.addressable_bindings[function.parameters[index].name] = AddressableBinding {
                    .type = LoweredType {
                        .type = std::move(*addressable_receiver_type),
                        .signedness = IntegerSignedness::not_integer,
                    },
                    .storage = llvm_local_value_name(function.parameters[index].name),
                };
            }
        } else {
            bind_addressable_aggregate_value(
                function.parameters[index].name,
                LoweredExpression {
                    .type = signature.parameter_types[index],
                    .value = has_final_recur
                        ? llvm_local_value_name(function.parameters[index].name + ".recur.current")
                        : llvm_local_value_name(function.parameters[index].name),
                    .signedness = signature.parameter_signedness[index],
                },
                session,
                output
            );
        }
        auto const& parameter = function.parameters[index];
        if (!has_final_recur &&
            fixed_array_parameter_owns_record_storage(state.source_type_names.at(parameter.name), context) &&
            !seed_local_cleanup_plans(parameter.name, function.line, context, session, diagnostics, output)) {
            return;
        }
        seed_bound_dynamic_array_parameter_cleanup_owner(
            function.parameters[index].name,
            state.source_type_names.at(function.parameters[index].name),
            context,
            session
        );
    }
    if (semantic_result && signature.symbol_name == "main") {
        if (auto plan = plan_async_main(function, *semantic_result, context.lowering)) {
            if (!emit_async_main(function, *plan, context, session, diagnostics, output)) {
                if (!diagnostics.has_errors()) {
                    diagnostics.error(function.line, "unable to lower scalar async main continuation");
                }
                return;
            }
            finish_function_emission(state, result, consumed_descriptor_finalization_plans, output);
            return;
        }
    }
    prescan_runtime_indexed_member_cleanup_readiness(function.body_statements, context, state);
    [[maybe_unused]] auto function_scope = DeferredCleanupScope {state};

    auto body_statement_pointers = statement_pointers_for(function.body_statements);
    if (signature.return_type == "void" && has_final_recur) {
        if (function.body_statements.size() > 1) {
            auto prefix_statements = std::span<syntax::StatementSyntax const*> {
                body_statement_pointers.data(),
                body_statement_pointers.size() - 1,
            };
            auto prefix_flow = lower_unit_statement_block(
                prefix_statements,
                context,
                session,
                diagnostics,
                output
            );
            if (prefix_flow == StatementFlow::failed) {
                return;
            }
            if (terminates_current_block(prefix_flow)) {
                diagnostics.error(
                    function.body_statements.back().line,
                    "lowering does not yet support recurrence after a terminating Unit statement"
                );
                return;
            }
        }

        auto const& final_statement = function.body_statements.back();
        auto return_source_type_name = signature.source_return_type_name.empty()
            ? std::optional<std::string_view> {}
            : std::optional<std::string_view> {signature.source_return_type_name};
        auto flow = StatementFlow::failed;
        if (final_statement.kind == syntax::StatementKind::recur_statement) {
            flow = lower_direct_final_recur_statement(
                final_statement,
                function,
                signature,
                context,
                session,
                diagnostics,
                output,
                recur_backedge_incomings
            ) ? StatementFlow::terminated : StatementFlow::failed;
        } else if (final_statement.kind == syntax::StatementKind::switch_statement) {
            flow = lower_final_recur_switch_statement(
                final_statement,
                function,
                signature,
                return_source_type_name,
                context,
                session,
                diagnostics,
                output,
                recur_backedge_incomings
            );
        } else if (final_statement.kind == syntax::StatementKind::if_statement) {
            flow = lower_final_recur_if_statement(
                final_statement,
                function,
                signature,
                return_source_type_name,
                context,
                session,
                diagnostics,
                output,
                recur_backedge_incomings
            );
        } else if (final_statement.kind == syntax::StatementKind::unsafe_statement) {
            flow = lower_final_recur_unsafe_statement(
                final_statement,
                function,
                signature,
                return_source_type_name,
                context,
                session,
                diagnostics,
                output,
                recur_backedge_incomings
            );
        }
        if (flow != StatementFlow::terminated ||
            !emit_recur_backedge(
                function,
                signature,
                recur_backedge_incomings,
                session,
                diagnostics,
                output
            )) {
            return;
        }
        finish_function_emission(state, result, consumed_descriptor_finalization_plans, output);
        return;
    }

    if (signature.return_type == "void") {
        auto flow = lower_unit_statement_block(function.body_statements, context, session, diagnostics, output);
        if (flow == StatementFlow::failed) {
            return;
        }

        if (flow == StatementFlow::falls_through) {
            if (!emit_function_return_cleanup(context, session, diagnostics, output)) {
                return;
            }
            output << "  ret void\n";
        }
        finish_function_emission(state, result, consumed_descriptor_finalization_plans, output);
        return;
    }

    auto const* expression = static_cast<syntax::ExpressionSyntax const*>(nullptr);
    auto lowered_final_statement = std::optional<LoweredExpression> {};
    auto return_source_type_name = signature.source_return_type_name.empty()
        ? std::optional<std::string_view> {}
        : std::optional<std::string_view> {signature.source_return_type_name};
    auto attempted_final_control_flow = false;
    auto final_statement_line = function.line;
    auto final_control_flow_diagnostic_count = std::size_t {0};
    auto leading_statement_flow = StatementFlow::falls_through;
    auto propagate_leading_statement_flow = [&leading_statement_flow](StatementFlow flow) -> bool {
        if (flow == StatementFlow::failed) {
            return false;
        }
        if (terminates_current_block(flow)) {
            leading_statement_flow = flow;
        }
        return true;
    };
    for (auto index = std::size_t {0}; index < function.body_statements.size(); ++index) {
        auto const& statement = function.body_statements[index];
        auto is_last_statement = index + 1 == function.body_statements.size();
        auto tail_scope = SiblingStatementTailScope {
            session.state,
            statement_pointer_span(body_statement_pointers),
            index,
        };
        auto function_tail_scope = FunctionStatementTailScope {
            session.state,
            statement_pointer_span(body_statement_pointers),
            index,
        };
        if (terminates_current_block(leading_statement_flow)) {
            diagnostics.error(
                statement.line,
                "lowering does not yet support statements after a terminating non-Unit statement"
            );
            return;
        }
        if (!is_last_statement && statement.kind == syntax::StatementKind::let_binding) {
            if (statement.expression.kind == syntax::ExpressionKind::thread ||
                statement.expression.kind == syntax::ExpressionKind::task) {
                if (!lower_let_statement(
                        statement,
                        std::string(concurrency_handle_llvm_type()),
                        IntegerSignedness::not_integer,
                        context,
                        session,
                        diagnostics,
                        output
                    )) {
                    return;
                }
                continue;
            }
            auto type = infer_unit_binding_type(statement, context, session.state, session.semantics);
            if (!type.has_value()) {
                if (!statement.annotated_type.name.empty()) {
                    if (!lower_let_statement(
                            statement,
                            "",
                            IntegerSignedness::not_integer,
                            context,
                            session,
                            diagnostics,
                            output
                        )) {
                        preserve_function_emission_metadata(
                            state,
                            result,
                            consumed_descriptor_finalization_plans
                        );
                        return;
                    }
                    continue;
                } else if (is_concurrency_expression(statement.expression)) {
                    diagnostics.error(
                        statement.line,
                        "lowering does not yet support " +
                            concurrency_expression_name(statement.expression) + " expressions"
                    );
                } else {
                    diagnostics.error(
                        statement.line,
                        append_ternary_source_type_mismatch_detail(
                            append_generic_record_constructor_inference_detail(
                                "lowering does not yet support this let binding",
                                statement.expression,
                                context,
                                session
                            ),
                            statement.expression,
                            context,
                            session
                        )
                    );
                }
                return;
            }
            if (!lower_let_statement(
                    statement,
                    type->type,
                    type->signedness,
                    context,
                    session,
                    diagnostics,
                    output
                )) {
                preserve_function_emission_metadata(
                    state,
                    result,
                    consumed_descriptor_finalization_plans
                );
                return;
            }
            continue;
        }
        if (!is_last_statement && statement.kind == syntax::StatementKind::var_binding) {
            if (!lower_var_statement(
                    statement,
                    signature.return_type,
                    signature.return_signedness,
                    context,
                    session,
                    diagnostics,
                    output
                )) {
                preserve_function_emission_metadata(
                    state,
                    result,
                    consumed_descriptor_finalization_plans
                );
                return;
            }
            continue;
        }
        if (!is_last_statement && statement.kind == syntax::StatementKind::assignment_statement) {
            if (!lower_assignment_statement(
                    statement,
                    context,
                    session,
                    diagnostics,
                    output
                )) {
                return;
            }
            continue;
        }
        if (statement.kind == syntax::StatementKind::defer_statement) {
            if (!record_deferred_cleanup(statement, session, diagnostics)) {
                return;
            }
            continue;
        }
        if (!is_last_statement && statement.kind == syntax::StatementKind::while_statement) {
            if (!lower_while_statement(statement, context, session, diagnostics, output)) {
                return;
            }
            continue;
        }
        if (!is_last_statement && statement.kind == syntax::StatementKind::repeat_statement) {
            if (!propagate_leading_statement_flow(
                    lower_function_repeat_statement(statement, context, session, diagnostics, output)
                )) {
                return;
            }
            continue;
        }
        if (!is_last_statement && statement.kind == syntax::StatementKind::for_statement) {
            if (!propagate_leading_statement_flow(
                    lower_function_for_statement(statement, context, session, diagnostics, output)
                )) {
                return;
            }
            continue;
        }
        if (!is_last_statement && statement.kind == syntax::StatementKind::unsafe_statement) {
            if (!propagate_leading_statement_flow(
                    lower_function_unsafe_statement(statement, context, session, diagnostics, output)
                )) {
                return;
            }
            continue;
        }
        if (!is_last_statement && statement.kind == syntax::StatementKind::expression_statement &&
            statement.expression.kind == syntax::ExpressionKind::call) {
            if (!lower_call_statement(statement, context, session, diagnostics, output)) {
                return;
            }
            continue;
        }
        if (statement.kind == syntax::StatementKind::guard_statement) {
            if (!propagate_leading_statement_flow(lower_guard_statement(
                    statement,
                    signature.return_type,
                    signature.return_signedness,
                    return_source_type_name,
                    context,
                    session,
                    diagnostics,
                    output
                ))) {
                return;
            }
            continue;
        }
        if (!is_last_statement && statement.kind == syntax::StatementKind::if_statement) {
            if (!propagate_leading_statement_flow(lower_nonvoid_if_statement(
                    statement,
                    signature.return_type,
                    signature.return_signedness,
                    return_source_type_name,
                    context,
                    session,
                    diagnostics,
                    output
                ))) {
                return;
            }
            continue;
        }
        if (!is_last_statement && statement.kind == syntax::StatementKind::switch_statement) {
            if (!propagate_leading_statement_flow(lower_nonvoid_switch_statement(
                    statement,
                    signature.return_type,
                    signature.return_signedness,
                    return_source_type_name,
                    context,
                    session,
                    diagnostics,
                    output
                ))) {
                return;
            }
            continue;
        }

        if (is_last_statement) {
            if (statement.kind == syntax::StatementKind::recur_statement) {
                if (!lower_direct_final_recur_statement(
                        statement,
                        function,
                        signature,
                        context,
                        session,
                        diagnostics,
                        output,
                        recur_backedge_incomings
                    )) {
                    return;
                }
                if (!emit_recur_backedge(
                        function,
                        signature,
                        recur_backedge_incomings,
                        session,
                        diagnostics,
                        output
                    )) {
                    return;
                }
                finish_function_emission(state, result, consumed_descriptor_finalization_plans, output);
                return;
            }
            if (statement.kind == syntax::StatementKind::switch_statement && final_switch_recur_count > 0) {
                auto flow = lower_final_recur_switch_statement(
                    statement,
                    function,
                    signature,
                    return_source_type_name,
                    context,
                    session,
                    diagnostics,
                    output,
                    recur_backedge_incomings
                );
                if (flow != StatementFlow::terminated) {
                    return;
                }
                if (!emit_recur_backedge(
                        function,
                        signature,
                        recur_backedge_incomings,
                        session,
                        diagnostics,
                        output
                    )) {
                    return;
                }
                finish_function_emission(state, result, consumed_descriptor_finalization_plans, output);
                return;
            }
            if (statement.kind == syntax::StatementKind::if_statement && final_if_recur_count > 0) {
                auto flow = lower_final_recur_if_statement(
                    statement,
                    function,
                    signature,
                    return_source_type_name,
                    context,
                    session,
                    diagnostics,
                    output,
                    recur_backedge_incomings
                );
                if (flow != StatementFlow::terminated) {
                    return;
                }
                if (!emit_recur_backedge(
                        function,
                        signature,
                        recur_backedge_incomings,
                        session,
                        diagnostics,
                        output
                    )) {
                    return;
                }
                finish_function_emission(state, result, consumed_descriptor_finalization_plans, output);
                return;
            }
            if (statement.kind == syntax::StatementKind::unsafe_statement && final_unsafe_recur_count > 0) {
                auto flow = lower_final_recur_unsafe_statement(
                    statement,
                    function,
                    signature,
                    return_source_type_name,
                    context,
                    session,
                    diagnostics,
                    output,
                    recur_backedge_incomings
                );
                if (flow != StatementFlow::terminated) {
                    return;
                }
                if (!emit_recur_backedge(
                        function,
                        signature,
                        recur_backedge_incomings,
                        session,
                        diagnostics,
                        output
                    )) {
                    return;
                }
                finish_function_emission(state, result, consumed_descriptor_finalization_plans, output);
                return;
            }
            if (statement.kind == syntax::StatementKind::repeat_statement) {
                auto flow = lower_function_repeat_statement(
                    statement,
                    context,
                    session,
                    diagnostics,
                    output
                );
                if (flow == StatementFlow::failed) {
                    return;
                }
                if (flow != StatementFlow::returns_from_function) {
                    diagnostics.error(
                        statement.line,
                        "final repeat statement in a non-Unit function must return from every path"
                    );
                    return;
                }
                finish_function_emission(state, result, consumed_descriptor_finalization_plans, output);
                return;
            }
            if (statement.kind == syntax::StatementKind::unsafe_statement) {
                if (statement_block_returns_from_function_on_every_path(statement.nested_statements)) {
                    auto flow = lower_function_unsafe_statement(
                        statement,
                        context,
                        session,
                        diagnostics,
                        output
                    );
                    if (flow == StatementFlow::failed) {
                        return;
                    }
                    if (flow != StatementFlow::returns_from_function) {
                        diagnostics.error(
                            statement.line,
                            "final unsafe block in a non-Unit function must return from every path"
                        );
                        return;
                    }
                    finish_function_emission(state, result, consumed_descriptor_finalization_plans, output);
                    return;
                }

                auto const diagnostic_count = diagnostics.entries().size();
                auto const* final_unsafe_expression = statement.nested_statements.empty()
                    ? nullptr
                    : value_expression_for(statement.nested_statements.back());
                auto binding_scope = BranchBindingScope(state);
                lowered_final_statement = lower_value_statement_block(
                    statement.nested_statements,
                    signature.return_type,
                    signature.return_signedness,
                    context,
                    session,
                    diagnostics,
                    output,
                    lower_final_control_flow_statement,
                    lower_unit_deferred_cleanup_block,
                    return_source_type_name
                );
                if (!lowered_final_statement.has_value()) {
                    if (diagnostics.entries().size() == diagnostic_count) {
                        diagnostics.error(
                            statement.line,
                            append_expression_lowering_failure(
                                "lowering does not yet support this final unsafe block value",
                                failures.expression
                            )
                        );
                    }
                    return;
                }
                if (final_unsafe_expression != nullptr) {
                    release_returned_dynamic_array_local_cleanup(
                        *final_unsafe_expression,
                        return_source_type_name,
                        session.semantics,
                        context.lowering,
                        context.options,
                        state
                    );
                    release_returned_choice_dynamic_array_payload_cleanup(
                        *final_unsafe_expression,
                        return_source_type_name,
                        context.lowering,
                        state
                    );
                }
                binding_scope.commit_ownership_transfers(state.ownership_transfers);
                break;
            }
            if (statement.kind == syntax::StatementKind::if_statement ||
                statement.kind == syntax::StatementKind::switch_statement) {
                attempted_final_control_flow = true;
                final_statement_line = statement.line;
                final_control_flow_diagnostic_count = diagnostics.entries().size();
                lowered_final_statement = lower_final_control_flow_statement(
                    statement,
                    signature.return_type,
                    signature.return_signedness,
                    context,
                    session,
                    diagnostics,
                    output,
                    return_source_type_name
                );
                break;
            }
            expression = value_expression_for(statement);
            break;
        }

        diagnostics.error(statement.line, "lowering does not yet support this statement");
        return;
    }

    if (attempted_final_control_flow && !lowered_final_statement.has_value()) {
        if (diagnostics.entries().size() == final_control_flow_diagnostic_count) {
            if (failures.expression.reason == ExpressionLoweringFailureReason::use_after_move) {
                diagnostics.error(final_statement_line, expression_lowering_failure_detail(failures.expression));
                return;
            }
            diagnostics.error(
                final_statement_line,
                append_control_flow_lowering_failure(
                    "lowering does not yet support this final control-flow statement",
                    failures.control_flow
                )
            );
        }
        return;
    }

    if (!lowered_final_statement.has_value() && expression == nullptr) {
        diagnostics.error(
            function.line,
            "lowering requires supported leading statements followed by a return or final expression"
        );
        return;
    }

    auto lowered = std::move(lowered_final_statement);
    auto tail_call_output = std::ostringstream {};
    if (!lowered.has_value()) {
        if (auto diagnostic = owned_aggregate_projection_return_diagnostic(
                *expression,
                context.lowering,
                context,
                session.state
            ); !diagnostic.empty()) {
            auto const is_use_after_move = diagnostic.starts_with("use after move");
            auto rendered_diagnostic = diagnostic;
            record_expression_lowering_failure(
                failures,
                is_use_after_move
                    ? ExpressionLoweringFailureReason::use_after_move
                    : ExpressionLoweringFailureReason::unsupported_expression,
                std::move(diagnostic)
            );
            diagnostics.error(
                expression->line,
                is_use_after_move
                    ? rendered_diagnostic
                    : append_expression_lowering_failure(
                        "lowering does not yet support this return expression",
                        failures.expression
                    )
            );
            preserve_function_emission_metadata(
                state,
                result,
                consumed_descriptor_finalization_plans
            );
            return;
        }
        auto& expression_output = expression->is_tail_call ? tail_call_output : output;
        lowered = lower_expression(
            *expression,
            signature.return_type,
            signature.return_signedness,
            context,
            session,
            expression_output,
            return_source_type_name
        );
    }
    if (!lowered.has_value()) {
        if (expression != nullptr && is_thread_join_expression(*expression, session.state)) {
            diagnostics.error(
                expression->line,
                "lowering does not yet support thread join expressions"
            );
            return;
        }
        if (failures.expression.reason == ExpressionLoweringFailureReason::use_after_move) {
            diagnostics.error(
                expression != nullptr ? expression->line : function.line,
                expression_lowering_failure_detail(failures.expression)
            );
            preserve_function_emission_metadata(
                state,
                result,
                consumed_descriptor_finalization_plans
            );
            return;
        }
        diagnostics.error(
            expression != nullptr ? expression->line : function.line,
            append_expression_lowering_failure(
                "lowering does not yet support this return expression",
                failures.expression
            )
        );
        preserve_function_emission_metadata(
            state,
            result,
            consumed_descriptor_finalization_plans
        );
        return;
    }

    if (expression != nullptr) {
        release_returned_dynamic_array_local_cleanup(
            *expression,
            return_source_type_name,
            session.semantics,
            context.lowering,
            context.options,
            session.state
        );
        release_returned_choice_dynamic_array_payload_cleanup(
            *expression,
            return_source_type_name,
            context.lowering,
            session.state
        );
    }
    if (expression != nullptr && expression->is_tail_call) {
        if (!emit_tail_call_after_function_return_cleanup(
                expression->line,
                tail_call_output,
                context,
                session,
                diagnostics,
                output
            )) {
            return;
        }
    } else if (!emit_function_return_cleanup(context, session, diagnostics, output)) {
        return;
    }
    emit_lowered_function_return(
        *lowered,
        expression != nullptr && expression->is_tail_call,
        session,
        output
    );
    finish_function_emission(state, result, consumed_descriptor_finalization_plans, output);
}

}  // namespace

auto emit_owned_local_cleanups_for_names(
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output,
    std::vector<std::string> const& owner_names
) -> bool {
    for (auto const& owner_name : owner_names) {
        auto const filtered_owner = std::vector<std::string> {owner_name};
        if (!emit_local_dynamic_array_cleanups_for_names(
                context,
                session,
                output,
                filtered_owner
            ) ||
            !emit_owned_cleanup_record_local_cleanups_impl(
                context,
                session,
                output,
                &filtered_owner
            ) ||
            !emit_owned_cleanup_fixed_array_local_cleanups_impl(
                context,
                session,
                output,
                &filtered_owner
            ) ||
            !emit_choice_dynamic_array_payload_cleanups_for_names(
                context,
                session,
                output,
                filtered_owner
            ) ||
            !emit_maybe_dynamic_array_payload_cleanups_for_names(
                context,
                session,
                output,
                filtered_owner
            )) {
            return false;
        }
    }
    return true;
}

auto emit_function_return_cleanup_for_expression(
    syntax::ExpressionSyntax const& expression,
    std::optional<std::string_view> return_source_type_name,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> bool {
    release_returned_dynamic_array_local_cleanup(
        expression,
        return_source_type_name,
        session.semantics,
        context.lowering,
        context.options,
        session.state
    );
    release_returned_choice_dynamic_array_payload_cleanup(
        expression,
        return_source_type_name,
        context.lowering,
        session.state
    );
    return emit_function_return_cleanup(context, session, diagnostics, output);
}

auto lower_enclosing_function_return_statement(
    syntax::StatementSyntax const& statement,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow {
    if (session.enclosing_signature == nullptr) {
        diagnostics.error(statement.line, "return lowering requires an enclosing function signature");
        return StatementFlow::failed;
    }

    auto const& signature = *session.enclosing_signature;
    auto source_return_type_name = signature.source_return_type_name.empty()
        ? std::optional<std::string_view> {}
        : std::optional<std::string_view> {signature.source_return_type_name};
    return lower_guard_return_statement(
        statement,
        signature.return_type,
        signature.return_signedness,
        source_return_type_name,
        context,
        session,
        diagnostics,
        output
    );
}

auto lower_unit_deferred_cleanup_block(
    std::vector<syntax::StatementSyntax const*> const& statements,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow {
    return lower_unit_statement_block(statements, context, session, diagnostics, output);
}

auto emit_function_with_metadata(
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    LoweringContext const& lowering_context,
    StringConstantTable const& string_constants,
    semantics::SemanticAnalysisResult const& semantic_result,
    diagnostics::DiagnosticBag& diagnostics,
    LlvmIrEmissionOptions const& options
) -> FunctionEmissionResult {
    auto output = std::ostringstream {};
    auto context = EmissionContext {
        .lowering = lowering_context,
        .string_constants = string_constants,
        .options = options,
    };
    auto result = FunctionEmissionResult {};
    result.function_symbol_name = signature.symbol_name;
    auto state = FunctionLoweringState {};
    auto header = std::ostringstream {};
    emit_function_body(
        function,
        signature,
        context,
        &semantic_result,
        diagnostics,
        state,
        header,
        output,
        &result,
        &result.consumed_descriptor_finalization_plans
    );
    for (auto const& allocation : state.function_entry_allocations) {
        header << allocation;
    }
    result.ir_text = std::move(header).str();
    result.ir_text += output.view();
    return result;
}

auto emit_function(
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    LoweringContext const& lowering_context,
    StringConstantTable const& string_constants,
    semantics::SemanticAnalysisResult const& semantic_result,
    diagnostics::DiagnosticBag& diagnostics,
    LlvmIrEmissionOptions const& options
) -> std::string {
    return emit_function_with_metadata(
        function,
        signature,
        lowering_context,
        string_constants,
        semantic_result,
        diagnostics,
        options
    ).ir_text;
}

auto emit_function(
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    LoweringContext const& lowering_context,
    StringConstantTable const& string_constants,
    diagnostics::DiagnosticBag& diagnostics,
    LlvmIrEmissionOptions const& options
) -> std::string {
    auto semantic_result = semantics::SemanticAnalysisResult {};
    return emit_function(
        function,
        signature,
        lowering_context,
        string_constants,
        semantic_result,
        diagnostics,
        options
    );
}

}  // namespace orison::lowering
