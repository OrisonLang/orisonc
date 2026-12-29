#pragma once

#include "orison/diagnostics/diagnostic_bag.hpp"
#include "orison/lowering/addressable_binding.hpp"
#include "orison/lowering/aggregate_path.hpp"
#include "orison/lowering/branch_binding_scope.hpp"
#include "orison/lowering/consumed_descriptor_finalization.hpp"
#include "orison/lowering/conditional_plan.hpp"
#include "orison/lowering/dynamic_array_cleanup_plan.hpp"
#include "orison/lowering/dynamic_array_runtime.hpp"
#include "orison/lowering/expression_emitter.hpp"
#include "orison/lowering/fixed_array_bounds.hpp"
#include "orison/lowering/function_lowering_session.hpp"
#include "orison/lowering/function_return_lowering.hpp"
#include "orison/lowering/llvm_cfg.hpp"
#include "orison/lowering/llvm_names.hpp"
#include "orison/lowering/lowered_value.hpp"
#include "orison/lowering/loop_lowering_support.hpp"
#include "orison/lowering/lowering_emission_context.hpp"
#include "orison/lowering/lowering_diagnostics.hpp"
#include "orison/lowering/ownership_transfer.hpp"
#include "orison/lowering/returned_aggregate_cleanup.hpp"
#include "orison/lowering/runtime_index_expression.hpp"
#include "orison/lowering/source_type_queries.hpp"
#include "orison/lowering/statement_emitter.hpp"
#include "orison/lowering/type_lowering.hpp"
#include "orison/semantics/drop_model.hpp"
#include "orison/syntax/module_parser.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace orison::lowering {

inline constexpr std::size_t fixed_array_iteration_threshold = 64;

auto temporary_array_item_uses_are_scalar(
    syntax::StatementSyntax const& statement,
    LoweringEmissionContext const& context,
    FunctionLoweringState const& state
) -> bool;

auto integer_literal_array_initializer(
    std::vector<syntax::ExpressionSyntax> const& elements,
    LoweredType const& type
) -> std::optional<std::string>;

struct ForLoopBlockPlan {
    std::string exit_block;
    std::vector<std::string> iteration_blocks;
};

auto plan_for_loop_blocks(FunctionLoweringState& state, std::size_t iteration_count)
    -> ForLoopBlockPlan;

auto next_for_iteration_target(ForLoopBlockPlan const& plan, std::size_t index)
    -> std::string const&;

inline auto dynamic_sequence_for_lowering_enabled(
    DynamicSequenceSourceType const& sequence,
    LlvmIrEmissionOptions const& options
) -> bool {
    return sequence.kind != DynamicSequenceKind::dynamic_array ||
        options.enable_dynamic_array_for_lowering;
}

inline auto emit_view_descriptor_field_projection(
    std::string_view result_name,
    std::string_view descriptor_value_name,
    std::size_t field_index
) -> std::string {
    auto output = std::ostringstream {};
    output << "  " << result_name << " = extractvalue ";
    output << view_descriptor_llvm_type() << " " << descriptor_value_name;
    output << ", " << field_index << "\n";
    return output.str();
}

inline auto expression_references_name(
    syntax::ExpressionSyntax const& expression,
    std::string_view name
) -> bool;

inline auto statement_references_name(
    syntax::StatementSyntax const& statement,
    std::string_view name
) -> bool;

inline auto expression_references_name(
    syntax::ExpressionSyntax const& expression,
    std::string_view name
) -> bool {
    if (expression.kind == syntax::ExpressionKind::name && expression.text == name) {
        return true;
    }
    for (auto const& argument : expression.arguments) {
        if (expression_references_name(argument, name)) {
            return true;
        }
    }
    for (auto const& nested_statement : expression.nested_statements) {
        if (nested_statement != nullptr && statement_references_name(*nested_statement, name)) {
            return true;
        }
    }
    if (expression.left != nullptr && expression_references_name(*expression.left, name)) {
        return true;
    }
    if (expression.right != nullptr && expression_references_name(*expression.right, name)) {
        return true;
    }
    if (expression.alternate != nullptr && expression_references_name(*expression.alternate, name)) {
        return true;
    }
    return false;
}

inline auto statement_references_name(
    syntax::StatementSyntax const& statement,
    std::string_view name
) -> bool {
    if (statement.name == name) {
        return true;
    }
    if (expression_references_name(statement.assignment_target, name) ||
        expression_references_name(statement.expression, name)) {
        return true;
    }
    for (auto const& nested_statement : statement.nested_statements) {
        if (statement_references_name(nested_statement, name)) {
            return true;
        }
    }
    for (auto const& alternate_statement : statement.alternate_statements) {
        if (statement_references_name(alternate_statement, name)) {
            return true;
        }
    }
    for (auto const& switch_case : statement.switch_cases) {
        if (expression_references_name(switch_case.pattern, name)) {
            return true;
        }
        for (auto const& case_statement : switch_case.statements) {
            if (case_statement != nullptr && statement_references_name(*case_statement, name)) {
                return true;
            }
        }
    }
    return false;
}

inline auto later_sibling_statement_references_name(
    FunctionLoweringState const& state,
    std::string_view name
) -> bool {
    for (auto const* statement : state.sibling_statements_after_current) {
        if (statement != nullptr && statement_references_name(*statement, name)) {
            return true;
        }
    }
    for (auto const* statement : state.function_statements_after_current) {
        if (statement != nullptr && statement_references_name(*statement, name)) {
            return true;
        }
    }
    return false;
}

inline auto computed_dynamic_array_has_lowered_local_cleanup_plan(
    std::string_view cleanup_owner_name,
    std::string_view source_type_name,
    FunctionLoweringState const& state
) -> bool {
    for (auto const& cleanup_plan : state.dynamic_array_local_cleanup_plans) {
        if (cleanup_plan.owner_name == cleanup_owner_name &&
            cleanup_plan.source_type_name == source_type_name &&
            cleanup_plan.descriptor_storage_status ==
                DynamicArrayDescriptorStorageStatus::lowered_local_descriptor) {
            return true;
        }
    }
    return false;
}

inline auto computed_dynamic_array_local_cleanup_context_allows_insertion(
    FunctionLoweringState const& state
) -> bool {
    return state.loop_targets.empty();
}

inline auto computed_dynamic_array_local_cleanup_call_insertion_enabled(
    std::string_view cleanup_owner_name,
    std::string_view source_type_name,
    FunctionLoweringState const& state,
    LlvmIrEmissionOptions const& options
) -> bool {
    return options.enable_dynamic_array_cleanup_emission &&
        options.enable_computed_dynamic_array_local_cleanup_call_insertion &&
        computed_dynamic_array_local_cleanup_context_allows_insertion(state) &&
        computed_dynamic_array_has_lowered_local_cleanup_plan(cleanup_owner_name, source_type_name, state) &&
        !later_sibling_statement_references_name(state, cleanup_owner_name);
}

inline auto computed_dynamic_array_local_cleanup_call_insertion_blocked_reason(
    std::string_view cleanup_owner_name,
    std::string_view source_type_name,
    FunctionLoweringState const& state,
    LlvmIrEmissionOptions const& options
) -> std::string {
    if (!options.enable_dynamic_array_cleanup_emission ||
        !options.enable_computed_dynamic_array_local_cleanup_call_insertion ||
        !computed_dynamic_array_has_lowered_local_cleanup_plan(cleanup_owner_name, source_type_name, state)) {
        return {};
    }
    if (!computed_dynamic_array_local_cleanup_context_allows_insertion(state)) {
        return "active loop body";
    }
    if (later_sibling_statement_references_name(state, cleanup_owner_name)) {
        return "later owner use";
    }
    return {};
}

inline void consume_computed_dynamic_array_local_cleanup_plan(
    FunctionLoweringState& state,
    std::string_view cleanup_owner_name,
    [[maybe_unused]] std::string_view source_type_name
) {
    for (auto cleanup_plan = state.dynamic_array_local_cleanup_plans.begin();
         cleanup_plan != state.dynamic_array_local_cleanup_plans.end();) {
        if (cleanup_plan->owner_name == cleanup_owner_name &&
            cleanup_plan->descriptor_storage_status ==
                DynamicArrayDescriptorStorageStatus::lowered_local_descriptor) {
            cleanup_plan = state.dynamic_array_local_cleanup_plans.erase(cleanup_plan);
            continue;
        }
        ++cleanup_plan;
    }
}

inline auto computed_dynamic_array_element_owned_cleanup_symbol_name(
    std::string_view cleanup_owner_name,
    std::string_view element_source_type_name,
    LlvmIrEmissionOptions const& options
) -> std::optional<std::string> {
    auto expected_owner_name = std::string {cleanup_owner_name} + ".element";
    for (auto const& authorization : options.semantic_owned_cleanup_lowering_authorizations) {
        if (authorization.authorized &&
            authorization.site.owner_name == expected_owner_name &&
            authorization.site.source_type_name == element_source_type_name &&
            !authorization.site.abi_symbol_name.empty()) {
            return authorization.site.abi_symbol_name;
        }
    }
    for (auto const& authorization : options.semantic_owned_cleanup_lowering_authorizations) {
        if (authorization.authorized &&
            authorization.site.owner_name.ends_with(".element") &&
            authorization.site.source_type_name == element_source_type_name &&
            !authorization.site.abi_symbol_name.empty()) {
            return authorization.site.abi_symbol_name;
        }
    }
    return std::nullopt;
}

inline auto computed_dynamic_array_owned_cleanup_label_prefix(std::string_view name_prefix) -> std::string {
    auto label_prefix = std::string {name_prefix};
    if (!label_prefix.empty() && label_prefix.front() == '%') {
        label_prefix.erase(label_prefix.begin());
    }
    return label_prefix;
}

inline auto runtime_index_aggregate_root_name(std::string_view owner_name) -> std::optional<std::string> {
    auto const member_separator = owner_name.find('.');
    auto const index_separator = owner_name.find('[');
    auto separator = std::min(member_separator, index_separator);
    if (separator == std::string_view::npos) {
        separator = owner_name.size();
    }
    if (separator == 0) {
        return std::nullopt;
    }
    return std::string {owner_name.substr(0, separator)};
}

struct RuntimeIndexAggregateDescriptorProjectionPlan {
    std::string root_name;
    std::string root_storage;
    std::string root_source_type_name;
    AggregatePath aggregate_path;
};

using RuntimeIndexExpressionValues = std::unordered_map<std::string, std::string>;

inline auto plan_runtime_index_aggregate_descriptor_projection(
    syntax::ExpressionSyntax const& expression,
    std::string_view owner_name,
    FunctionLoweringSession const& session
) -> std::optional<RuntimeIndexAggregateDescriptorProjectionPlan> {
    auto aggregate_path = collect_aggregate_path(expression);
    if (aggregate_path.base_expression == nullptr || aggregate_path.steps.empty()) {
        return std::nullopt;
    }

    auto root_name = std::optional<std::string> {};
    if (aggregate_path.base_expression->kind == syntax::ExpressionKind::name) {
        root_name = aggregate_path.base_expression->text;
    } else {
        root_name = runtime_index_aggregate_root_name(owner_name);
    }
    if (!root_name.has_value()) {
        return std::nullopt;
    }

    auto root_storage = named_aggregate_storage_for_name(*root_name, session.state);
    if (!root_storage.has_value() || !root_storage->source_type_name.has_value()) {
        return std::nullopt;
    }
    return RuntimeIndexAggregateDescriptorProjectionPlan {
        .root_name = std::move(*root_name),
        .root_storage = root_storage->storage,
        .root_source_type_name = *root_storage->source_type_name,
        .aggregate_path = std::move(aggregate_path),
    };
}

inline auto emit_runtime_index_aggregate_descriptor_projection(
    RuntimeIndexAggregateDescriptorProjectionPlan const& plan,
    std::string_view expected_source_type_name,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output,
    RuntimeIndexExpressionValues* shared_index_values = nullptr
) -> std::optional<std::string> {
    auto cursor = initialize_aggregate_path_cursor(
        plan.root_storage,
        plan.root_source_type_name,
        context.lowering
    );
    if (!cursor.has_value()) {
        return std::nullopt;
    }

    for (auto const& step : plan.aggregate_path.steps) {
        if (step.kind == AggregatePathStepKind::member) {
            auto result = advance_aggregate_path_member_with_temporary(
                *cursor,
                step.field_name,
                context.lowering,
                session.state.next_temporary_index,
                output
            );
            if (result.error != AggregatePathError::none) {
                return std::nullopt;
            }
            continue;
        }
        if (step.index_expression == nullptr) {
            return std::nullopt;
        }
        auto array_type = parse_llvm_array_type(cursor->llvm_type_name);
        if (!array_type.has_value()) {
            return std::nullopt;
        }

        auto index_value = std::string {};
        if (auto index_text = decimal_integer_literal_text(*step.index_expression)) {
            index_value = std::string {*index_text};
        } else {
            auto const index_key = runtime_index_expression_key(*step.index_expression);
            if (shared_index_values != nullptr) {
                auto const shared_index = shared_index_values->find(index_key);
                if (shared_index != shared_index_values->end()) {
                    index_value = shared_index->second;
                }
            }
            if (index_value.empty()) {
                auto lowered_index = lower_expression(
                    *step.index_expression,
                    "i64",
                    IntegerSignedness::unsigned_integer,
                    context,
                    session,
                    output
                );
                if (!lowered_index.has_value()) {
                    return std::nullopt;
                }
                index_value = lowered_index->value;
                if (shared_index_values != nullptr) {
                    shared_index_values->emplace(index_key, index_value);
                }
            }
            emit_fixed_array_runtime_index_bounds_check(
                "computed_dynamic_array_runtime_aggregate_index",
                index_value,
                array_type->length,
                session,
                output
            );
        }

        auto result = advance_aggregate_path_index_with_temporary(
            *cursor,
            std::move(index_value),
            context.lowering,
            session.state.next_temporary_index,
            output
        );
        if (result.error != AggregatePathError::none) {
            return std::nullopt;
        }
    }

    if (cursor->source_type_name != expected_source_type_name) {
        return std::nullopt;
    }
    return cursor->pointer;
}

inline auto lower_named_runtime_index_aggregate_descriptor_storage(
    syntax::ExpressionSyntax const& expression,
    std::string_view owner_name,
    std::string_view expected_source_type_name,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output,
    RuntimeIndexExpressionValues* shared_index_values = nullptr
) -> std::optional<std::string> {
    auto projection_plan = plan_runtime_index_aggregate_descriptor_projection(
        expression,
        owner_name,
        session
    );
    if (!projection_plan.has_value()) {
        return std::nullopt;
    }
    return emit_runtime_index_aggregate_descriptor_projection(
        *projection_plan,
        expected_source_type_name,
        context,
        session,
        output,
        shared_index_values
    );
}

inline auto lower_returned_runtime_index_aggregate_descriptor_storage(
    syntax::ExpressionSyntax const& expression,
    std::string_view owner_name,
    std::string_view expected_source_type_name,
    std::size_t source_line,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output
) -> std::optional<std::string> {
    auto aggregate_path = collect_temporary_aggregate_path(expression);
    if (!aggregate_path.has_value() || aggregate_path->base_expression == nullptr) {
        return std::nullopt;
    }

    auto base_source_type = source_type_name_for_expression(
        *aggregate_path->base_expression,
        context.lowering,
        session.state
    );
    if (!base_source_type.has_value()) {
        return std::nullopt;
    }

    auto base_llvm_type = llvm_type_for_source_type_name(*base_source_type, context.lowering);
    if (!base_llvm_type.has_value() || *base_llvm_type == "void") {
        return std::nullopt;
    }

    auto returned_aggregate_member_owner = "returned_aggregate_members." + llvm_identifier_fragment(owner_name);
    auto sibling_paths = collect_returned_aggregate_sibling_projection_paths(
        returned_aggregate_member_owner,
        *base_source_type,
        *base_llvm_type,
        context.lowering
    );
    if (!sibling_paths.has_value()) {
        return std::nullopt;
    }

    auto lowered_base = lower_expression(
        *aggregate_path->base_expression,
        *base_llvm_type,
        IntegerSignedness::not_integer,
        context,
        session,
        output,
        *base_source_type
    );
    if (!lowered_base.has_value()) {
        return std::nullopt;
    }

    auto aggregate_storage = emit_returned_aggregate_materialized_storage(
        owner_name,
        *base_llvm_type,
        lowered_base->value,
        output
    );

    auto projection_plan = RuntimeIndexAggregateDescriptorProjectionPlan {
        .root_name = std::string {owner_name},
        .root_storage = aggregate_storage,
        .root_source_type_name = *base_source_type,
        .aggregate_path = std::move(*aggregate_path),
    };
    auto projected_descriptor_storage = emit_runtime_index_aggregate_descriptor_projection(
        projection_plan,
        expected_source_type_name,
        context,
        session,
        output
    );
    if (!projected_descriptor_storage.has_value()) {
        return std::nullopt;
    }

    auto descriptor_storage_name = move_returned_aggregate_selected_descriptor_to_cleanup_storage(
        owner_name,
        expected_source_type_name,
        *projected_descriptor_storage,
        source_line,
        context,
        session,
        output
    );
    if (!descriptor_storage_name.has_value()) {
        return std::nullopt;
    }

    if (!register_returned_aggregate_sibling_cleanups_and_bindings(
            aggregate_storage,
            *sibling_paths,
            source_line,
            context,
            session,
            output)) {
        return std::nullopt;
    }

    return descriptor_storage_name;
}

inline auto zero_argument_returned_aggregate_projection(
    syntax::ExpressionSyntax const& expression
) -> bool {
    auto aggregate_path = collect_temporary_aggregate_path(expression);
    return aggregate_path.has_value() &&
        aggregate_path->base_expression != nullptr &&
        aggregate_path->base_expression->kind == syntax::ExpressionKind::call &&
        aggregate_path->base_expression->arguments.empty();
}

inline auto seed_runtime_index_aggregate_computed_dynamic_array_descriptor_storage(
    syntax::ExpressionSyntax const& expression,
    std::size_t source_line,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output
) -> bool {
    if (expression.kind != syntax::ExpressionKind::ternary ||
        expression.right == nullptr ||
        expression.alternate == nullptr) {
        return false;
    }

    auto handoff_plan = plan_computed_dynamic_array_iterable_descriptor_handoff(
        expression,
        context.lowering,
        session.state
    );
    if (handoff_plan.ownership_plan.unsupported_reason !=
            ComputedDynamicArrayIterableUnsupportedReason::runtime_aggregate_index ||
        !handoff_plan.runtime_aggregate_single_owner_proven ||
        handoff_plan.handoff_owner_name.empty()) {
        return false;
    }

    auto descriptor_storage = zero_argument_returned_aggregate_projection(*expression.right)
        ? lower_returned_runtime_index_aggregate_descriptor_storage(
              *expression.right,
              handoff_plan.handoff_owner_name,
              handoff_plan.source_type_name,
              source_line,
              context,
              session,
              output
          )
        : lower_named_runtime_index_aggregate_descriptor_storage(
              *expression.right,
              handoff_plan.handoff_owner_name,
              handoff_plan.source_type_name,
              context,
              session,
              output
          );
    if (!descriptor_storage.has_value()) {
        return false;
    }

    auto cleanup_plan = plan_dynamic_array_descriptor_cleanup(
        handoff_plan.handoff_owner_name,
        handoff_plan.source_type_name,
        context.lowering
    );
    if (!cleanup_plan.has_value()) {
        return false;
    }
    cleanup_plan->descriptor_storage_name = std::move(*descriptor_storage);
    cleanup_plan->descriptor_storage_status = DynamicArrayDescriptorStorageStatus::lowered_local_descriptor;
    cleanup_plan->source_line = source_line;
    session.state.dynamic_array_local_cleanup_plans.push_back(std::move(*cleanup_plan));
    return true;
}

inline auto emit_computed_dynamic_array_element_owned_cleanup_walk(
    DynamicArrayConstructionPlan const& plan,
    std::string_view data_pointer_name,
    std::string_view length_name,
    std::string_view name_prefix,
    std::string_view entry_block_name,
    std::string_view owned_cleanup_symbol_name
) -> std::string;

inline auto seed_distinct_owner_computed_dynamic_array_descriptor_storage(
    syntax::ExpressionSyntax const& expression,
    std::string_view source_type_name,
    std::size_t source_line,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output
) -> bool {
    if (expression.kind != syntax::ExpressionKind::ternary ||
        expression.left == nullptr ||
        expression.right == nullptr ||
        expression.alternate == nullptr) {
        return false;
    }

    auto const then_descriptor = plan_dynamic_array_iterable_descriptor(
        *expression.right,
        context.lowering,
        session.state
    );
    auto const else_descriptor = plan_dynamic_array_iterable_descriptor(
        *expression.alternate,
        context.lowering,
        session.state
    );
    auto const runtime_indexed_selection = runtime_indexed_distinct_owner_selection_supported(
        expression,
        context.lowering,
        session.state
    );
    if ((!then_descriptor.can_lower_now || !else_descriptor.can_lower_now) &&
        !runtime_indexed_selection) {
        return false;
    }
    if (then_descriptor.owner_name == else_descriptor.owner_name ||
        then_descriptor.descriptor_storage == else_descriptor.descriptor_storage) {
        return false;
    }
    auto const sequence = dynamic_sequence_source_type(source_type_name);
    if (!sequence.has_value()) {
        return false;
    }
    auto const cleanup_construction_plan = plan_dynamic_array_construction(
        source_type_name,
        0,
        context.lowering
    );
    if (!cleanup_construction_plan.has_value()) {
        return false;
    }
    auto const owner_name = computed_dynamic_array_selected_owner_name(session.state);
    auto cleanup_plan = plan_dynamic_array_descriptor_cleanup(
        owner_name,
        source_type_name,
        context.lowering
    );
    if (!cleanup_plan.has_value()) {
        return false;
    }
    auto element_owned_cleanup_symbol_name = std::optional<std::string> {};
    if (!is_scalar_or_nonowning_source_type(sequence->element_source_type_name)) {
        element_owned_cleanup_symbol_name = computed_dynamic_array_element_owned_cleanup_symbol_name(
            owner_name,
            sequence->element_source_type_name,
            context.options
        );
        if (!element_owned_cleanup_symbol_name.has_value()) {
            return false;
        }
    }

    auto condition = lower_expression(
        *expression.left,
        "i1",
        IntegerSignedness::not_integer,
        context,
        session,
        output
    );
    if (!condition.has_value()) {
        return false;
    }

    auto descriptor_storage = "%" + llvm_identifier_fragment(owner_name) + ".addr";
    output << "  " << descriptor_storage << " = alloca " << dynamic_array_descriptor_llvm_type() << "\n";
    auto const conditional = plan_conditional(
        ConditionalPlanKind::ternary,
        next_llvm_block_index(session.state.next_block_index)
    );
    emit_llvm_conditional_branch(
        output,
        condition->value,
        conditional.then_block,
        conditional.else_block
    );

    {
        auto branch_scope = BranchBindingScope {session.state};
        emit_llvm_block_label(output, conditional.then_block);
        session.state.current_block = conditional.then_block;
        auto then_descriptor_storage = then_descriptor.descriptor_storage;
        auto else_descriptor_storage = else_descriptor.descriptor_storage;
        if (runtime_indexed_selection) {
            auto shared_index_values = RuntimeIndexExpressionValues {};
            auto lowered_then_storage = lower_named_runtime_index_aggregate_descriptor_storage(
                *expression.right,
                then_descriptor.owner_name,
                source_type_name,
                context,
                session,
                output,
                &shared_index_values
            );
            auto lowered_else_storage = lower_named_runtime_index_aggregate_descriptor_storage(
                *expression.alternate,
                else_descriptor.owner_name,
                source_type_name,
                context,
                session,
                output,
                &shared_index_values
            );
            if (!lowered_then_storage.has_value() || !lowered_else_storage.has_value()) {
                return false;
            }
            then_descriptor_storage = std::move(*lowered_then_storage);
            else_descriptor_storage = std::move(*lowered_else_storage);
        }
        auto const then_value = "%" + llvm_identifier_fragment(owner_name) + ".then";
        output << emit_dynamic_array_descriptor_load(then_value, then_descriptor_storage);
        output << emit_dynamic_array_descriptor_finalization(then_descriptor_storage);
        mark_owned_binding_consumed(session.state.ownership_transfers, then_descriptor.owner_name);
        auto const else_cleanup_descriptor =
            "%" + llvm_identifier_fragment(owner_name) + ".else.unselected";
        auto const else_cleanup_data = else_cleanup_descriptor + ".data";
        auto const else_cleanup_length = else_cleanup_descriptor + ".length";
        auto const else_cleanup_capacity = else_cleanup_descriptor + ".capacity";
        output << emit_dynamic_array_descriptor_load(
            else_cleanup_descriptor,
            else_descriptor_storage
        );
        output << emit_dynamic_array_descriptor_field_projection(
            else_cleanup_data,
            else_cleanup_descriptor,
            DynamicArrayDescriptorField::data
        );
        output << emit_dynamic_array_descriptor_field_projection(
            else_cleanup_length,
            else_cleanup_descriptor,
            DynamicArrayDescriptorField::length
        );
        output << emit_dynamic_array_descriptor_field_projection(
            else_cleanup_capacity,
            else_cleanup_descriptor,
            DynamicArrayDescriptorField::capacity
        );
        if (element_owned_cleanup_symbol_name.has_value()) {
            auto const else_cleanup_prefix = else_cleanup_descriptor + ".cleanup";
            output << emit_computed_dynamic_array_element_owned_cleanup_walk(
                *cleanup_construction_plan,
                else_cleanup_data,
                else_cleanup_length,
                else_cleanup_prefix,
                session.state.current_block,
                *element_owned_cleanup_symbol_name
            );
            session.state.current_block =
                computed_dynamic_array_owned_cleanup_label_prefix(else_cleanup_prefix) + ".drop.done";
        }
        output << emit_dynamic_array_deallocation_call(
            *cleanup_construction_plan,
            else_cleanup_data,
            else_cleanup_capacity
        );
        output << emit_dynamic_array_descriptor_finalization(else_descriptor_storage);
        mark_owned_binding_consumed(session.state.ownership_transfers, else_descriptor.owner_name);
        auto const then_predecessor = session.state.current_block;
        emit_llvm_branch(output, conditional.merge_block);

        branch_scope.reset();
        emit_llvm_block_label(output, conditional.else_block);
        session.state.current_block = conditional.else_block;
        then_descriptor_storage = then_descriptor.descriptor_storage;
        else_descriptor_storage = else_descriptor.descriptor_storage;
        if (runtime_indexed_selection) {
            auto shared_index_values = RuntimeIndexExpressionValues {};
            auto lowered_then_storage = lower_named_runtime_index_aggregate_descriptor_storage(
                *expression.right,
                then_descriptor.owner_name,
                source_type_name,
                context,
                session,
                output,
                &shared_index_values
            );
            auto lowered_else_storage = lower_named_runtime_index_aggregate_descriptor_storage(
                *expression.alternate,
                else_descriptor.owner_name,
                source_type_name,
                context,
                session,
                output,
                &shared_index_values
            );
            if (!lowered_then_storage.has_value() || !lowered_else_storage.has_value()) {
                return false;
            }
            then_descriptor_storage = std::move(*lowered_then_storage);
            else_descriptor_storage = std::move(*lowered_else_storage);
        }
        auto const else_value = "%" + llvm_identifier_fragment(owner_name) + ".else";
        output << emit_dynamic_array_descriptor_load(else_value, else_descriptor_storage);
        output << emit_dynamic_array_descriptor_finalization(else_descriptor_storage);
        mark_owned_binding_consumed(session.state.ownership_transfers, else_descriptor.owner_name);
        auto const then_cleanup_descriptor =
            "%" + llvm_identifier_fragment(owner_name) + ".then.unselected";
        auto const then_cleanup_data = then_cleanup_descriptor + ".data";
        auto const then_cleanup_length = then_cleanup_descriptor + ".length";
        auto const then_cleanup_capacity = then_cleanup_descriptor + ".capacity";
        output << emit_dynamic_array_descriptor_load(
            then_cleanup_descriptor,
            then_descriptor_storage
        );
        output << emit_dynamic_array_descriptor_field_projection(
            then_cleanup_data,
            then_cleanup_descriptor,
            DynamicArrayDescriptorField::data
        );
        output << emit_dynamic_array_descriptor_field_projection(
            then_cleanup_length,
            then_cleanup_descriptor,
            DynamicArrayDescriptorField::length
        );
        output << emit_dynamic_array_descriptor_field_projection(
            then_cleanup_capacity,
            then_cleanup_descriptor,
            DynamicArrayDescriptorField::capacity
        );
        if (element_owned_cleanup_symbol_name.has_value()) {
            auto const then_cleanup_prefix = then_cleanup_descriptor + ".cleanup";
            output << emit_computed_dynamic_array_element_owned_cleanup_walk(
                *cleanup_construction_plan,
                then_cleanup_data,
                then_cleanup_length,
                then_cleanup_prefix,
                session.state.current_block,
                *element_owned_cleanup_symbol_name
            );
            session.state.current_block =
                computed_dynamic_array_owned_cleanup_label_prefix(then_cleanup_prefix) + ".drop.done";
        }
        output << emit_dynamic_array_deallocation_call(
            *cleanup_construction_plan,
            then_cleanup_data,
            then_cleanup_capacity
        );
        output << emit_dynamic_array_descriptor_finalization(then_descriptor_storage);
        mark_owned_binding_consumed(session.state.ownership_transfers, then_descriptor.owner_name);
        auto const else_predecessor = session.state.current_block;
        emit_llvm_branch(output, conditional.merge_block);

        auto joined_transfers = branch_scope.saved_ownership_transfers();
        mark_owned_binding_consumed(joined_transfers, then_descriptor.owner_name);
        mark_owned_binding_consumed(joined_transfers, else_descriptor.owner_name);
        branch_scope.commit_ownership_transfers(std::move(joined_transfers));
        emit_llvm_block_label(output, conditional.merge_block);
        session.state.current_block = conditional.merge_block;
        auto const selected_value = "%" + llvm_identifier_fragment(owner_name) + ".descriptor";
        output << "  " << selected_value << " = phi " << dynamic_array_descriptor_llvm_type();
        output << " [ " << then_value << ", %" << then_predecessor << " ],";
        output << " [ " << else_value << ", %" << else_predecessor << " ]\n";
        output << "  store " << dynamic_array_descriptor_llvm_type() << " " << selected_value;
        output << ", ptr " << descriptor_storage << "\n";
    }

    cleanup_plan->descriptor_storage_name = std::move(descriptor_storage);
    cleanup_plan->descriptor_storage_status = DynamicArrayDescriptorStorageStatus::lowered_local_descriptor;
    cleanup_plan->source_line = source_line;
    session.state.dynamic_array_local_cleanup_plans.push_back(std::move(*cleanup_plan));
    return true;
}

inline auto emit_computed_dynamic_array_element_owned_cleanup_walk(
    DynamicArrayConstructionPlan const& plan,
    std::string_view data_pointer_name,
    std::string_view length_name,
    std::string_view name_prefix,
    std::string_view entry_block_name,
    std::string_view owned_cleanup_symbol_name
) -> std::string {
    auto output = std::ostringstream {};
    auto prefix = std::string {name_prefix};
    auto label_prefix = computed_dynamic_array_owned_cleanup_label_prefix(name_prefix);
    output << "  br label %" << label_prefix << ".drop.walk\n";
    output << label_prefix << ".drop.walk:\n";
    output << "  " << prefix << ".drop.index = phi i64 [ 0, %" << entry_block_name << " ],";
    output << " [ " << prefix << ".drop.next, %" << label_prefix << ".drop.body ]\n";
    output << "  " << prefix << ".drop.more = icmp ult i64 " << prefix << ".drop.index";
    output << ", " << length_name << "\n";
    output << "  br i1 " << prefix << ".drop.more";
    output << ", label %" << label_prefix << ".drop.body";
    output << ", label %" << label_prefix << ".drop.done\n";
    output << label_prefix << ".drop.body:\n";
    output << emit_dynamic_array_element_address(
        plan,
        prefix + ".drop.element.addr",
        data_pointer_name,
        prefix + ".drop.index"
    );
    output << "  ; drop element " << plan.element_source_type_name;
    output << " at " << prefix << ".drop.element.addr using " << owned_cleanup_symbol_name << "\n";
    output << "  call void @" << owned_cleanup_symbol_name << "(ptr " << prefix << ".drop.element.addr)\n";
    output << "  " << prefix << ".drop.next = add i64 " << prefix << ".drop.index, 1\n";
    output << "  br label %" << label_prefix << ".drop.walk\n";
    output << label_prefix << ".drop.done:\n";
    return output.str();
}

template <typename LowerBody>
auto lower_indexed_for_loop(
    syntax::StatementSyntax const& statement,
    FunctionLoweringSession& session,
    std::ostringstream& output,
    std::string const& prefix,
    std::string const& data,
    std::string const& length,
    std::string const& element_source_type_name,
    LoweredType const& element_type,
    LowerBody& lower_body,
    std::optional<std::string> item_storage = std::nullopt
) -> StatementFlow {
    auto incoming_block = session.state.current_block;
    auto block_index = next_llvm_block_index(session.state.next_block_index);
    auto condition_block = llvm_block_name("for.condition", block_index);
    auto body_block = llvm_block_name("for.body", block_index);
    auto continue_block = llvm_block_name("for.continue", block_index);
    auto exit_block = llvm_block_name("for.exit", block_index);
    emit_llvm_branch(output, condition_block);

    emit_llvm_block_label(output, condition_block);
    session.state.current_block = condition_block;
    output << "  " << prefix << ".index = phi i64 [ 0, %" << incoming_block << " ], [ "
           << prefix << ".next.index, %" << continue_block << " ]\n";
    output << emit_dynamic_array_bounds_check(
        prefix + ".more",
        prefix + ".index",
        length,
        DynamicArrayBoundsCheckKind::index_within_length
    );
    emit_llvm_conditional_branch(output, prefix + ".more", body_block, exit_block);

    auto loop_scope = BranchBindingScope(session.state);
    emit_llvm_block_label(output, body_block);
    session.state.current_block = body_block;
    output << "  " << prefix << ".element.addr = getelementptr " << element_type.type;
    output << ", ptr " << data << ", i64 " << prefix << ".index\n";
    output << "  " << prefix << ".value = load " << element_type.type;
    output << ", ptr " << prefix << ".element.addr\n";
    session.state.immutable_bindings[statement.name] = LoweredExpression {
        .type = element_type.type,
        .value = prefix + ".value",
        .signedness = element_type.signedness,
    };
    session.state.source_type_names[statement.name] = element_source_type_name;
    if (item_storage) {
        output << "  store " << element_type.type << " " << prefix << ".value, ptr " << *item_storage << "\n";
        session.state.addressable_bindings[statement.name] = AddressableBinding {
            .type = element_type,
            .storage = std::move(*item_storage),
        };
    } else {
        bind_addressable_aggregate_value(
            statement.name,
            session.state.immutable_bindings.at(statement.name),
            session,
            output
        );
    }

    auto loop_targets = LoopTargets {
        .break_target = exit_block,
        .continue_target = continue_block,
        .defer_cleanup_depth = session.state.defer_cleanup_scopes.size(),
    };
    [[maybe_unused]] auto target_scope = LoopTargetScope {session.state, std::move(loop_targets)};
    auto body_flow = lower_body();
    if (body_flow == StatementFlow::failed) {
        return StatementFlow::failed;
    }
    if (body_flow == StatementFlow::falls_through) {
        emit_llvm_branch(output, continue_block);
    }

    emit_llvm_block_label(output, continue_block);
    session.state.current_block = continue_block;
    output << "  " << prefix << ".next.index = add i64 " << prefix << ".index, 1\n";
    emit_llvm_branch(output, condition_block);

    emit_llvm_block_label(output, exit_block);
    session.state.current_block = exit_block;
    return StatementFlow::falls_through;
}

template <typename LowerBody>
auto lower_sequence_for_statement(
    syntax::StatementSyntax const& statement,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    LowerBody&& lower_body
) -> StatementFlow {
    auto source_type_name =
        source_type_name_for_expression(statement.expression, context.lowering, session.state);
    if (!source_type_name.has_value()) {
        diagnostics.error(
            statement.line,
            "lowering dynamic-sequence for statements currently requires a typed iterable"
        );
        return StatementFlow::failed;
    }

    auto sequence = dynamic_sequence_source_type(*source_type_name);
    if (!sequence.has_value()) {
        diagnostics.error(
            statement.line,
            "lowering dynamic-sequence for statements currently requires a DynamicArray or View iterable"
        );
        return StatementFlow::failed;
    }
    if (!dynamic_sequence_for_lowering_enabled(*sequence, context.options)) {
        diagnostics.error(
            statement.line,
            "lowering DynamicArray for statements currently requires explicit production enablement"
        );
        return StatementFlow::failed;
    }

    auto element_type = lowered_type_for_source_type_name(sequence->element_source_type_name, context.lowering);
    if (!element_type.has_value()) {
        diagnostics.error(
            statement.line,
            "lowering dynamic-sequence for statements currently requires a lowerable element type"
        );
        return StatementFlow::failed;
    }

    auto dynamic_array_plan = plan_dynamic_array_iterable_descriptor(
        statement.expression,
        context.lowering,
        session.state
    );
    auto named_iterable = statement.expression.kind == syntax::ExpressionKind::name
        ? std::optional<std::string> {statement.expression.text}
        : std::nullopt;
    auto storage = named_iterable.has_value()
        ? aggregate_storage_for_name(*named_iterable, session.state)
        : std::optional<std::string> {};
    if (sequence->kind == DynamicSequenceKind::dynamic_array && !dynamic_array_plan.can_lower_now) {
        auto saved_computed_for_unique_suffix = session.state.computed_dynamic_array_for_unique_suffix;
        auto const computed_dynamic_array_for_lowering_enabled =
            context.options.enable_dynamic_array_for_lowering;
        if (computed_dynamic_array_for_lowering_enabled) {
            session.state.computed_dynamic_array_for_unique_suffix =
                "." + std::to_string(next_llvm_block_index(session.state.next_block_index));
            seed_distinct_owner_computed_dynamic_array_descriptor_storage(
                statement.expression,
                *source_type_name,
                statement.line,
                context,
                session,
                output
            );
            seed_runtime_index_aggregate_computed_dynamic_array_descriptor_storage(
                statement.expression,
                statement.line,
                context,
                session,
                output
            );
        }
        auto computed_production_emission_gate_plan =
            plan_computed_dynamic_array_iterable_production_emission_gate(
                statement.expression,
                context.lowering,
                session.state
            );
        session.state.computed_dynamic_array_for_unique_suffix = std::move(saved_computed_for_unique_suffix);
        if (
            computed_dynamic_array_for_lowering_enabled &&
            computed_dynamic_array_iterable_production_emission_gate_ready(computed_production_emission_gate_plan) &&
            computed_dynamic_array_iterable_cleanup_transition_ready(computed_production_emission_gate_plan)
        ) {
            auto const& loop_exit_plan = computed_production_emission_gate_plan.loop_exit_cleanup_plan;
            auto const& loop_sequence_plan = loop_exit_plan.loop_render_sequence_plan;
            auto const& loop_continue_plan = loop_sequence_plan.loop_continue_render_plan;
            auto const& element_load_plan = loop_continue_plan.element_load_render_plan;
            auto const& element_address_plan = element_load_plan.element_address_render_plan;
            auto const& loop_control_plan = element_address_plan.loop_control_render_plan;
            auto const& descriptor_plan = loop_control_plan.descriptor_render_plan;
            auto const& cleanup_sequence_plan = descriptor_plan.cleanup_sequence_plan;
            auto const production_local_cleanup_calls_enabled =
                computed_dynamic_array_local_cleanup_call_insertion_enabled(
                    cleanup_sequence_plan.cleanup_owner_name,
                    cleanup_sequence_plan.source_type_name,
                    session.state,
                    context.options
                );
            auto const cleanup_call_authorization_origin =
                production_local_cleanup_calls_enabled ?
                    ComputedDynamicArrayCleanupCallAuthorizationOrigin::production_local_cleanup_plan :
                    (context.options.fixture_authorize_computed_dynamic_array_cleanup_calls ?
                         ComputedDynamicArrayCleanupCallAuthorizationOrigin::explicit_test_seam :
                         ComputedDynamicArrayCleanupCallAuthorizationOrigin::none);
            auto const computed_cleanup_calls_enabled =
                cleanup_call_authorization_origin != ComputedDynamicArrayCleanupCallAuthorizationOrigin::none;
            auto const cleanup_calls_blocked_reason = computed_cleanup_calls_enabled ? std::string {} :
                computed_dynamic_array_local_cleanup_call_insertion_blocked_reason(
                    cleanup_sequence_plan.cleanup_owner_name,
                    cleanup_sequence_plan.source_type_name,
                    session.state,
                    context.options
                );

            auto acquisition_handoff = ComputedDynamicArrayCleanupStateHandoff {
                .kind = ComputedDynamicArrayCleanupStateHandoffKind::acquire,
                .operation_name = cleanup_sequence_plan.loop_entry_cleanup_operation_name,
                .source_owner_name = cleanup_sequence_plan.cleanup_owner_name,
                .target_owner_name = cleanup_sequence_plan.loop_entry_cleanup_owner_name,
                .cleanup_calls_enabled = computed_cleanup_calls_enabled,
                .cleanup_call_authorization_origin = cleanup_call_authorization_origin,
                .cleanup_calls_blocked_reason = cleanup_calls_blocked_reason,
            };
            output << render_computed_dynamic_array_cleanup_state_handoff(acquisition_handoff);
            if (!context.options.suppress_computed_dynamic_array_cleanup_handoff_metadata) {
                session.state.computed_dynamic_array_inserted_cleanup_handoffs.push_back(
                    std::move(acquisition_handoff)
                );
            }
            for (auto const& line : descriptor_plan.rendered_ir) {
                output << line;
            }
            for (auto const& line : loop_control_plan.rendered_ir) {
                output << line;
            }

            auto loop_scope = BranchBindingScope(session.state);
            emit_llvm_block_label(output, loop_sequence_plan.body_block_name);
            session.state.current_block = loop_sequence_plan.body_block_name;
            for (auto const& line : element_address_plan.rendered_ir) {
                output << line;
            }
            for (auto const& line : element_load_plan.rendered_ir) {
                output << line;
            }
            session.state.immutable_bindings[statement.name] = LoweredExpression {
                .type = element_type->type,
                .value = element_load_plan.item_value_name,
                .signedness = element_type->signedness,
            };
            session.state.source_type_names[statement.name] = sequence->element_source_type_name;
            bind_addressable_aggregate_value(
                statement.name,
                session.state.immutable_bindings.at(statement.name),
                session,
                output
            );

            auto loop_targets = LoopTargets {
                .break_target = loop_exit_plan.exit_block_name,
                .continue_target = loop_continue_plan.continue_block_name,
                .defer_cleanup_depth = session.state.defer_cleanup_scopes.size(),
            };
            [[maybe_unused]] auto target_scope = LoopTargetScope {session.state, std::move(loop_targets)};
            auto body_flow = lower_body();
            if (body_flow == StatementFlow::failed) {
                return StatementFlow::failed;
            }
            if (body_flow == StatementFlow::falls_through) {
                emit_llvm_branch(output, loop_continue_plan.continue_block_name);
            }

            for (auto const& line : loop_continue_plan.rendered_ir) {
                output << line;
            }
            output << loop_exit_plan.exit_block_name << ":\n";
            auto resumption_handoff = ComputedDynamicArrayCleanupStateHandoff {
                .kind = ComputedDynamicArrayCleanupStateHandoffKind::resume,
                .operation_name = loop_exit_plan.cleanup_resumption_operation_name,
                .source_owner_name = loop_exit_plan.loop_entry_cleanup_owner_name,
                .target_owner_name = loop_exit_plan.loop_exit_cleanup_owner_name,
                .cleanup_calls_enabled = computed_cleanup_calls_enabled,
                .cleanup_call_authorization_origin = cleanup_call_authorization_origin,
                .cleanup_calls_blocked_reason = cleanup_calls_blocked_reason,
            };
            output << render_computed_dynamic_array_cleanup_state_handoff(resumption_handoff);
            if (!context.options.suppress_computed_dynamic_array_cleanup_handoff_metadata) {
                session.state.computed_dynamic_array_inserted_cleanup_handoffs.push_back(
                    std::move(resumption_handoff)
                );
            }
            auto const element_size_bytes =
                lowered_type_size_bytes(element_type->type, context.lowering);
            auto cleanup_call_operands = std::optional<ComputedDynamicArrayCleanupCallOperands> {};
            if (element_size_bytes.has_value()) {
                cleanup_call_operands = ComputedDynamicArrayCleanupCallOperands {
                    .cleanup_operation_name = loop_exit_plan.cleanup_resumption_operation_name,
                    .data_pointer_name = descriptor_plan.data_pointer_name,
                    .element_size_bytes = *element_size_bytes,
                    .capacity_name = descriptor_plan.capacity_name,
                    .descriptor_storage_name = descriptor_plan.descriptor_storage_name,
                };
            }
            auto cleanup_continuation_block = loop_exit_plan.exit_block_name;
            if (computed_dynamic_array_cleanup_call_insertion_capability(context.options).enabled &&
                computed_cleanup_calls_enabled) {
                if (element_size_bytes.has_value()) {
                    auto cleanup_call_plan = DynamicArrayConstructionPlan {
                        .owner_name = cleanup_sequence_plan.cleanup_owner_name,
                        .source_type_name = std::string {*source_type_name},
                        .element_source_type_name = sequence->element_source_type_name,
                        .element_llvm_type = element_type->type,
                        .element_size_bytes = *element_size_bytes,
                        .operation = DynamicArrayRuntimeOperation::deallocate,
                    };
                    auto element_owned_cleanup_symbol_name = computed_dynamic_array_element_owned_cleanup_symbol_name(
                        cleanup_sequence_plan.cleanup_owner_name,
                        sequence->element_source_type_name,
                        context.options
                    );
                    if (!is_scalar_or_nonowning_source_type(sequence->element_source_type_name) &&
                        !element_owned_cleanup_symbol_name.has_value()) {
                        diagnostics.error(
                            statement.line,
                            "lowering computed DynamicArray cleanup for owned element type " +
                                sequence->element_source_type_name + " requires authorized element drop; "
                                "computed DynamicArray owned element cleanup authorization missing for " +
                                sequence->element_source_type_name
                        );
                        return StatementFlow::failed;
                    }
                    if (element_owned_cleanup_symbol_name.has_value()) {
                        auto owned_cleanup_walk_prefix = "%" +
                            llvm_identifier_fragment(cleanup_sequence_plan.cleanup_owner_name) +
                            ".computed_dynamic_array_cleanup" +
                            std::to_string(session.state.next_temporary_index++);
                        output << emit_computed_dynamic_array_element_owned_cleanup_walk(
                            cleanup_call_plan,
                            descriptor_plan.data_pointer_name,
                            descriptor_plan.length_name,
                            owned_cleanup_walk_prefix,
                            loop_exit_plan.exit_block_name,
                            *element_owned_cleanup_symbol_name
                        );
                        cleanup_continuation_block =
                            computed_dynamic_array_owned_cleanup_label_prefix(owned_cleanup_walk_prefix) + ".drop.done";
                    }
                    output << emit_dynamic_array_deallocation_call(
                        cleanup_call_plan,
                        descriptor_plan.data_pointer_name,
                        descriptor_plan.capacity_name
                    );
                    if (cleanup_call_operands.has_value()) {
                        cleanup_call_operands->cleanup_call_inserted = true;
                    }
                    auto finalization_plan = plan_consumed_descriptor_finalization(
                        cleanup_sequence_plan.cleanup_owner_name,
                        descriptor_plan.descriptor_storage_name,
                        loop_exit_plan.cleanup_resumption_operation_name
                    );
                    auto const finalization_readiness =
                        plan_consumed_descriptor_finalization_readiness(finalization_plan);
                    if (finalization_readiness.ready) {
                        output << emit_dynamic_array_descriptor_finalization(
                            finalization_plan.descriptor_storage_name
                        );
                        if (cleanup_call_operands.has_value()) {
                            cleanup_call_operands->descriptor_finalized = true;
                        }
                        auto emitted_cleanup = plan_dynamic_array_descriptor_cleanup(
                            cleanup_sequence_plan.cleanup_owner_name,
                            cleanup_sequence_plan.source_type_name,
                            context.lowering
                        );
                        if (emitted_cleanup.has_value()) {
                            emitted_cleanup->descriptor_storage_name =
                                descriptor_plan.descriptor_storage_name;
                            emitted_cleanup->descriptor_storage_status =
                                DynamicArrayDescriptorStorageStatus::lowered_local_descriptor;
                            emitted_cleanup->source_line = statement.line;
                            auto obligation = plan_dynamic_array_descriptor_cleanup_obligation(
                                *emitted_cleanup,
                                session.state.emitted_dynamic_array_cleanup_obligations.size(),
                                context.lowering.package_name
                            );
                            auto sequence_plan = plan_dynamic_array_cleanup_sequence(obligation);
                            auto sequence_verification =
                                verify_dynamic_array_cleanup_sequence_plan(sequence_plan);
                            session.state.emitted_dynamic_array_cleanup_obligations.push_back(obligation);
                            session.state.emitted_dynamic_array_cleanup_sequence_plans.push_back(sequence_plan);
                            session.state.emitted_dynamic_array_cleanup_sequence_verifications.push_back(
                                sequence_verification
                            );
                            session.state.emitted_dynamic_array_cleanup_emission_capabilities.push_back(
                                prove_dynamic_array_cleanup_emission_capability(
                                    computed_dynamic_array_cleanup_call_insertion_capability(
                                        context.options
                                    ).enabled,
                                    std::vector<DynamicArrayDescriptorCleanupPlan> {*emitted_cleanup},
                                    std::vector<DynamicArrayCleanupSequenceVerification> {sequence_verification},
                                    std::vector<DynamicArrayCleanupObligation> {obligation},
                                    context.options.semantic_owned_cleanup_lowering_authorizations
                                )
                            );
                        }
                        consume_computed_dynamic_array_local_cleanup_plan(
                            session.state,
                            cleanup_sequence_plan.cleanup_owner_name,
                            cleanup_sequence_plan.source_type_name
                        );
                        mark_owned_binding_consumed(
                            session.state.ownership_transfers,
                            cleanup_sequence_plan.cleanup_owner_name
                        );
                    }
                }
            }
            if (cleanup_call_operands.has_value() &&
                !context.options.suppress_computed_dynamic_array_cleanup_operand_metadata) {
                session.state.computed_dynamic_array_cleanup_call_operands.push_back(
                    std::move(*cleanup_call_operands)
                );
            }
            session.state.current_block = cleanup_continuation_block;
            loop_scope.commit_ownership_transfers(session.state.ownership_transfers);
            return StatementFlow::falls_through;
        }

        auto diagnostic_detail = dynamic_array_iterable_descriptor_plan_report(dynamic_array_plan);
        auto computed_ownership_plan = plan_computed_dynamic_array_iterable_ownership_transfer(
            statement.expression,
            context.lowering,
            session.state
        );
        if (computed_ownership_plan.kind !=
            ComputedDynamicArrayIterableOwnershipPlanKind::not_computed_dynamic_array) {
            auto computed_failure_summary =
                computed_dynamic_array_iterable_failure_summary_report(computed_ownership_plan);
            if (!computed_failure_summary.empty()) {
                diagnostic_detail += "; ";
                diagnostic_detail += computed_failure_summary;
            }
            diagnostic_detail += "; ";
            diagnostic_detail += computed_dynamic_array_iterable_ownership_plan_report(
                computed_ownership_plan
            );
            auto computed_handoff_plan = plan_computed_dynamic_array_iterable_descriptor_handoff(
                statement.expression,
                context.lowering,
                session.state
            );
            diagnostic_detail += "; ";
            diagnostic_detail += computed_dynamic_array_iterable_descriptor_handoff_plan_report(
                computed_handoff_plan
            );
            auto computed_cleanup_authorization_gate =
                plan_computed_dynamic_array_iterable_cleanup_authorization_gate(
                    statement.expression,
                    context.lowering,
                    session.state
                );
            diagnostic_detail += "; ";
            diagnostic_detail += computed_dynamic_array_iterable_cleanup_authorization_gate_report(
                computed_cleanup_authorization_gate
            );
            auto computed_cleanup_sequence_plan =
                plan_computed_dynamic_array_iterable_cleanup_sequence(
                    statement.expression,
                    context.lowering,
                    session.state
                );
            diagnostic_detail += "; ";
            diagnostic_detail += computed_dynamic_array_iterable_cleanup_sequence_plan_report(
                computed_cleanup_sequence_plan
            );
            auto computed_descriptor_render_plan =
                plan_computed_dynamic_array_iterable_descriptor_render(
                    statement.expression,
                    context.lowering,
                    session.state
                );
            diagnostic_detail += "; ";
            diagnostic_detail += computed_dynamic_array_iterable_descriptor_render_plan_report(
                computed_descriptor_render_plan
            );
            auto computed_loop_control_render_plan =
                plan_computed_dynamic_array_iterable_loop_control_render(
                    statement.expression,
                    context.lowering,
                    session.state
                );
            diagnostic_detail += "; ";
            diagnostic_detail += computed_dynamic_array_iterable_loop_control_render_plan_report(
                computed_loop_control_render_plan
            );
            auto computed_element_address_render_plan =
                plan_computed_dynamic_array_iterable_element_address_render(
                    statement.expression,
                    context.lowering,
                    session.state
                );
            diagnostic_detail += "; ";
            diagnostic_detail += computed_dynamic_array_iterable_element_address_render_plan_report(
                computed_element_address_render_plan
            );
            auto computed_element_load_render_plan =
                plan_computed_dynamic_array_iterable_element_load_render(
                    statement.expression,
                    context.lowering,
                    session.state
                );
            diagnostic_detail += "; ";
            diagnostic_detail += computed_dynamic_array_iterable_element_load_render_plan_report(
                computed_element_load_render_plan
            );
            auto computed_loop_continue_render_plan =
                plan_computed_dynamic_array_iterable_loop_continue_render(
                    statement.expression,
                    context.lowering,
                    session.state
                );
            diagnostic_detail += "; ";
            diagnostic_detail += computed_dynamic_array_iterable_loop_continue_render_plan_report(
                computed_loop_continue_render_plan
            );
            auto computed_loop_render_sequence_plan =
                plan_computed_dynamic_array_iterable_loop_render_sequence(
                    statement.expression,
                    context.lowering,
                    session.state
                );
            diagnostic_detail += "; ";
            diagnostic_detail += computed_dynamic_array_iterable_loop_render_sequence_plan_report(
                computed_loop_render_sequence_plan
            );
            auto computed_loop_exit_cleanup_plan =
                plan_computed_dynamic_array_iterable_loop_exit_cleanup(
                    statement.expression,
                    context.lowering,
                    session.state
                );
            diagnostic_detail += "; ";
            diagnostic_detail += computed_dynamic_array_iterable_loop_exit_cleanup_plan_report(
                computed_loop_exit_cleanup_plan
            );
            diagnostic_detail += "; ";
            diagnostic_detail += computed_dynamic_array_iterable_production_emission_gate_plan_report(
                computed_production_emission_gate_plan
            );
        }
        diagnostics.error(
            statement.line,
            "lowering DynamicArray for statements currently requires a named descriptor iterable: " +
                diagnostic_detail
        );
        return StatementFlow::failed;
    }
    if (sequence->kind == DynamicSequenceKind::dynamic_array) {
        storage = dynamic_array_plan.descriptor_storage;
    }

    auto element_llvm_type = llvm_type_for_source_type_name(sequence->element_source_type_name, context.lowering);
    if (!element_llvm_type.has_value()) {
        diagnostics.error(
            statement.line,
            "lowering dynamic-sequence for statements currently requires descriptor metadata"
        );
        return StatementFlow::failed;
    }

    auto prefix_owner = named_iterable.value_or("computed");
    auto prefix = "%" + prefix_owner + ".sequence_for" +
        std::to_string(session.state.next_temporary_index++);

    if (sequence->kind == DynamicSequenceKind::dynamic_array) {
        output << emit_dynamic_array_descriptor_load(prefix + ".descriptor", *storage);
        output << emit_dynamic_array_descriptor_field_projection(
            prefix + ".data",
            prefix + ".descriptor",
            DynamicArrayDescriptorField::data
        );
        output << emit_dynamic_array_descriptor_field_projection(
            prefix + ".length",
            prefix + ".descriptor",
            DynamicArrayDescriptorField::length
        );
    } else if (storage.has_value()) {
        output << "  " << prefix << ".descriptor = load " << view_descriptor_llvm_type();
        output << ", ptr " << *storage << "\n";
        output << emit_view_descriptor_field_projection(prefix + ".data", prefix + ".descriptor", 0);
        output << emit_view_descriptor_field_projection(prefix + ".length", prefix + ".descriptor", 1);
    } else {
        auto lowered_descriptor = lower_expression(
            statement.expression,
            view_descriptor_llvm_type(),
            IntegerSignedness::not_integer,
            context,
            session,
            output,
            std::string_view {*source_type_name}
        );
        if (!lowered_descriptor.has_value()) {
            diagnostics.error(
                statement.line,
                "lowering View for statements currently requires a lowerable descriptor expression"
            );
            return StatementFlow::failed;
        }
        output << emit_view_descriptor_field_projection(prefix + ".data", lowered_descriptor->value, 0);
        output << emit_view_descriptor_field_projection(prefix + ".length", lowered_descriptor->value, 1);
    }
    return lower_indexed_for_loop(
        statement, session, output, prefix, prefix + ".data", prefix + ".length",
        sequence->element_source_type_name, *element_type, lower_body
    );
}

template <typename LowerBody>
auto lower_fixed_array_for_statement(
    syntax::StatementSyntax const& statement,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    LowerBody&& lower_body
) -> StatementFlow {
    auto source_type_name =
        source_type_name_for_expression(statement.expression, context.lowering, session.state);
    if (!source_type_name.has_value()) {
        diagnostics.error(
            statement.line,
            "lowering for statements currently requires an array literal or fixed-size array iterable"
        );
        return StatementFlow::failed;
    }

    auto iterable_type = lowered_type_for_source_type_name(*source_type_name, context.lowering);
    if (!iterable_type.has_value()) {
        diagnostics.error(
            statement.line,
            "lowering for statements currently requires a fixed-size array iterable"
        );
        return StatementFlow::failed;
    }

    auto array_type = parse_llvm_array_type(iterable_type->type);
    if (!array_type.has_value()) {
        diagnostics.error(
            statement.line,
            "lowering for statements currently requires a fixed-size array iterable"
        );
        return StatementFlow::failed;
    }

    auto element_source_type_name = array_element_source_type_name(*source_type_name);
    if (!element_source_type_name.has_value()) {
        diagnostics.error(
            statement.line,
            "lowering for statements currently requires a named fixed-size array iterable"
        );
        return StatementFlow::failed;
    }

    auto element_type = lowered_type_for_source_type_name(*element_source_type_name, context.lowering);
    if (!element_type.has_value()) {
        diagnostics.error(
            statement.line,
            "lowering for statements currently requires a fixed-size array iterable"
        );
        return StatementFlow::failed;
    }

    auto const& name = statement.expression.text;
    auto const named = statement.expression.kind == syntax::ExpressionKind::name;
    auto const mutable_array = named && session.state.mutable_bindings.contains(name);
    auto const indexed = array_type->length >= fixed_array_iteration_threshold &&
        (!named || mutable_array || session.state.immutable_bindings.contains(name)) &&
        element_type->type != "void" &&
        (llvm_type_for(syntax::TypeSyntax {*element_source_type_name, {}}) == element_type->type ||
         ((context.lowering.records.contains(*element_source_type_name) ||
           context.lowering.choices.contains(*element_source_type_name) ||
           array_element_source_type_name(*element_source_type_name).has_value() ||
           maybe_payload_source_type_name(*element_source_type_name).has_value()) &&
          is_trivially_finalizable_source_type(*element_source_type_name, context.lowering)));
    auto storage = indexed && named ? aggregate_storage_for_name(name, session.state) : std::nullopt;
    auto lowered_iterable = std::optional<LoweredExpression> {};
    if (!storage) {
        lowered_iterable = lower_expression(
            statement.expression,
            iterable_type->type,
            IntegerSignedness::not_integer,
            context,
            session,
            output
        );
        if (!lowered_iterable.has_value()) {
            diagnostics.error(
                statement.expression.line,
                append_expression_lowering_failure(
                    "lowering for statements currently requires a fixed-size array iterable",
                    session.failures.expression
                )
            );
            return StatementFlow::failed;
        }
    }

    if (indexed && (storage || !named)) {
        auto prefix = "%" + (named ? name : "computed") + ".fixed_for" +
            std::to_string(session.state.next_temporary_index++);
        if (mutable_array || !named) {
            // Reuse the slot, but capture the current array on every entry to this loop.
            auto snapshot = prefix + ".snapshot";
            session.state.function_entry_allocations.push_back(
                "  " + snapshot + " = alloca " + iterable_type->type + "\n"
            );
            auto initial = mutable_array ? prefix + ".initial" : lowered_iterable->value;
            if (mutable_array) {
                output << "  " << initial << " = load " << iterable_type->type << ", ptr " << *storage << "\n";
            }
            output << "  store " << iterable_type->type << " " << initial << ", ptr " << snapshot << "\n";
            storage = std::move(snapshot);
        }
        auto item_storage = std::optional<std::string> {};
        if (is_aggregate_llvm_type(element_type->type)) {
            // Preserve the by-value item without allocating on every backedge.
            item_storage = prefix + ".item.addr";
            session.state.function_entry_allocations.push_back(
                "  " + *item_storage + " = alloca " + element_type->type + "\n"
            );
        }
        return lower_indexed_for_loop(
            statement, session, output, prefix, *storage, std::to_string(array_type->length),
            *element_source_type_name, *element_type, lower_body, std::move(item_storage)
        );
    }

    auto block_plan = plan_for_loop_blocks(session.state, array_type->length);
    if (block_plan.iteration_blocks.empty()) {
        emit_llvm_branch(output, block_plan.exit_block);
        emit_llvm_block_label(output, block_plan.exit_block);
        session.state.current_block = block_plan.exit_block;
        return StatementFlow::falls_through;
    }

    // Register the entire result before taking the per-iteration snapshot. Returns
    // unwind this owner; break and exhaustion share the exit cleanup below.
    std::optional<BranchBindingScope> temporary_scope;
    std::string owner;
    if (statement.expression.kind == syntax::ExpressionKind::call &&
        context.lowering.records.contains(*element_source_type_name) &&
        !is_trivially_finalizable_source_type(*element_source_type_name, context.lowering)) {
        temporary_scope.emplace(session.state);
        owner = "fixed_for.result" + std::to_string(session.state.next_temporary_index++);
        auto slot = "%" + owner + ".addr";
        session.state.function_entry_allocations.push_back(
            "  " + slot + " = alloca " + iterable_type->type + "\n"
        );
        output << "  store " << iterable_type->type << " " << lowered_iterable->value
               << ", ptr " << slot << "\n";
        session.state.addressable_bindings[owner] = AddressableBinding {*iterable_type, slot};
        session.state.source_type_names[owner] = *source_type_name;
        if (!seed_local_cleanup_plans(owner, statement.line, context, session, diagnostics, output)) {
            return StatementFlow::failed;
        }
    }
    auto loop_scope = BranchBindingScope(session.state);
    emit_llvm_branch(output, block_plan.iteration_blocks.front());

    for (auto index = std::size_t {0}; index < array_type->length; ++index) {
        loop_scope.reset();
        emit_llvm_block_label(output, block_plan.iteration_blocks[index]);
        session.state.current_block = block_plan.iteration_blocks[index];

        auto item_name = next_llvm_temporary_name(session.state.next_temporary_index);
        output << "  " << item_name << " = extractvalue " << lowered_iterable->type << " "
               << lowered_iterable->value << ", " << index << "\n";
        session.state.immutable_bindings[statement.name] = LoweredExpression {
            .type = element_type->type,
            .value = item_name,
            .signedness = element_type->signedness,
        };
        session.state.source_type_names[statement.name] = *element_source_type_name;
        if (temporary_scope && index == 0 &&
            !temporary_array_item_uses_are_scalar(statement, context, session.state)) {
            diagnostics.error(statement.line,
                "lowering temporary fixed-array iteration requires scalar reads of the owning record item");
            return StatementFlow::failed;
        }
        bind_addressable_aggregate_value(
            statement.name,
            session.state.immutable_bindings.at(statement.name),
            session,
            output
        );

        auto loop_targets = LoopTargets {
            .break_target = block_plan.exit_block,
            .continue_target = next_for_iteration_target(block_plan, index),
            .defer_cleanup_depth = session.state.defer_cleanup_scopes.size(),
        };
        [[maybe_unused]] auto target_scope = LoopTargetScope {session.state, std::move(loop_targets)};
        auto body_flow = lower_body();
        if (body_flow == StatementFlow::failed) {
            return StatementFlow::failed;
        }
        if (body_flow == StatementFlow::falls_through) {
            emit_llvm_branch(output, next_for_iteration_target(block_plan, index));
        }
    }

    emit_llvm_block_label(output, block_plan.exit_block);
    session.state.current_block = block_plan.exit_block;
    if (temporary_scope) {
        loop_scope.reset();
        if (!emit_owned_local_cleanups_for_names(context, session, output, {owner})) {
            return StatementFlow::failed;
        }
    }
    return StatementFlow::falls_through;
}

template <typename InferElementType, typename LowerBody>
auto lower_array_literal_for_statement(
    syntax::StatementSyntax const& statement,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    InferElementType&& infer_element_type,
    LowerBody&& lower_body
) -> StatementFlow {
    auto element_type = std::optional<LoweredType> {};
    for (auto const& element : statement.expression.arguments) {
        auto inferred = infer_element_type(element, context, session.state);
        if (!inferred.has_value()) {
            continue;
        }
        if (!element_type.has_value()) {
            element_type = *inferred;
            continue;
        }
        if (element_type->type != inferred->type || element_type->signedness != inferred->signedness) {
            diagnostics.error(statement.line, "lowering for statements currently requires a uniform iterable type");
            return StatementFlow::failed;
        }
    }
    if (!element_type.has_value()) {
        element_type = LoweredType {
            .type = "i64",
            .signedness = IntegerSignedness::signed_integer,
        };
    }

    auto const& elements = statement.expression.arguments;
    if (elements.size() >= fixed_array_iteration_threshold) {
        if (auto initializer = integer_literal_array_initializer(elements, *element_type)) {
            auto index = std::to_string(session.state.next_temporary_index++);
            auto symbol = "__orison_literal." + llvm_identifier_fragment(session.enclosing_symbol_name) + "." + index;
            session.state.pending_generated_module_symbols.push_back({symbol, "integer array literal", statement.line});
            session.state.pending_function_definitions.push_back(
                "@" + symbol + " = private unnamed_addr constant " + *initializer + "\n"
            );
            auto source_type = (element_type->signedness == IntegerSignedness::signed_integer ? "Int" : "UInt") +
                element_type->type.substr(1);
            return lower_indexed_for_loop(
                statement, session, output, "%literal.fixed_for" + index, "@" + symbol,
                std::to_string(elements.size()), source_type, *element_type, lower_body
            );
        }
    }

    auto block_plan = plan_for_loop_blocks(session.state, elements.size());
    if (block_plan.iteration_blocks.empty()) {
        emit_llvm_branch(output, block_plan.exit_block);
        emit_llvm_block_label(output, block_plan.exit_block);
        session.state.current_block = block_plan.exit_block;
        return StatementFlow::falls_through;
    }

    auto loop_scope = BranchBindingScope(session.state);
    emit_llvm_branch(output, block_plan.iteration_blocks.front());

    for (auto index = std::size_t {0}; index < statement.expression.arguments.size(); ++index) {
        loop_scope.reset();
        emit_llvm_block_label(output, block_plan.iteration_blocks[index]);
        session.state.current_block = block_plan.iteration_blocks[index];

        auto expected_source_type_name = source_type_name_for_expression(
            statement.expression.arguments[index],
            context.lowering,
            session.state
        );
        auto expected_source_type = expected_source_type_name.has_value()
            ? std::optional<std::string_view> {*expected_source_type_name}
            : std::optional<std::string_view> {};
        auto lowered_item = lower_expression(
            statement.expression.arguments[index],
            element_type->type,
            element_type->signedness,
            context,
            session,
            output,
            expected_source_type
        );
        if (!lowered_item.has_value()) {
            auto prefix =
                "lowering array-literal for statements requires an explicit Array<T, N> "
                "source type when element type cannot be inferred; add a typed local "
                "binding or cast the iterable with 'as Array<T, N>'";
            auto message = append_expression_lowering_failure(prefix, session.failures.expression);
            if (auto detail = generic_record_constructor_inference_failure_detail(
                    statement.expression.arguments[index],
                    context.lowering,
                    session.state
                )) {
                message = prefix + std::string {": "} + *detail;
            }
            diagnostics.error(
                statement.expression.arguments[index].line,
                message
            );
            return StatementFlow::failed;
        }

        session.state.immutable_bindings[statement.name] = LoweredExpression {
            .type = lowered_item->type,
            .value = lowered_item->value,
            .signedness = lowered_item->signedness,
        };
        if (auto source_type = source_type_name_for_llvm_type(lowered_item->type, context.lowering)) {
            session.state.source_type_names[statement.name] = std::move(*source_type);
        }
        bind_addressable_aggregate_value(
            statement.name,
            session.state.immutable_bindings.at(statement.name),
            session,
            output
        );

        auto loop_targets = LoopTargets {
            .break_target = block_plan.exit_block,
            .continue_target = next_for_iteration_target(block_plan, index),
            .defer_cleanup_depth = session.state.defer_cleanup_scopes.size(),
        };
        [[maybe_unused]] auto target_scope = LoopTargetScope {session.state, std::move(loop_targets)};
        auto body_flow = lower_body();
        if (body_flow == StatementFlow::failed) {
            return StatementFlow::failed;
        }
        if (body_flow == StatementFlow::falls_through) {
            emit_llvm_branch(output, next_for_iteration_target(block_plan, index));
        }
    }

    emit_llvm_block_label(output, block_plan.exit_block);
    session.state.current_block = block_plan.exit_block;
    return StatementFlow::falls_through;
}

}  // namespace orison::lowering
