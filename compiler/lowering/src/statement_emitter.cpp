#include "orison/lowering/statement_emitter.hpp"

#include "orison/lowering/addressable_binding.hpp"
#include "orison/lowering/aggregate_path.hpp"
#include "orison/lowering/call_emitter.hpp"
#include "orison/lowering/cleanup_plan_owner.hpp"
#include "orison/lowering/concurrency_emitter.hpp"
#include "orison/lowering/concurrency_plan.hpp"
#include "orison/lowering/concurrency_runtime.hpp"
#include "orison/lowering/direct_dynamic_array_receiver.hpp"
#include "orison/lowering/dynamic_array_cleanup_plan.hpp"
#include "orison/lowering/dynamic_array_runtime.hpp"
#include "orison/lowering/expression_emitter.hpp"
#include "orison/lowering/fixed_array_bounds.hpp"
#include "orison/lowering/for_loop_lowering.hpp"
#include "orison/lowering/generic_call_resolution.hpp"
#include "orison/lowering/llvm_cfg.hpp"
#include "orison/lowering/llvm_names.hpp"
#include "orison/lowering/lowered_value.hpp"
#include "orison/lowering/lowering_diagnostics.hpp"
#include "orison/lowering/lowering_failure_lifecycle.hpp"
#include "orison/lowering/member_call_receiver.hpp"
#include "orison/lowering/maybe_value_emitter.hpp"
#include "orison/lowering/ownership_transfer.hpp"
#include "orison/lowering/runtime_index_expression.hpp"
#include "orison/lowering/source_type_queries.hpp"
#include "orison/lowering/statement_body_lowering.hpp"
#include "orison/lowering/statement_pointer_adapter.hpp"
#include "orison/lowering/type_lowering.hpp"
#include "orison/lowering/while_emitter.hpp"

#include "orison/semantics/drop_model.hpp"

#include <algorithm>
#include <ranges>
#include <cctype>
#include <limits>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace orison::lowering {
namespace {

struct FixedArraySourceType {
    std::string element_source_type_name;
    std::size_t length = 0;
};

auto lower_prefix_statement(
    syntax::StatementSyntax const& statement,
    std::string_view expected_llvm_type,
    IntegerSignedness expected_signedness,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> bool;

auto plan_lowered_local_dynamic_array_cleanup(
    std::string_view owner_name,
    std::string_view source_type_name,
    std::string descriptor_storage_name,
    std::size_t source_line,
    LoweringEmissionContext const& context
) -> std::optional<DynamicArrayDescriptorCleanupPlan> {
    auto cleanup_plan = plan_dynamic_array_descriptor_cleanup(
        owner_name,
        source_type_name,
        context.lowering
    );
    if (!cleanup_plan.has_value()) {
        return std::nullopt;
    }
    cleanup_plan->descriptor_storage_name = std::move(descriptor_storage_name);
    cleanup_plan->descriptor_storage_status = DynamicArrayDescriptorStorageStatus::lowered_local_descriptor;
    cleanup_plan->source_line = source_line;
    return cleanup_plan;
}

auto lower_prefix_statement_block(
    std::span<syntax::StatementSyntax const* const> statements,
    std::string_view expected_llvm_type,
    IntegerSignedness expected_signedness,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> bool {
    for (auto index = std::size_t {0}; index < statements.size(); ++index) {
        auto const* statement = statements[index];
        auto tail_scope = SiblingStatementTailScope {
            session.state,
            statements,
            index,
        };
        if (statement == nullptr ||
            !lower_prefix_statement(
                *statement,
                expected_llvm_type,
                expected_signedness,
                context,
                session,
                diagnostics,
                output
            )) {
            return false;
        }
    }
    return true;
}

auto is_thread_expression(syntax::ExpressionSyntax const& expression) -> bool {
    return expression.kind == syntax::ExpressionKind::thread;
}

auto is_statically_indexed_aggregate_projection(
    syntax::ExpressionSyntax const& expression
) -> bool {
    auto path = collect_named_aggregate_path(expression);
    if (!path.has_value()) {
        return false;
    }

    auto contains_index = false;
    for (auto const& step : path->steps) {
        if (step.kind != AggregatePathStepKind::index) {
            continue;
        }
        if (step.index_expression == nullptr ||
            !decimal_integer_literal_text(*step.index_expression).has_value()) {
            return false;
        }
        contains_index = true;
    }
    return contains_index;
}

auto is_indexed_aggregate_projection(
    syntax::ExpressionSyntax const& expression
) -> bool {
    auto path = collect_named_aggregate_path(expression);
    return path.has_value() && std::ranges::any_of(
        path->steps,
        [](AggregatePathStep const& step) {
            return step.kind == AggregatePathStepKind::index;
        }
    );
}

auto is_aggregate_projection(
    syntax::ExpressionSyntax const& expression
) -> bool {
    auto path = collect_named_aggregate_path(expression);
    return path.has_value() && !path->steps.empty();
}

auto owned_aggregate_projection_access_diagnostic(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    LoweringEmissionContext const& emission_context,
    FunctionLoweringState& state,
    AggregateProjectionAccessIntent intent
) -> std::string {
    auto plan = describe_named_aggregate_projection_access(
        expression,
        context,
        state,
        intent == AggregateProjectionAccessIntent::explicit_transfer
            ? AggregateProjectionAccessIntent::value_read
            : intent
    );
    if (intent == AggregateProjectionAccessIntent::explicit_transfer &&
        plan.status == AggregateProjectionAccessStatus::requires_explicit_boundary) {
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

auto reject_owned_aggregate_projection_access(
    syntax::ExpressionSyntax const& expression,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    AggregateProjectionAccessIntent intent
) -> bool {
    auto diagnostic = owned_aggregate_projection_access_diagnostic(
        expression,
        context.lowering,
        context,
        session.state,
        intent
    );
    if (diagnostic.empty()) {
        return false;
    }

    record_expression_lowering_failure(
        session.failures,
        ExpressionLoweringFailureReason::unsupported_expression,
        std::move(diagnostic)
    );
    return true;
}

auto is_task_expression(syntax::ExpressionSyntax const& expression) -> bool {
    return expression.kind == syntax::ExpressionKind::task;
}

auto is_dynamic_array_default_constructor(syntax::ExpressionSyntax const& expression) -> bool {
    return expression.kind == syntax::ExpressionKind::call &&
        expression.left != nullptr &&
        expression.left->kind == syntax::ExpressionKind::name &&
        expression.left->text == "DynamicArray" &&
        expression.arguments.empty();
}

auto is_moved_owned_dynamic_array_binding(
    std::string_view owner_name,
    FunctionLoweringState const& state
) -> bool {
    auto name = std::string(owner_name);
    auto source_type = state.source_type_names.find(name);
    return source_type != state.source_type_names.end() &&
        dynamic_array_element_source_type_name(source_type->second).has_value() &&
        is_owned_binding_consumed(state.ownership_transfers, name);
}

auto is_dynamic_array_source_type(std::string_view source_type_name) -> bool {
    auto sequence = dynamic_sequence_source_type(source_type_name);
    return sequence.has_value() && sequence->kind == DynamicSequenceKind::dynamic_array;
}

auto is_bound_dynamic_array_parameter(
    std::string_view owner_name,
    FunctionLoweringState const& state
) -> bool {
    auto const name = std::string {owner_name};
    if (std::ranges::find(state.parameter_names, name) == state.parameter_names.end()) {
        return false;
    }

    auto source_type = state.source_type_names.find(name);
    return source_type != state.source_type_names.end() &&
        is_dynamic_array_source_type(source_type->second);
}

auto consumed_owned_push_argument_name(
    syntax::ExpressionSyntax const& argument,
    std::string_view expected_source_type,
    LoweringEmissionContext const& context,
    FunctionLoweringSession const& session
) -> std::optional<std::string> {
    if (!is_owned_transfer_source_type(expected_source_type, context.lowering)) {
        return std::nullopt;
    }

    if (argument.kind == syntax::ExpressionKind::name) {
        auto actual_source_type = session.state.source_type_names.find(argument.text);
        if (actual_source_type != session.state.source_type_names.end() &&
            actual_source_type->second == expected_source_type) {
            return argument.text;
        }
        return std::nullopt;
    }

    auto path = collect_named_aggregate_path(argument);
    if (!path.has_value() || path->base_expression == nullptr) {
        return std::nullopt;
    }

    auto field_names = std::vector<std::string> {};
    field_names.reserve(path->steps.size());
    for (auto const& step : path->steps) {
        if (step.kind != AggregatePathStepKind::member) {
            return std::nullopt;
        }
        field_names.push_back(step.field_name);
    }

    auto owner_source_type = session.state.source_type_names.find(path->base_expression->text);
    if (owner_source_type == session.state.source_type_names.end()) {
        return std::nullopt;
    }

    auto transfer = owned_record_member_path_transfer(
        path->base_expression->text,
        owner_source_type->second,
        field_names,
        context.lowering
    );
    if (!transfer.has_value() || transfer->source_type_name != expected_source_type) {
        return std::nullopt;
    }

    return transfer->binding_name;
}

auto normalize_fixed_array_element_owner_name(std::string_view owner_name) -> std::string {
    auto output = std::string {};
    output.reserve(owner_name.size());

    for (auto index = std::size_t {0}; index < owner_name.size();) {
        auto const segment_start = index == 0 || owner_name[index - 1] == '.';
        if (segment_start && owner_name.substr(index, 7) == "element") {
            auto cursor = index + 7;
            auto saw_digit = false;
            while (cursor < owner_name.size() &&
                   std::isdigit(static_cast<unsigned char>(owner_name[cursor])) != 0) {
                saw_digit = true;
                ++cursor;
            }
            if (saw_digit && (cursor == owner_name.size() || owner_name[cursor] == '.')) {
                output += "element";
                index = cursor;
                continue;
            }
        }

        output.push_back(owner_name[index]);
        ++index;
    }

    return output;
}

auto authorized_dynamic_array_element_owned_cleanup_symbol_name(
    std::string_view owner_name,
    std::string_view element_source_type_name,
    LoweringEmissionContext const& context
) -> std::optional<std::string> {
    auto symbol_name = semantics::owned_cleanup_abi_symbol_name(
        context.lowering.package_name,
        element_source_type_name
    );
    auto element_owner_name = std::string {owner_name};
    element_owner_name += ".element";
    auto const normalized_element_owner_name = normalize_fixed_array_element_owner_name(element_owner_name);
    for (auto const& authorization : context.options.semantic_owned_cleanup_lowering_authorizations) {
        if (authorization.authorized &&
            authorization.site.source_type_name == element_source_type_name &&
            authorization.site.abi_symbol_name == symbol_name &&
            (authorization.site.owner_name == element_owner_name ||
             normalize_fixed_array_element_owner_name(authorization.site.owner_name) == normalized_element_owner_name ||
             (owner_name.starts_with("dynamic_array_receiver_aggregate_tmp") &&
              element_owner_name.ends_with(".element")) ||
             owner_name == "this")) {
            return symbol_name;
        }
    }
    return std::nullopt;
}

auto has_authorized_dynamic_array_element_owned_cleanup_type(
    std::string_view element_source_type_name,
    LoweringEmissionContext const& context
) -> bool {
    auto symbol_name = semantics::owned_cleanup_abi_symbol_name(
        context.lowering.package_name,
        element_source_type_name
    );
    for (auto const& authorization : context.options.semantic_owned_cleanup_lowering_authorizations) {
        if (authorization.authorized &&
            authorization.site.source_type_name == element_source_type_name &&
            authorization.site.abi_symbol_name == symbol_name) {
            return true;
        }
    }
    return false;
}

auto aggregate_assignment_target_failure(
    std::string_view operation,
    AggregatePathError error
) -> std::string {
    return "lowering aggregate assignment " + std::string(operation) + " failed: " +
        std::string(render_aggregate_path_error(error));
}

auto emit_view_descriptor_field_projection(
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

auto lower_dynamic_array_default_construction(
    syntax::StatementSyntax const& statement,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    bool mutable_binding
) -> bool {
    if (!context.options.enable_dynamic_array_construction_lowering ||
        statement.annotated_type.name.empty()) {
        return false;
    }

    auto source_type_name = render_source_type_name(statement.annotated_type);
    if (!is_dynamic_array_source_type(source_type_name) ||
        !is_dynamic_array_default_constructor(statement.expression)) {
        return false;
    }

    auto plan = plan_dynamic_array_construction(source_type_name, 0, context.lowering);
    if (!plan.has_value()) {
        diagnostics.error(statement.line, "source dynamic array construction could not be planned");
        return true;
    }
    plan->owner_name = statement.name;

    auto allocation = next_llvm_local_value_name(
        statement.name + ".dynamic_array_alloc",
        session.state.local_name_counts
    );
    auto storage = next_llvm_local_value_name(
        statement.name + ".addr",
        session.state.local_name_counts
    );
    auto storage_name = storage;
    output << emit_dynamic_array_allocation_call(*plan, allocation);
    output << emit_dynamic_array_descriptor_binding(*plan, storage, allocation);

    auto descriptor_type = std::string {dynamic_array_descriptor_llvm_type()};
    auto lowered_type = LoweredType {
        .type = descriptor_type,
        .signedness = IntegerSignedness::not_integer,
    };
    if (mutable_binding) {
        session.state.mutable_bindings[statement.name] = MutableBinding {
            .type = std::move(lowered_type),
            .storage = storage_name,
        };
    } else {
        session.state.immutable_bindings[statement.name] = LoweredExpression {
            .type = descriptor_type,
            .value = allocation,
            .signedness = IntegerSignedness::not_integer,
        };
        session.state.addressable_bindings[statement.name] = AddressableBinding {
            .type = std::move(lowered_type),
            .storage = storage_name,
        };
    }
    session.state.source_type_names[statement.name] = std::move(source_type_name);
    auto cleanup_plan = plan_lowered_local_dynamic_array_cleanup(
        statement.name,
        session.state.source_type_names[statement.name],
        std::move(storage_name),
        statement.line,
        context
    );
    if (!cleanup_plan.has_value()) {
        diagnostics.error(statement.line, "source dynamic array cleanup could not be planned");
        return true;
    }
    session.state.dynamic_array_local_cleanup_plans.push_back(std::move(*cleanup_plan));
    return true;
}

auto seed_dynamic_array_local_cleanup_plan(
    std::string_view owner_name,
    std::size_t source_line,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics
) -> bool {
    auto const source_type = session.state.source_type_names.find(std::string(owner_name));
    if (source_type == session.state.source_type_names.end() ||
        !is_dynamic_array_source_type(source_type->second)) {
        return true;
    }
    if (auto existing = std::find_if(
            session.state.dynamic_array_local_cleanup_plans.begin(),
            session.state.dynamic_array_local_cleanup_plans.end(),
            [&](DynamicArrayDescriptorCleanupPlan const& plan) {
                return plan.owner_name == owner_name &&
                    plan.source_type_name == source_type->second &&
                    plan.descriptor_storage_status ==
                        DynamicArrayDescriptorStorageStatus::lowered_local_descriptor;
            }
        ); existing != session.state.dynamic_array_local_cleanup_plans.end()) {
        return true;
    }

    auto storage = aggregate_storage_for_name(owner_name, session.state);
    if (!storage.has_value()) {
        return true;
    }

    auto cleanup_plan = plan_lowered_local_dynamic_array_cleanup(
        owner_name,
        source_type->second,
        std::move(*storage),
        source_line,
        context
    );
    if (!cleanup_plan.has_value()) {
        diagnostics.error(source_line, "source dynamic array cleanup could not be planned");
        return false;
    }
    session.state.dynamic_array_local_cleanup_plans.push_back(std::move(*cleanup_plan));
    return true;
}

auto parse_size_literal(std::string_view text) -> std::optional<std::size_t> {
    if (text.empty()) {
        return std::nullopt;
    }

    auto value = std::size_t {0};
    for (auto const character : text) {
        if (character < '0' || character > '9') {
            return std::nullopt;
        }
        auto const digit = static_cast<std::size_t>(character - '0');
        if (value > (std::numeric_limits<std::size_t>::max() - digit) / 10) {
            return std::nullopt;
        }
        value = value * 10 + digit;
    }
    return value;
}

auto fixed_array_source_type(std::string_view type_name) -> std::optional<FixedArraySourceType> {
    constexpr auto prefix = std::string_view {"Array<"};
    if (!type_name.starts_with(prefix) || !type_name.ends_with(">") ||
        type_name.size() <= prefix.size() + 1) {
        return std::nullopt;
    }

    auto arguments = split_top_level_generic_arguments(
        type_name.substr(prefix.size(), type_name.size() - prefix.size() - 1)
    );
    if (arguments.size() != 2 || arguments[0].empty() || arguments[1].empty()) {
        return std::nullopt;
    }

    auto length = parse_size_literal(arguments[1]);
    if (!length.has_value()) {
        return std::nullopt;
    }

    return FixedArraySourceType {
        .element_source_type_name = std::move(arguments[0]),
        .length = *length,
    };
}

auto seed_dynamic_array_cleanup_plan_for_storage(
    std::string_view owner_name,
    std::string_view source_type_name,
    std::string descriptor_storage_name,
    std::size_t source_line,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics
) -> bool {
    auto existing = std::find_if(
        session.state.dynamic_array_local_cleanup_plans.begin(),
        session.state.dynamic_array_local_cleanup_plans.end(),
        [&](DynamicArrayDescriptorCleanupPlan const& plan) {
            return plan.owner_name == owner_name &&
                plan.source_type_name == source_type_name &&
                plan.descriptor_storage_status == DynamicArrayDescriptorStorageStatus::lowered_local_descriptor;
        }
    );
    if (existing != session.state.dynamic_array_local_cleanup_plans.end()) {
        return true;
    }

    auto cleanup_plan = plan_lowered_local_dynamic_array_cleanup(
        owner_name,
        source_type_name,
        std::move(descriptor_storage_name),
        source_line,
        context
    );
    if (!cleanup_plan.has_value()) {
        diagnostics.error(source_line, "source nested dynamic array cleanup could not be planned");
        return false;
    }
    session.state.dynamic_array_local_cleanup_plans.push_back(std::move(*cleanup_plan));
    return true;
}

auto cleanup_array_type(
    std::string_view source_type,
    LoweringEmissionContext const& context
) -> std::optional<FixedArraySourceType> {
    auto resolved = resolved_source_type_alias_name(source_type, context.lowering);
    return resolved ? fixed_array_source_type(*resolved) : std::nullopt;
}

auto source_type_has_dynamic_array_cleanup_descendant(
    std::string_view source_type_name,
    LoweringEmissionContext const& context,
    std::size_t depth = 0
) -> bool {
    if (depth > 16) {
        return false;
    }
    if (is_dynamic_array_source_type(source_type_name)) {
        return true;
    }
    if (auto array = cleanup_array_type(source_type_name, context)) {
        return source_type_has_dynamic_array_cleanup_descendant(
            array->element_source_type_name,
            context,
            depth + 1
        );
    }
    auto const record = context.lowering.records.find(std::string(source_type_name));
    if (record == context.lowering.records.end()) {
        return false;
    }
    return std::any_of(
        record->second.fields.begin(),
        record->second.fields.end(),
        [&](LoweredRecordField const& field) {
            return source_type_has_dynamic_array_cleanup_descendant(
                field.source_type_name,
                context,
                depth + 1
            );
        }
    );
}

auto seed_record_type_dynamic_array_local_cleanup_plans(
    std::string_view owner_name,
    std::string_view source_type_name,
    std::string_view storage_name,
    std::size_t source_line,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    std::size_t depth = 0
) -> bool {
    if (depth > 16) {
        return true;
    }

    if (auto array = cleanup_array_type(source_type_name, context)) {
        auto array_type = lowered_type_for_source_type_name(source_type_name, context.lowering);
        auto element_type = lowered_type_for_source_type_name(array->element_source_type_name, context.lowering);
        if (!array_type.has_value() || !element_type.has_value()) {
            diagnostics.error(source_line, "source record-field array cleanup could not be planned");
            return false;
        }

        auto const element_is_dynamic_array = is_dynamic_array_source_type(array->element_source_type_name);
        auto const element_needs_cleanup = source_type_has_dynamic_array_cleanup_descendant(
            array->element_source_type_name,
            context,
            depth + 1
        );
        if (!element_needs_cleanup) {
            return true;
        }

        for (auto index = std::size_t {0}; index < array->length; ++index) {
            auto element_owner_name = std::string {owner_name};
            element_owner_name += ".element";
            element_owner_name += std::to_string(index);
            auto element_pointer = "%" + element_owner_name + ".addr" +
                std::to_string(session.state.next_temporary_index++);
            output << "  " << element_pointer << " = getelementptr " << array_type->type;
            output << ", ptr " << storage_name << ", i64 0, i64 " << index << "\n";

            if (element_is_dynamic_array) {
                if (!seed_dynamic_array_cleanup_plan_for_storage(
                        element_owner_name,
                        array->element_source_type_name,
                        element_pointer,
                        source_line,
                        context,
                        session,
                        diagnostics
                    )) {
                    return false;
                }
                continue;
            }

            if (!seed_record_type_dynamic_array_local_cleanup_plans(
                    element_owner_name,
                    array->element_source_type_name,
                    element_pointer,
                    source_line,
                    context,
                    session,
                    diagnostics,
                    output,
                    depth + 1
                )) {
                return false;
            }
        }
        return true;
    }

    auto const record = context.lowering.records.find(std::string(source_type_name));
    if (record == context.lowering.records.end()) {
        return true;
    }

    for (auto const& field : record->second.fields) {
        auto const field_is_dynamic_array = is_dynamic_array_source_type(field.source_type_name);
        auto const field_needs_cleanup = source_type_has_dynamic_array_cleanup_descendant(
            field.source_type_name,
            context,
            depth + 1
        );
        if (!field_needs_cleanup) {
            continue;
        }

        auto field_owner_name = std::string {owner_name};
        field_owner_name += ".";
        field_owner_name += field.name;
        auto field_pointer = "%" + field_owner_name + ".addr" +
            std::to_string(session.state.next_temporary_index++);
        output << "  " << field_pointer << " = getelementptr " << record->second.llvm_type_name;
        output << ", ptr " << storage_name << ", i32 0, i32 " << field.index << "\n";

        if (field_is_dynamic_array) {
            if (!seed_dynamic_array_cleanup_plan_for_storage(
                    field_owner_name,
                    field.source_type_name,
                    field_pointer,
                    source_line,
                    context,
                    session,
                    diagnostics
                )) {
                return false;
            }
            continue;
        }

        if (!seed_record_type_dynamic_array_local_cleanup_plans(
                field_owner_name,
                field.source_type_name,
                field_pointer,
                source_line,
                context,
                session,
                diagnostics,
                output,
                depth + 1
            )) {
            return false;
        }
    }
    return true;
}

auto owned_record_array_shape(
    std::string_view source_type,
    LoweringEmissionContext const& context,
    std::size_t depth = 0
) -> std::optional<std::string> {
    if (depth > 16) {
        return std::nullopt;
    }
    auto resolved = resolved_source_type_alias_name(source_type, context.lowering);
    if (!resolved) {
        return std::nullopt;
    }
    auto array = fixed_array_source_type(*resolved);
    if (!array) {
        return std::nullopt;
    }
    auto const& element = array->element_source_type_name;
    if (context.lowering.records.contains(element)) {
        if (source_type_has_dynamic_array_cleanup_descendant(element, context, depth + 1)) {
            return resolved;
        }
        return std::nullopt;
    }
    auto nested = owned_record_array_shape(element, context, depth + 1);
    if (!nested) {
        return std::nullopt;
    }
    return "Array<" + *nested + ", " + std::to_string(array->length) + ">";
}

auto seed_record_field_dynamic_array_local_cleanup_plans(
    std::string_view owner_name,
    std::size_t source_line,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> bool {
    auto const source_type = session.state.source_type_names.find(std::string(owner_name));
    if (source_type == session.state.source_type_names.end()) {
        return true;
    }
    auto storage = aggregate_storage_for_name(owner_name, session.state);
    if (!storage.has_value()) {
        return true;
    }

    // BranchBindingScope restores the outer plans on fallthrough. Keep them
    // distinct here so a return inside the shadowing scope still releases both.
    if (auto shape = owned_record_array_shape(source_type->second, context)) {
        // Keep the array shape available to both plan creation and scope exit.
        source_type->second = std::move(*shape);
        for (auto const& local : session.state.active_owned_locals | std::views::reverse) {
            if (local.owner_name != owner_name || local.storage == *storage) {
                continue;
            }
            auto const prefix = local.owner_name + ".";
            auto const hidden_owner = ".shadow." + local.storage.substr(1);
            for (auto& plan : session.state.dynamic_array_local_cleanup_plans) {
                if (plan.owner_name.starts_with(prefix)) {
                    plan.owner_name = hidden_owner + plan.owner_name.substr(owner_name.size());
                }
            }
            break;
        }
    }

    return seed_record_type_dynamic_array_local_cleanup_plans(
        owner_name,
        source_type->second,
        *storage,
        source_line,
        context,
        session,
        diagnostics,
        output
    );
}

}  // namespace

auto fixed_array_parameter_owns_record_storage(
    std::string_view source_type,
    LoweringEmissionContext const& context
) -> bool {
    return owned_record_array_shape(source_type, context).has_value();
}

auto seed_local_cleanup_plans(
    std::string_view owner_name,
    std::size_t source_line,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> bool {
    auto const cleanup_plan_count = session.state.dynamic_array_local_cleanup_plans.size();
    if (!seed_dynamic_array_local_cleanup_plan(
        owner_name,
        source_line,
        context,
        session,
        diagnostics
    ) || !seed_record_field_dynamic_array_local_cleanup_plans(
            owner_name,
            source_line,
            context,
            session,
            diagnostics,
            output
        )) {
        return false;
    }

    auto const source_type = session.state.source_type_names.find(std::string(owner_name));
    auto const storage = aggregate_storage_for_name(owner_name, session.state);
    auto const record_has_new_cleanup_plan =
        session.state.dynamic_array_local_cleanup_plans.size() > cleanup_plan_count &&
        source_type != session.state.source_type_names.end() &&
        context.lowering.records.contains(source_type->second);
    auto const fixed_array_element = source_type == session.state.source_type_names.end()
        ? std::optional<std::string> {}
        : array_element_source_type_name(source_type->second);
    auto fixed_array_leaf_element = fixed_array_element;
    while (fixed_array_leaf_element.has_value()) {
        auto nested_element = array_element_source_type_name(*fixed_array_leaf_element);
        if (!nested_element.has_value()) {
            break;
        }
        fixed_array_leaf_element = std::move(nested_element);
    }
    auto const fixed_array_has_new_cleanup_plan =
        session.state.dynamic_array_local_cleanup_plans.size() > cleanup_plan_count &&
        fixed_array_leaf_element.has_value() &&
        context.lowering.records.contains(*fixed_array_leaf_element);
    auto const fixed_array_has_owned_choice_element =
        fixed_array_leaf_element.has_value() &&
        context.lowering.choices.contains(*fixed_array_leaf_element) &&
        !is_trivially_finalizable_source_type(*fixed_array_leaf_element, context.lowering);
    auto const fixed_array_has_owned_maybe_element =
        fixed_array_leaf_element.has_value() &&
        maybe_payload_source_type_name(*fixed_array_leaf_element).has_value() &&
        !is_trivially_finalizable_source_type(*fixed_array_leaf_element, context.lowering);
    auto const owned_choice = source_type != session.state.source_type_names.end() &&
        context.lowering.choices.contains(source_type->second) &&
        !is_trivially_finalizable_source_type(source_type->second, context.lowering);
    auto const owned_maybe = source_type != session.state.source_type_names.end() &&
        maybe_payload_source_type_name(source_type->second).has_value() &&
        !is_trivially_finalizable_source_type(source_type->second, context.lowering);
    auto const direct_dynamic_array =
        source_type != session.state.source_type_names.end() &&
        is_dynamic_array_source_type(source_type->second) &&
        owner_has_local_dynamic_array_cleanup_plan(owner_name, session.state);
    auto const active_storage = storage.has_value() && std::ranges::any_of(
        session.state.active_owned_locals,
        [&](ActiveOwnedLocal const& local) { return local.storage == *storage; }
    );
    if ((direct_dynamic_array || record_has_new_cleanup_plan || fixed_array_has_new_cleanup_plan ||
         fixed_array_has_owned_choice_element || fixed_array_has_owned_maybe_element ||
         owned_choice || owned_maybe) &&
        storage.has_value() && !active_storage) {
        session.state.active_owned_locals.push_back(ActiveOwnedLocal {
            .owner_name = std::string(owner_name),
            .storage = *storage,
        });
    }
    return true;
}

namespace {

auto binary_instruction_for_assignment_operator(
    std::string const& assignment_operator,
    std::string const& llvm_type,
    IntegerSignedness signedness
) -> std::optional<std::string_view> {
    auto const is_float = llvm_type == "float" || llvm_type == "double";
    if (assignment_operator == "+=") {
        return is_float ? std::string_view {"fadd"} : std::string_view {"add"};
    }
    if (assignment_operator == "-=") {
        return is_float ? std::string_view {"fsub"} : std::string_view {"sub"};
    }
    if (assignment_operator == "*=") {
        return is_float ? std::string_view {"fmul"} : std::string_view {"mul"};
    }
    if (assignment_operator == "/=") {
        if (is_float) {
            return std::string_view {"fdiv"};
        }
        if (signedness == IntegerSignedness::not_integer) {
            return std::nullopt;
        }
        return signedness == IntegerSignedness::signed_integer
            ? std::string_view {"sdiv"}
            : std::string_view {"udiv"};
    }
    if (assignment_operator == "%=") {
        if (signedness == IntegerSignedness::not_integer) {
            return std::nullopt;
        }
        return signedness == IntegerSignedness::signed_integer
            ? std::string_view {"srem"}
            : std::string_view {"urem"};
    }
    return std::nullopt;
}

auto lower_thread_let_statement(
    syntax::StatementSyntax const& statement,
    ConcurrencyPlanKind expected_kind,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> bool {
    auto const expression_name = expected_kind == ConcurrencyPlanKind::thread
        ? std::string_view {"thread"}
        : std::string_view {"task"};
    if (session.semantics == nullptr) {
        diagnostics.error(
            statement.line,
            "lowering " + std::string(expression_name) + " expressions requires semantic capture analysis"
        );
        return false;
    }

    // Unrolling revisits one source site in the same function specialization.
    auto& state = session.state;
    auto const reuse_storage = state.loop_cleanup_statement == &statement;
    auto local_storage = LoopWorkerStorage {};
    auto& storage = reuse_storage ? state.loop_worker_storage[&statement] : local_storage;
    auto const first_emission = storage.environment.empty();
    if (first_emission) {
        storage.ordinal = state.next_concurrency_ordinal++;
    }
    auto plan = plan_concurrency_expression(
        statement.expression,
        session.enclosing_symbol_name,
        storage.ordinal,
        context,
        session.state,
        *session.semantics
    );
    if (!plan.has_value() || plan->kind != expected_kind) {
        diagnostics.error(
            statement.line,
            "lowering does not yet support this " + std::string(expression_name) + " expression"
        );
        return false;
    }
    if (first_emission) {
        apply_drop_cleanup_authorization_options(plan->cleanup.owned_cleanup, context.options);
        auto thunk_definition = emit_concurrency_entry_thunk(
            *plan,
            statement.expression,
            context,
            session,
            diagnostics
        );
        if (!thunk_definition.has_value()) {
            return false;
        }
        queue_concurrency_function_definitions(
            *plan,
            std::move(*thunk_definition),
            emit_concurrency_cleanup_thunk(*plan),
            statement.line,
            state
        );
    }

    auto const binding_prefix = statement.name + "." + std::string(expression_name);
    auto allocate_storage = [&](std::string const& suffix, std::string const& type) {
        auto name = next_llvm_local_value_name(binding_prefix + suffix, state.local_name_counts);
        auto allocation = "  " + name + " = alloca " + type + "\n";
        if (reuse_storage) {
            state.function_entry_allocations.push_back(std::move(allocation));
        } else {
            output << allocation;
        }
        return name;
    };
    if (first_emission) {
        storage.environment = allocate_storage(".env", plan->environment_layout.llvm_type);
    }
    auto capture_store_result = emit_concurrency_capture_environment_stores(
        *plan,
        storage.environment,
        session.state,
        output
    );
    if (capture_store_result == ConcurrencyCaptureStoreEmissionResult::unsupported_capture_type) {
        diagnostics.error(
            statement.line,
            "lowering does not yet support this " + std::string(expression_name) + " capture type"
        );
        return false;
    }
    if (capture_store_result == ConcurrencyCaptureStoreEmissionResult::missing_capture_source) {
        diagnostics.error(
            statement.line,
            "lowering does not yet support this " + std::string(expression_name) + " capture source"
        );
        return false;
    }

    if (first_emission && plan->result_type.type != "void") {
        storage.result = allocate_storage(".result", plan->result_storage.llvm_type);
    }
    auto handle_name = next_llvm_local_value_name(statement.name, session.state.local_name_counts);
    emit_concurrency_spawn(*plan, handle_name, storage.environment, storage.result, output);

    auto const spawn_block_index = next_llvm_block_index(session.state.next_block_index);
    auto const spawn_failed_block = llvm_block_name(binding_prefix + ".spawn_failed", spawn_block_index);
    auto const spawn_ok_block = llvm_block_name(binding_prefix + ".spawn_ok", spawn_block_index);
    emit_concurrency_spawn_failure_check(
        handle_name,
        spawn_failed_block,
        spawn_ok_block,
        session.state,
        output
    );
    session.state.current_block = spawn_ok_block;

    register_concurrency_binding(
        expected_kind,
        statement.name,
        std::move(handle_name),
        storage.result,
        plan->result_type,
        plan->result_source_type_name,
        statement.line,
        session.state
    );
    return true;
}

struct LoweredAssignmentTarget {
    LoweredType type;
    std::string pointer;
    std::optional<std::string> source_type_name;
    std::optional<std::string> owner_name;
    std::optional<std::string> ownership_owner_name;
    bool consumes_owned_value_on_store = false;
};

auto lower_exclusive_view_index_assignment_target(
    syntax::ExpressionSyntax const& target,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> std::optional<LoweredAssignmentTarget> {
    if (target.kind != syntax::ExpressionKind::index_access ||
        target.left == nullptr ||
        target.arguments.size() != 1) {
        return std::nullopt;
    }

    auto const& base = *target.left;
    auto const field = base.kind == syntax::ExpressionKind::member_access;
    auto owner_name = base.text;
    auto source_type = std::optional<std::string> {};
    auto invalid_index = std::optional<std::size_t> {};
    if (field) {
        auto path = collect_named_aggregate_path(base);
        if (!path) {
            return std::nullopt;
        }
        owner_name = path->base_expression->text;
        auto root = session.state.source_type_names.find(owner_name);
        if (root == session.state.source_type_names.end() ||
            (owner_name == "this" && !session.state.exclusive_receiver_bindings.contains("this"))) {
            return std::nullopt;
        }
        source_type = root->second;
        for (auto const& step : path->steps) {
            if (step.kind == AggregatePathStepKind::index) {
                auto array = fixed_array_source_type(*source_type);
                if (!array || !step.index_expression) {
                    return std::nullopt;
                }
                // Descriptor lowering checks runtime indices but skips decimal literals.
                if (auto literal = decimal_integer_literal_text(*step.index_expression)) {
                    auto index = parse_size_literal(*literal);
                    if (!index || *index >= array->length) {
                        invalid_index = step.index_expression->line;
                    }
                }
                source_type = std::move(array->element_source_type_name);
                owner_name += ".element";
                continue;
            }
            auto record = context.lowering.records.find(*source_type);
            if (record == context.lowering.records.end()) {
                return std::nullopt;
            }
            auto const* member = find_record_field(record->second, step.field_name);
            if (!member) {
                return std::nullopt;
            }
            source_type = member->source_type_name;
            owner_name += "." + step.field_name;
        }
    } else if (base.kind == syntax::ExpressionKind::name) {
        source_type = source_type_name_for_expression(base, context.lowering, session.state);
    } else {
        return std::nullopt;
    }
    if (!source_type) {
        return std::nullopt;
    }
    auto sequence = dynamic_sequence_source_type(*source_type);
    if (!sequence.has_value() || sequence->kind != DynamicSequenceKind::exclusive_view) {
        if (field && sequence && !sequence->owns_storage) {
            diagnostics.error(target.line, "indexed assignment through a view field requires exclusive View<T>");
        }
        return std::nullopt;
    }

    if (invalid_index) {
        diagnostics.error(*invalid_index, "fixed-array index out of bounds in view field assignment");
        return std::nullopt;
    }
    auto element_type = lowered_type_for_source_type_name(
        sequence->element_source_type_name,
        context.lowering
    );
    if (!element_type.has_value()) {
        diagnostics.error(target.line, "lowering exclusive View assignment element type is unsupported");
        return std::nullopt;
    }

    auto lowered_base = lower_expression(
        *target.left,
        std::string {view_descriptor_llvm_type()},
        IntegerSignedness::not_integer,
        context,
        session,
        output
    );
    if (!lowered_base.has_value()) {
        diagnostics.error(
            target.line,
            append_expression_lowering_failure(
                "lowering exclusive View assignment target failed",
                session.failures.expression
            )
        );
        return std::nullopt;
    }

    auto lowered_index = lower_expression(
        target.arguments.front(),
        "i64",
        IntegerSignedness::unsigned_integer,
        context,
        session,
        output
    );
    if (!lowered_index.has_value()) {
        diagnostics.error(
            target.line,
            append_expression_lowering_failure(
                "lowering exclusive View assignment index failed",
                session.failures.expression
            )
        );
        return std::nullopt;
    }

    auto prefix = "%" + owner_name + ".view_assign" +
        std::to_string(session.state.next_temporary_index++);
    output << emit_view_descriptor_field_projection(prefix + ".data", lowered_base->value, 0);
    output << emit_view_descriptor_field_projection(prefix + ".length", lowered_base->value, 1);
    output << emit_dynamic_array_bounds_check(
        prefix + ".in_bounds",
        lowered_index->value,
        prefix + ".length",
        DynamicArrayBoundsCheckKind::index_within_length
    );
    auto block_index = next_llvm_block_index(session.state.next_block_index);
    auto value_block = llvm_block_name("view.assign.in_bounds", block_index);
    auto failure_block = llvm_block_name("view.assign.out_of_bounds", block_index);
    emit_llvm_conditional_branch(output, prefix + ".in_bounds", value_block, failure_block);
    emit_llvm_block_label(output, failure_block);
    output << "  call void @__orison_dynamic_array_bounds_failed()\n";
    emit_llvm_unreachable(output);
    emit_llvm_block_label(output, value_block);
    session.state.current_block = value_block;
    output << "  " << prefix << ".element.addr = getelementptr " << element_type->type;
    output << ", ptr " << prefix << ".data, i64 " << lowered_index->value << "\n";

    return LoweredAssignmentTarget {
        .type = std::move(*element_type),
        .pointer = prefix + ".element.addr",
        .source_type_name = sequence->element_source_type_name,
    };
}

auto lower_dynamic_array_index_assignment_target(
    syntax::ExpressionSyntax const& target,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> std::optional<LoweredAssignmentTarget> {
    if (target.kind != syntax::ExpressionKind::index_access ||
        target.left == nullptr ||
        target.left->kind != syntax::ExpressionKind::name ||
        target.arguments.size() != 1) {
        return std::nullopt;
    }

    auto const& owner_name = target.left->text;
    if (is_moved_owned_dynamic_array_binding(owner_name, session.state)) {
        diagnostics.error(target.line, "use after move: " + owner_name);
        return std::nullopt;
    }
    auto const owner_is_mutable_local = session.state.mutable_bindings.contains(owner_name);
    auto const owner_is_exclusive_receiver =
        owner_name == "this" && session.state.exclusive_receiver_bindings.contains(owner_name);
    if (!owner_is_mutable_local && !owner_is_exclusive_receiver) {
        if (!is_bound_dynamic_array_parameter(owner_name, session.state)) {
            return std::nullopt;
        }
    }

    auto source_type = session.state.source_type_names.find(owner_name);
    if (source_type == session.state.source_type_names.end()) {
        return std::nullopt;
    }
    auto sequence = dynamic_sequence_source_type(source_type->second);
    if (!sequence.has_value() || sequence->kind != DynamicSequenceKind::dynamic_array ||
        !sequence->owns_storage) {
        return std::nullopt;
    }
    auto element_owned_cleanup_symbol_name = std::optional<std::string> {};
    auto const element_requires_ownership_transfer =
        is_owned_transfer_source_type(sequence->element_source_type_name, context.lowering);
    if (element_requires_ownership_transfer) {
        element_owned_cleanup_symbol_name = authorized_dynamic_array_element_owned_cleanup_symbol_name(
            owner_name,
            sequence->element_source_type_name,
            context
        );
        if (!element_owned_cleanup_symbol_name.has_value()) {
            diagnostics.error(
                target.line,
                "lowering DynamicArray assignment to owned element requires authorized replacement drop"
            );
            return std::nullopt;
        }
    }

    auto element_type = lowered_type_for_source_type_name(
        sequence->element_source_type_name,
        context.lowering
    );
    if (!element_type.has_value()) {
        diagnostics.error(target.line, "lowering DynamicArray assignment element type is unsupported");
        return std::nullopt;
    }

    auto storage = aggregate_storage_for_name(owner_name, session.state);
    if (!storage.has_value()) {
        return std::nullopt;
    }
    auto lowered_index = lower_expression(
        target.arguments.front(),
        "i64",
        IntegerSignedness::unsigned_integer,
        context,
        session,
        output
    );
    if (!lowered_index.has_value()) {
        diagnostics.error(
            target.line,
            append_expression_lowering_failure(
                "lowering DynamicArray assignment index failed",
                session.failures.expression
            )
        );
        return std::nullopt;
    }

    auto prefix = "%" + owner_name + ".dynamic_array_assign" +
        std::to_string(session.state.next_temporary_index++);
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
    output << emit_dynamic_array_bounds_check(
        prefix + ".in_bounds",
        lowered_index->value,
        prefix + ".length",
        DynamicArrayBoundsCheckKind::index_within_length
    );
    auto block_index = next_llvm_block_index(session.state.next_block_index);
    auto value_block = llvm_block_name("dynamic_array.assign.in_bounds", block_index);
    auto failure_block = llvm_block_name("dynamic_array.assign.out_of_bounds", block_index);
    emit_llvm_conditional_branch(output, prefix + ".in_bounds", value_block, failure_block);
    emit_llvm_block_label(output, failure_block);
    output << "  call void @__orison_dynamic_array_bounds_failed()\n";
    emit_llvm_unreachable(output);
    emit_llvm_block_label(output, value_block);
    session.state.current_block = value_block;
    output << "  " << prefix << ".element.addr = getelementptr " << element_type->type;
    output << ", ptr " << prefix << ".data, i64 " << lowered_index->value << "\n";
    if (element_owned_cleanup_symbol_name.has_value()) {
        output << "  call void @" << *element_owned_cleanup_symbol_name << "(ptr ";
        output << prefix << ".element.addr)\n";
    }

    return LoweredAssignmentTarget {
        .type = std::move(*element_type),
        .pointer = prefix + ".element.addr",
        .source_type_name = sequence->element_source_type_name,
        .consumes_owned_value_on_store = element_requires_ownership_transfer,
    };
}

auto lower_aggregate_assignment_target_path(
    AggregatePath const& path,
    std::string current_pointer,
    std::string current_source_type_name,
    std::string cleanup_owner_name,
    std::string ownership_owner_name,
    std::size_t target_line,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> std::optional<LoweredAssignmentTarget> {
    auto cursor = initialize_aggregate_path_cursor(
        std::move(current_pointer),
        std::move(current_source_type_name),
        context.lowering
    );
    if (!cursor.has_value()) {
        diagnostics.error(target_line, "lowering aggregate assignment target type is unsupported");
        return std::nullopt;
    }

    for (auto step_index = std::size_t {0}; step_index < path.steps.size(); ++step_index) {
        // Descending requires live storage. Leave the final target unchecked here
        // so a complete assignment can reinitialize a moved owner.
        if (is_owned_binding_consumed(session.state.ownership_transfers, ownership_owner_name)) {
            diagnostics.error(target_line, "use after move: " + ownership_owner_name);
            return std::nullopt;
        }
        auto const& step = path.steps[step_index];
        auto const is_final_step = step_index + 1 == path.steps.size();
        if (step.kind == AggregatePathStepKind::member) {
            auto result = advance_aggregate_path_member_with_temporary(
                *cursor,
                step.field_name,
                context.lowering,
                session.state.next_temporary_index,
                output
            );
            if (result.error != AggregatePathError::none) {
                diagnostics.error(
                    target_line,
                    aggregate_assignment_target_failure("member target", result.error)
                );
                return std::nullopt;
            }
            cleanup_owner_name += ".";
            cleanup_owner_name += step.field_name;
            ownership_owner_name += ".";
            ownership_owner_name += step.field_name;
            continue;
        }

        if (step.index_expression == nullptr) {
            diagnostics.error(target_line, "lowering aggregate assignment index target is unsupported");
            return std::nullopt;
        }

        auto lowered_index = lower_expression(
            *step.index_expression,
            "i64",
            IntegerSignedness::unsigned_integer,
            context,
            session,
            output
        );
        if (!lowered_index.has_value()) {
            diagnostics.error(
                target_line,
                append_expression_lowering_failure(
                    "lowering aggregate assignment index failed",
                    session.failures.expression
                )
            );
            return std::nullopt;
        }

        auto sequence = dynamic_sequence_source_type(cursor->source_type_name);
        if (sequence.has_value() && sequence->kind == DynamicSequenceKind::dynamic_array &&
            sequence->owns_storage) {
            if (auto consumed_owner = consumed_owned_binding_or_descendant_name(
                    session.state.ownership_transfers,
                    ownership_owner_name
                )) {
                diagnostics.error(target_line, "use after move: " + *consumed_owner);
                return std::nullopt;
            }
            auto element_type = lowered_type_for_source_type_name(
                sequence->element_source_type_name,
                context.lowering
            );
            if (!element_type.has_value()) {
                diagnostics.error(target_line, "lowering aggregate DynamicArray index target element type is unsupported");
                return std::nullopt;
            }

            auto prefix = "%" + cleanup_owner_name + ".dynamic_array_index" +
                std::to_string(session.state.next_temporary_index++);
            output << emit_dynamic_array_descriptor_load(prefix + ".descriptor", cursor->pointer);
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
            output << emit_dynamic_array_bounds_check(
                prefix + ".in_bounds",
                lowered_index->value,
                prefix + ".length",
                DynamicArrayBoundsCheckKind::index_within_length
            );
            auto block_index = next_llvm_block_index(session.state.next_block_index);
            auto value_block = llvm_block_name("dynamic_array.aggregate_index.in_bounds", block_index);
            auto failure_block = llvm_block_name("dynamic_array.aggregate_index.out_of_bounds", block_index);
            emit_llvm_conditional_branch(output, prefix + ".in_bounds", value_block, failure_block);
            emit_llvm_block_label(output, failure_block);
            output << "  call void @__orison_dynamic_array_bounds_failed()\n";
            emit_llvm_unreachable(output);
            emit_llvm_block_label(output, value_block);
            session.state.current_block = value_block;
            output << "  " << prefix << ".element.addr = getelementptr " << element_type->type;
            output << ", ptr " << prefix << ".data, i64 " << lowered_index->value << "\n";
            auto element_requires_ownership_transfer =
                is_owned_transfer_source_type(sequence->element_source_type_name, context.lowering);
            if (is_final_step && element_requires_ownership_transfer) {
                auto element_owned_cleanup_symbol_name = authorized_dynamic_array_element_owned_cleanup_symbol_name(
                    cleanup_owner_name,
                    sequence->element_source_type_name,
                    context
                );
                if (!element_owned_cleanup_symbol_name.has_value()) {
                    diagnostics.error(
                        target_line,
                        "lowering aggregate DynamicArray assignment to owned element requires authorized replacement drop"
                    );
                    return std::nullopt;
                }
                output << "  call void @" << *element_owned_cleanup_symbol_name << "(ptr ";
                output << prefix << ".element.addr)\n";
            }

            auto next_cursor = initialize_aggregate_path_cursor(
                prefix + ".element.addr",
                sequence->element_source_type_name,
                context.lowering
            );
            if (!next_cursor.has_value()) {
                diagnostics.error(target_line, "lowering aggregate DynamicArray index target type is unsupported");
                return std::nullopt;
            }
            cursor = std::move(*next_cursor);
            cleanup_owner_name += ".element";
            ownership_owner_name += aggregate_index_owner_suffix(*step.index_expression);
            continue;
        }

        if (is_runtime_index_expression(*step.index_expression)) {
            auto array_type = parse_llvm_array_type(cursor->llvm_type_name);
            if (!array_type.has_value()) {
                diagnostics.error(
                    target_line,
                    aggregate_assignment_target_failure("index target", AggregatePathError::expected_array)
                );
                return std::nullopt;
            }
            emit_fixed_array_runtime_index_bounds_check(
                "aggregate_path_index",
                lowered_index->value,
                array_type->length,
                session,
                output
            );
        }

        auto result = advance_aggregate_path_index_with_temporary(
            *cursor,
            lowered_index->value,
            context.lowering,
            session.state.next_temporary_index,
            output
        );
        if (result.error == AggregatePathError::unsupported_element_source_type) {
            diagnostics.error(
                target_line,
                aggregate_assignment_target_failure("index target", result.error)
            );
            return std::nullopt;
        }
        if (result.error != AggregatePathError::none) {
            diagnostics.error(
                target_line,
                aggregate_assignment_target_failure("index target", result.error)
            );
            return std::nullopt;
        }
        cleanup_owner_name += ".element";
        if (step.index_expression->kind == syntax::ExpressionKind::integer_literal) {
            cleanup_owner_name += step.index_expression->text;
        }
        ownership_owner_name += aggregate_index_owner_suffix(*step.index_expression);
    }

    auto lowered_type = lowered_type_for_source_type_name(cursor->source_type_name, context.lowering);
    if (!lowered_type.has_value()) {
        diagnostics.error(target_line, "lowering aggregate assignment target type is unsupported");
        return std::nullopt;
    }

    return LoweredAssignmentTarget {
        .type = std::move(*lowered_type),
        .pointer = std::move(cursor->pointer),
        .source_type_name = cursor->source_type_name,
        .owner_name = std::move(cleanup_owner_name),
        .ownership_owner_name = std::move(ownership_owner_name),
        .consumes_owned_value_on_store = is_owned_transfer_source_type(cursor->source_type_name, context.lowering),
    };
}

auto lower_returned_aggregate_assignment_target(
    syntax::ExpressionSyntax const& target,
    AggregatePath const& path,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> std::optional<LoweredAssignmentTarget> {
    if (path.base_expression == nullptr || path.base_expression->kind == syntax::ExpressionKind::name) {
        return std::nullopt;
    }

    auto base_source_type = source_type_name_for_expression(
        *path.base_expression,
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

    auto lowered_base = lower_expression(
        *path.base_expression,
        *base_llvm_type,
        IntegerSignedness::not_integer,
        context,
        session,
        output,
        *base_source_type
    );
    if (!lowered_base.has_value()) {
        diagnostics.error(
            target.line,
            append_expression_lowering_failure(
                "lowering returned aggregate assignment target failed",
                session.failures.expression
            )
        );
        return std::nullopt;
    }

    auto aggregate_owner_name = std::string {"dynamic_array_receiver_aggregate_tmp"};
    aggregate_owner_name += std::to_string(session.state.next_temporary_index++);
    auto aggregate_storage = "%" + aggregate_owner_name + ".addr";
    output << "  " << aggregate_storage << " = alloca " << *base_llvm_type << "\n";
    output << "  store " << *base_llvm_type << " " << lowered_base->value;
    output << ", ptr " << aggregate_storage << "\n";

    if (is_dynamic_array_source_type(*base_source_type)) {
        if (!seed_dynamic_array_cleanup_plan_for_storage(
                aggregate_owner_name,
                *base_source_type,
                aggregate_storage,
                target.line,
                context,
                session,
                diagnostics
            )) {
            return std::nullopt;
        }
    }
    if (!seed_record_type_dynamic_array_local_cleanup_plans(
            aggregate_owner_name,
            *base_source_type,
            aggregate_storage,
            target.line,
            context,
            session,
            diagnostics,
            output
        )) {
        return std::nullopt;
    }

    return lower_aggregate_assignment_target_path(
        path,
        std::move(aggregate_storage),
        std::move(*base_source_type),
        aggregate_owner_name,
        aggregate_owner_name,
        target.line,
        context,
        session,
        diagnostics,
        output
    );
}

auto lower_assignment_target(
    syntax::ExpressionSyntax const& target,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> std::optional<LoweredAssignmentTarget> {
    if (target.kind == syntax::ExpressionKind::name) {
        auto binding = session.state.mutable_bindings.find(target.text);
        if (binding == session.state.mutable_bindings.end()) {
            diagnostics.error(target.line, "lowering assignment target is not a mutable local");
            return std::nullopt;
        }
        return LoweredAssignmentTarget {
            .type = binding->second.type,
            .pointer = binding->second.storage,
            .source_type_name = [&]() -> std::optional<std::string> {
                auto source_type = session.state.source_type_names.find(target.text);
                if (source_type == session.state.source_type_names.end()) {
                    return std::nullopt;
                }
                return source_type->second;
            }(),
            .owner_name = target.text,
            .ownership_owner_name = target.text,
        };
    }

    if (auto view_target = lower_exclusive_view_index_assignment_target(
            target,
            context,
            session,
            diagnostics,
            output
        )) {
        return view_target;
    }
    if (diagnostics.has_errors()) {
        return std::nullopt;
    }

    if (auto dynamic_array_target = lower_dynamic_array_index_assignment_target(
            target,
            context,
            session,
            diagnostics,
            output
        )) {
        return dynamic_array_target;
    }
    auto path = collect_aggregate_path(target);
    if (path.steps.empty() || path.base_expression == nullptr) {
        diagnostics.error(
            target.line,
            "lowering only supports assignment to mutable local names and aggregate paths"
        );
        return std::nullopt;
    }

    if (path.base_expression->kind != syntax::ExpressionKind::name) {
        auto returned_target = lower_returned_aggregate_assignment_target(
            target,
            path,
            context,
            session,
            diagnostics,
            output
        );
        if (returned_target.has_value()) {
            return returned_target;
        }
        diagnostics.error(
            target.line,
            "lowering only supports assignment to mutable local names and aggregate paths"
        );
        return std::nullopt;
    }

    auto const& base_expression = *path.base_expression;
    auto binding = session.state.mutable_bindings.find(base_expression.text);
    auto addressable_binding = session.state.addressable_bindings.find(base_expression.text);
    auto source_type = session.state.source_type_names.find(base_expression.text);
    if (source_type == session.state.source_type_names.end()) {
        diagnostics.error(
            target.line,
            "lowering aggregate assignment target type is unknown"
        );
        return std::nullopt;
    }

    auto current_source_type_name = source_type->second;
    auto current_pointer = std::string {};
    auto cleanup_owner_name = base_expression.text;
    auto ownership_owner_name = base_expression.text;
    if (auto pointee_source_type = pointer_pointee_source_type_name(current_source_type_name)) {
        auto lowered_base = lower_expression(
            base_expression,
            "ptr",
            IntegerSignedness::not_integer,
            context,
            session,
            output
        );
        if (!lowered_base.has_value()) {
            diagnostics.error(
                target.line,
                append_expression_lowering_failure(
                    "lowering aggregate assignment target failed",
                    session.failures.expression
                )
            );
            return std::nullopt;
        }
        current_pointer = std::move(lowered_base->value);
        current_source_type_name = std::move(*pointee_source_type);
    } else {
        if (binding != session.state.mutable_bindings.end()) {
            current_pointer = binding->second.storage;
        } else if (base_expression.text == "this" &&
                   session.state.exclusive_receiver_bindings.contains(base_expression.text) &&
                   addressable_binding != session.state.addressable_bindings.end()) {
            current_pointer = addressable_binding->second.storage;
        } else {
            diagnostics.error(target.line, "lowering assignment target is not a mutable local");
            return std::nullopt;
        }
    }

    return lower_aggregate_assignment_target_path(
        path,
        std::move(current_pointer),
        std::move(current_source_type_name),
        std::move(cleanup_owner_name),
        std::move(ownership_owner_name),
        target.line,
        context,
        session,
        diagnostics,
        output
    );
}

auto emit_dynamic_array_assignment_storage_cleanup(
    std::string_view owner_name,
    std::string_view source_type_name,
    std::string_view descriptor_storage_name,
    std::size_t source_line,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    RuntimeIndexedPartialOwner const* runtime_skip_owner = nullptr
) -> bool;

auto emit_dynamic_array_descriptor_assignment_storage_cleanup(
    std::string_view owner_name,
    std::string_view source_type_name,
    std::string_view descriptor_storage_name,
    std::size_t source_line,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> bool {
    auto cleanup_plan = plan_lowered_local_dynamic_array_cleanup(
        owner_name,
        source_type_name,
        std::string {descriptor_storage_name},
        source_line,
        context
    );
    if (!cleanup_plan.has_value()) {
        diagnostics.error(source_line, "source dynamic array cleanup could not be planned");
        return false;
    }

    auto element_owned_cleanup_symbol_name = std::optional<std::string> {};
    if (!is_scalar_or_nonowning_source_type(cleanup_plan->element_source_type_name)) {
        element_owned_cleanup_symbol_name = authorized_dynamic_array_element_owned_cleanup_symbol_name(
            owner_name,
            cleanup_plan->element_source_type_name,
            context
        );
        if (!element_owned_cleanup_symbol_name.has_value()) {
            diagnostics.error(
                source_line,
                "lowering DynamicArray assignment target cleanup requires authorized element drop"
            );
            return false;
        }
    }

    auto prefix = "%" + std::string {owner_name} + ".dynamic_array_reassign_cleanup" +
        std::to_string(session.state.next_temporary_index++);
    auto const label_prefix = prefix.substr(1);
    output << "  br label %" << label_prefix << ".cleanup.entry\n";
    output << label_prefix << ".cleanup.entry:\n";
    output << emit_dynamic_array_descriptor_load(prefix + ".descriptor", cleanup_plan->descriptor_storage_name);
    output << emit_dynamic_array_descriptor_field_projection(
        prefix + ".cleanup.data",
        prefix + ".descriptor",
        DynamicArrayDescriptorField::data
    );
    output << emit_dynamic_array_descriptor_field_projection(
        prefix + ".cleanup.length",
        prefix + ".descriptor",
        DynamicArrayDescriptorField::length
    );
    output << emit_dynamic_array_descriptor_field_projection(
        prefix + ".cleanup.capacity",
        prefix + ".descriptor",
        DynamicArrayDescriptorField::capacity
    );
    if (element_owned_cleanup_symbol_name.has_value()) {
        output << "  br label %" << label_prefix << ".drop.walk\n";
        output << label_prefix << ".drop.walk:\n";
        output << "  " << prefix << ".drop.index = phi i64 [ 0, %" << label_prefix
               << ".cleanup.entry ], [ " << prefix << ".drop.next, %" << label_prefix
               << ".drop.body ]\n";
        output << "  " << prefix << ".drop.more = icmp ult i64 " << prefix
               << ".drop.index, " << prefix << ".cleanup.length\n";
        output << "  br i1 " << prefix << ".drop.more, label %" << label_prefix
               << ".drop.body, label %" << label_prefix << ".drop.done\n";
        output << label_prefix << ".drop.body:\n";
        output << emit_dynamic_array_element_address(
            *cleanup_plan,
            prefix + ".drop.element.addr",
            prefix + ".cleanup.data",
            prefix + ".drop.index"
        );
        output << "  call void @" << *element_owned_cleanup_symbol_name << "(ptr "
               << prefix << ".drop.element.addr)\n";
        output << "  " << prefix << ".drop.next = add i64 " << prefix << ".drop.index, 1\n";
        output << "  br label %" << label_prefix << ".drop.walk\n";
        output << label_prefix << ".drop.done:\n";
    }
    output << "  call void @__orison_dynamic_array_deallocate(ptr ";
    output << prefix << ".cleanup.data, i64 " << cleanup_plan->element_size_bytes;
    output << ", i64 " << prefix << ".cleanup.capacity)\n";
    session.state.current_block = element_owned_cleanup_symbol_name.has_value()
        ? label_prefix + ".drop.done"
        : label_prefix + ".cleanup.entry";
    return true;
}

auto emit_dynamic_array_assignment_storage_cleanup(
    std::string_view owner_name,
    std::string_view source_type_name,
    std::string_view descriptor_storage_name,
    std::size_t source_line,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    RuntimeIndexedPartialOwner const* runtime_skip_owner
) -> bool {
    if (is_owned_binding_consumed(session.state.ownership_transfers, owner_name)) {
        return true;
    }

    if (is_dynamic_array_source_type(source_type_name)) {
        if (runtime_skip_owner != nullptr &&
            runtime_skip_owner->owner_name == owner_name &&
            runtime_skip_owner->static_length_value.empty() &&
            !runtime_skip_owner->moved_member_path.empty()) {
            return true;
        }
        return emit_dynamic_array_descriptor_assignment_storage_cleanup(
            owner_name,
            source_type_name,
            descriptor_storage_name,
            source_line,
            context,
            session,
            diagnostics,
            output
        );
    }

    if (auto array = cleanup_array_type(source_type_name, context)) {
        if (!source_type_has_dynamic_array_cleanup_descendant(array->element_source_type_name, context)) {
            return true;
        }

        auto array_type = lowered_type_for_source_type_name(source_type_name, context.lowering);
        if (!array_type.has_value()) {
            diagnostics.error(source_line, "source fixed-array dynamic array cleanup could not be planned");
            return false;
        }
        if (runtime_skip_owner != nullptr &&
            runtime_skip_owner->owner_name == owner_name &&
            runtime_skip_owner->moved_member_path.empty()) {
            return true;
        }

        for (auto index = std::size_t {0}; index < array->length; ++index) {
            auto element_owner_name = std::string {owner_name};
            element_owner_name += ".element";
            element_owner_name += std::to_string(index);
            auto element_pointer = "%" + element_owner_name + ".reassign.addr" +
                std::to_string(session.state.next_temporary_index++);
            output << "  " << element_pointer << " = getelementptr " << array_type->type;
            output << ", ptr " << descriptor_storage_name << ", i64 0, i64 " << index << "\n";
            auto const skips_runtime_element = runtime_skip_owner != nullptr &&
                runtime_skip_owner->owner_name == owner_name;
            if (skips_runtime_element) {
                auto const skip_condition = "%" + std::string {owner_name} +
                    ".runtime_member_reassign_skip" +
                    std::to_string(session.state.next_temporary_index++);
                output << "  " << skip_condition << " = icmp eq i64 "
                       << runtime_skip_owner->index_operand_value << ", " << index << "\n";
                auto combined_skip_condition = skip_condition;
                for (auto additional_index = std::size_t {0};
                     additional_index < runtime_skip_owner->additional_index_operand_values.size();
                     ++additional_index) {
                    auto const suffix = "." + std::to_string(additional_index + 1);
                    auto const additional_skip_condition = skip_condition + suffix;
                    auto const next_combined_skip_condition = skip_condition + ".combined" + suffix;
                    output << "  " << additional_skip_condition << " = icmp eq i64 "
                           << runtime_skip_owner->additional_index_operand_values[additional_index]
                           << ", " << index << "\n";
                    output << "  " << next_combined_skip_condition << " = or i1 "
                           << combined_skip_condition << ", " << additional_skip_condition << "\n";
                    combined_skip_condition = std::move(next_combined_skip_condition);
                }
                auto const block_index = next_llvm_block_index(session.state.next_block_index);
                auto const cleanup_block = llvm_block_name(
                    std::string {owner_name} + ".runtime_member_reassign_cleanup",
                    block_index
                );
                auto const skip_block = llvm_block_name(
                    std::string {owner_name} + ".runtime_member_reassign_skip",
                    block_index
                );
                auto const merge_block = llvm_block_name(
                    std::string {owner_name} + ".runtime_member_reassign_merge",
                    block_index
                );
                emit_llvm_conditional_branch(
                    output,
                    combined_skip_condition,
                    skip_block,
                    cleanup_block
                );
                emit_llvm_block_label(output, cleanup_block);
                session.state.current_block = cleanup_block;
                if (!emit_dynamic_array_assignment_storage_cleanup(
                        element_owner_name,
                        array->element_source_type_name,
                        element_pointer,
                        source_line,
                        context,
                        session,
                        diagnostics,
                        output,
                        runtime_skip_owner
                    )) {
                    return false;
                }
                output << "  br label %" << merge_block << "\n";
                emit_llvm_block_label(output, skip_block);
                output << "  br label %" << merge_block << "\n";
                emit_llvm_block_label(output, merge_block);
                session.state.current_block = merge_block;
                continue;
            }
            if (!emit_dynamic_array_assignment_storage_cleanup(
                    element_owner_name,
                    array->element_source_type_name,
                    element_pointer,
                    source_line,
                    context,
                    session,
                    diagnostics,
                    output,
                    runtime_skip_owner
                )) {
                return false;
            }
        }
    }

    auto const record = context.lowering.records.find(std::string(source_type_name));
    if (record != context.lowering.records.end()) {
        for (auto const& field : record->second.fields) {
            if (!source_type_has_dynamic_array_cleanup_descendant(field.source_type_name, context)) {
                continue;
            }

            auto field_owner_name = std::string {owner_name};
            field_owner_name += ".";
            field_owner_name += field.name;
            auto field_pointer = "%" + field_owner_name + ".reassign.addr" +
                std::to_string(session.state.next_temporary_index++);
            output << "  " << field_pointer << " = getelementptr " << record->second.llvm_type_name;
            output << ", ptr " << descriptor_storage_name << ", i32 0, i32 " << field.index << "\n";
            if (!emit_dynamic_array_assignment_storage_cleanup(
                    field_owner_name,
                    field.source_type_name,
                    field_pointer,
                    source_line,
                    context,
                    session,
                    diagnostics,
                    output,
                    runtime_skip_owner
                )) {
                return false;
            }
        }
    }

    return true;
}

auto emit_dynamic_array_assignment_target_cleanup(
    LoweredAssignmentTarget const& target,
    std::size_t source_line,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    RuntimeIndexedPartialOwner const* runtime_skip_owner
) -> bool {
    if (!target.owner_name.has_value() || !target.source_type_name.has_value()) {
        return true;
    }
    if (runtime_skip_owner != nullptr) {
        auto continuation_block = std::string {};
        if (runtime_skip_owner->moved_member_path.empty()) {
            auto const block_index = next_llvm_block_index(session.state.next_block_index);
            continuation_block = llvm_block_name(
                std::string {*target.owner_name} + ".runtime_reassign_continue",
                block_index
            );
        } else {
            continuation_block = runtime_skip_owner->owner_name + ".final-cleanup";
        }
        output << "  br label %" << continuation_block << "\n";
        emit_llvm_block_label(output, continuation_block);
        session.state.current_block = continuation_block;
    }

    return emit_dynamic_array_assignment_storage_cleanup(
        *target.owner_name,
        *target.source_type_name,
        target.pointer,
        source_line,
        context,
        session,
        diagnostics,
        output,
        runtime_skip_owner
    );
}

auto deferred_cleanup_block_for(
    syntax::StatementSyntax const& statement
) -> DeferredCleanupBlock {
    auto block = DeferredCleanupBlock {
        .line = statement.line,
    };
    block.statements.reserve(statement.nested_statements.size());
    for (auto const& nested_statement : statement.nested_statements) {
        block.statements.push_back(&nested_statement);
    }
    return block;
}

auto lower_prefix_statement(
    syntax::StatementSyntax const& statement,
    std::string_view expected_llvm_type,
    IntegerSignedness expected_signedness,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> bool {
    if (statement.kind == syntax::StatementKind::let_binding) {
        return lower_let_statement(
            statement,
            expected_llvm_type,
            expected_signedness,
            context,
            session,
            diagnostics,
            output
        );
    }
    if (statement.kind == syntax::StatementKind::var_binding) {
        return lower_var_statement(
            statement,
            expected_llvm_type,
            expected_signedness,
            context,
            session,
            diagnostics,
            output
        );
    }
    if (statement.kind == syntax::StatementKind::assignment_statement) {
        return lower_assignment_statement(statement, context, session, diagnostics, output);
    }
    if (statement.kind == syntax::StatementKind::expression_statement &&
        statement.expression.kind == syntax::ExpressionKind::call) {
        return lower_call_statement(statement, context, session, diagnostics, output);
    }
    if (statement.kind == syntax::StatementKind::defer_statement) {
        return record_deferred_cleanup(statement, session, diagnostics);
    }
    if (statement.kind == syntax::StatementKind::while_statement) {
        return lower_while_statement(statement, context, session, diagnostics, output);
    }
    if (statement.kind == syntax::StatementKind::repeat_statement) {
        return lower_repeat_loop_statement(statement, context, session, diagnostics, output);
    }
    if (statement.kind == syntax::StatementKind::unsafe_statement) {
        return lower_unsafe_statement(statement, context, session, diagnostics, output);
    }
    if (statement.kind == syntax::StatementKind::if_statement) {
        return lower_if_prefix_statement(statement, context, session, diagnostics, output);
    }
    if (statement.kind == syntax::StatementKind::switch_statement) {
        return lower_switch_prefix_statement(statement, context, session, diagnostics, output);
    }
    if (statement.kind == syntax::StatementKind::guard_statement) {
        return lower_guard_prefix_statement(statement, context, session, diagnostics, output);
    }
    if (statement.kind == syntax::StatementKind::for_statement) {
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
            return false;
        }

        auto lower_body = [&]() {
            auto statement_pointers = statement_pointers_for(statement.nested_statements);
            return lower_prefix_statement_block(
                statement_pointers,
                expected_llvm_type,
                expected_signedness,
                context,
                session,
                diagnostics,
                output
            ) ? StatementFlow::falls_through : StatementFlow::failed;
        };
        if (statement.expression.kind == syntax::ExpressionKind::array_literal) {
            auto flow = lower_array_literal_for_statement(
                statement,
                context,
                session,
                diagnostics,
                output,
                infer_expression_type,
                lower_body
            );
            return flow != StatementFlow::failed;
        }

        auto source_type_name =
            source_type_name_for_expression(statement.expression, context.lowering, session.state);
        auto dynamic_sequence = source_type_name.has_value()
            ? dynamic_sequence_source_type(*source_type_name)
            : std::nullopt;
        if (dynamic_sequence.has_value() &&
            (dynamic_sequence_for_lowering_enabled(*dynamic_sequence, context.options) ||
             dynamic_sequence->kind == DynamicSequenceKind::dynamic_array)) {
            auto flow = lower_sequence_for_statement(
                statement,
                context,
                session,
                diagnostics,
                output,
                lower_body
            );
            return flow != StatementFlow::failed;
        }

        auto flow = lower_fixed_array_for_statement(
            statement,
            context,
            session,
            diagnostics,
            output,
            lower_body
        );
        return flow != StatementFlow::failed;
    }
    if (statement.kind == syntax::StatementKind::expression_statement &&
        statement.expression.kind == syntax::ExpressionKind::name) {
        if (auto moved_name = consumed_owned_binding_or_descendant_name(
                session.state.ownership_transfers,
                statement.expression.text
            )) {
            record_expression_lowering_failure(
                session.failures,
                ExpressionLoweringFailureReason::use_after_move,
                *moved_name
            );
        }
    }
    return false;
}

auto emit_value_block_deferred_cleanup(
    DeferredCleanupScope const& defer_scope,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    DeferredCleanupBlockLowerer lower_cleanup_block
) -> bool {
    return emit_deferred_cleanup_to_depth(
        defer_scope.cleanup_depth(),
        context,
        session,
        diagnostics,
        output,
        lower_cleanup_block
    );
}

auto lower_value_statement_block(
    std::span<syntax::StatementSyntax const* const> statements,
    std::string_view expected_llvm_type,
    IntegerSignedness expected_signedness,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    FinalControlFlowLowerer lower_final_control_flow,
    DeferredCleanupBlockLowerer lower_cleanup_block,
    std::optional<std::string_view> expected_source_type_name = std::nullopt
) -> std::optional<LoweredExpression> {
    if (statements.empty()) {
        return std::nullopt;
    }
    DeferredCleanupScope defer_scope(session.state);

    for (auto index = std::size_t {0}; index + 1 < statements.size(); ++index) {
        auto const* statement = statements[index];
        auto tail_scope = SiblingStatementTailScope {
            session.state,
            statements,
            index,
        };
        if (statement == nullptr ||
            !lower_prefix_statement(
                *statement,
                expected_llvm_type,
                expected_signedness,
                context,
                session,
                diagnostics,
                output
            )) {
            return std::nullopt;
        }
    }

    auto const* final_statement = statements.back();
    if (final_statement == nullptr) {
        return std::nullopt;
    }
    if (final_statement->kind == syntax::StatementKind::if_statement ||
        final_statement->kind == syntax::StatementKind::switch_statement) {
        auto lowered = lower_final_control_flow(
            *final_statement,
            expected_llvm_type,
            expected_signedness,
            context,
            session,
            diagnostics,
            output,
            expected_source_type_name
        );
        if (!lowered.has_value()) {
            return std::nullopt;
        }
        if (!emit_value_block_deferred_cleanup(
                defer_scope,
                context,
                session,
                diagnostics,
                output,
                lower_cleanup_block
            )) {
            return std::nullopt;
        }
        return lowered;
    }

    auto const* expression = value_expression_for(*final_statement);
    if (expression == nullptr) {
        return std::nullopt;
    }
    auto lowered = lower_expression(
        *expression,
        expected_llvm_type,
        expected_signedness,
        context,
        session,
        output,
        expected_source_type_name
    );
    if (!lowered.has_value()) {
        return std::nullopt;
    }
    if (!emit_value_block_deferred_cleanup(
            defer_scope,
            context,
            session,
            diagnostics,
            output,
            lower_cleanup_block
        )) {
        return std::nullopt;
    }
    return lowered;
}

auto lower_void_call_statement(
    syntax::StatementSyntax const& statement,
    std::string const& function_name,
    LoweredFunctionSignature const& function,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> bool {
    if (function.parameter_types.size() != statement.expression.arguments.size()) {
        record_expression_lowering_failure(
            session.failures,
            ExpressionLoweringFailureReason::call_arity_mismatch,
            function_name + " expects " +
                std::to_string(function.parameter_types.size()) + " arguments, got " +
                std::to_string(statement.expression.arguments.size())
        );
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering call statement failed",
                session.failures.expression
            )
        );
        return false;
    }

    auto arguments = lower_call_arguments(
        statement.expression,
        function,
        context,
        session,
        output
    );
    if (!arguments.has_value()) {
        record_expression_lowering_failure(
            session.failures,
            ExpressionLoweringFailureReason::call_argument_failure,
            function_name
        );
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering call statement failed",
                session.failures.expression
            )
        );
        return false;
    }

    emit_void_call(function, *arguments, output);
    return true;
}

struct ResolvedMemberCall {
    MemberCallReceiverInference receiver;
    LoweredMethodLookup method;
};

auto resolve_member_call(
    syntax::ExpressionSyntax const& expression,
    LoweringEmissionContext const& context,
    FunctionLoweringState const& state
) -> ResolvedMemberCall {
    auto receiver = infer_member_call_receiver(expression, context.lowering, state);
    if (receiver.result != MemberCallReceiverInferenceResult::found) {
        return {.receiver = std::move(receiver)};
    }

    auto method = find_lowered_method_signature(
        context.lowering,
        receiver.receiver_type_name,
        receiver.method_name
    );
    return ResolvedMemberCall {
        .receiver = std::move(receiver),
        .method = std::move(method),
    };
}

auto member_call_target_name(ResolvedMemberCall const& resolved) -> std::string {
    return resolved.receiver.receiver_type_name + "." + resolved.receiver.method_name;
}

auto null_safe_member_call_void_target_name(
    syntax::ExpressionSyntax const& expression,
    LoweringEmissionContext const& context,
    FunctionLoweringState const& state
) -> std::optional<std::string> {
    auto resolved = infer_member_call_receiver(expression, context.lowering, state);
    if (resolved.result != MemberCallReceiverInferenceResult::found) {
        return std::nullopt;
    }

    auto payload_type = maybe_payload_source_type_name(resolved.receiver_type_name);
    if (!payload_type.has_value()) {
        return std::nullopt;
    }

    auto method = find_lowered_method_signature(
        context.lowering,
        *payload_type,
        resolved.method_name
    );
    if (method.result != LoweredMethodLookupResult::found ||
        method.method == nullptr ||
        method.method->signature.return_type != "void") {
        return std::nullopt;
    }

    return *payload_type + "." + resolved.method_name;
}

auto diagnose_member_call_statement(
    syntax::StatementSyntax const& statement,
    ResolvedMemberCall const& resolved,
    diagnostics::DiagnosticBag& diagnostics
) -> LoweredFunctionSignature const* {
    if (resolved.receiver.result == MemberCallReceiverInferenceResult::unsupported_shape) {
        diagnostics.error(statement.line, "lowering member call statement has unsupported receiver shape");
        return nullptr;
    }
    if (resolved.receiver.result == MemberCallReceiverInferenceResult::not_found) {
        diagnostics.error(statement.line, "lowering member call receiver type is unknown");
        return nullptr;
    }

    auto const target_name = member_call_target_name(resolved);
    if (resolved.method.result == LoweredMethodLookupResult::not_found) {
        diagnostics.error(
            statement.line,
            "lowering member call target is unknown: " + target_name
        );
        return nullptr;
    }
    if (resolved.method.result == LoweredMethodLookupResult::ambiguous) {
        diagnostics.error(
            statement.line,
            "lowering member call target is ambiguous: " + target_name
        );
        return nullptr;
    }

    if (resolved.method.method == nullptr ||
        !has_supported_function_signature_types(resolved.method.method->signature)) {
        diagnostics.error(
            statement.line,
            "lowering member call target is not lowerable: " + target_name
        );
        return nullptr;
    }

    return &resolved.method.method->signature;
}

auto lower_void_member_call_statement(
    syntax::StatementSyntax const& statement,
    syntax::ExpressionSyntax const& receiver_expression,
    std::string_view receiver_type_name,
    std::string const& target_name,
    LoweredFunctionSignature const& function,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> bool {
    auto const expected_argument_count = function.parameter_types.empty()
        ? std::size_t {0}
        : function.parameter_types.size() - 1;
    if (expected_argument_count != statement.expression.arguments.size()) {
        record_expression_lowering_failure(
            session.failures,
            ExpressionLoweringFailureReason::call_arity_mismatch,
            target_name + " expects " + std::to_string(expected_argument_count) +
                " arguments, got " + std::to_string(statement.expression.arguments.size())
        );
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering member call statement failed",
                session.failures.expression
            )
        );
        return false;
    }

    auto direct_receiver = std::optional<DirectDynamicArrayReceiver> {};
    if (dynamic_array_receiver_requires_temporary_binding(
            receiver_expression,
            receiver_type_name,
            function,
            context.lowering,
            session.state
        )) {
        auto direct_receiver_lowering = lower_direct_dynamic_array_receiver(
            receiver_expression,
            function,
            receiver_type_name,
            context,
            session,
            session.failures,
            output,
            false
        );
        direct_receiver = std::move(direct_receiver_lowering.receiver);
        if (!direct_receiver.has_value()) {
            auto message = direct_receiver_lowering.diagnostic.empty()
                ? append_expression_lowering_failure(
                      "lowering DynamicArray receiver expression failed",
                      session.failures.expression
                  )
                : "lowering " + direct_receiver_lowering.diagnostic;
            diagnostics.error(statement.line, std::move(message));
            return false;
        }
    }

    auto arguments = direct_receiver.has_value()
        ? lower_member_call_arguments(
              direct_receiver->argument,
              std::span<syntax::ExpressionSyntax const>(
                  statement.expression.arguments.data(),
                  statement.expression.arguments.size()
              ),
              function,
              context,
              session,
              output
          )
        : lower_member_call_arguments(
              receiver_expression,
              std::span<syntax::ExpressionSyntax const>(
                  statement.expression.arguments.data(),
                  statement.expression.arguments.size()
              ),
              function,
              context,
              session,
              output
          );
    if (!arguments.has_value()) {
        record_expression_lowering_failure(
            session.failures,
            ExpressionLoweringFailureReason::call_argument_failure,
            target_name
        );
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering member call statement failed",
                session.failures.expression
            )
        );
        return false;
    }

    emit_void_call(function, *arguments, output);
    if (direct_receiver.has_value() && !direct_receiver->transferred_owner_name.empty()) {
        mark_owned_binding_consumed(
            session.state.ownership_transfers,
            direct_receiver->transferred_owner_name
        );
    }
    if (direct_receiver.has_value() &&
        !emit_local_dynamic_array_cleanups_for_names(
            context,
            session,
            output,
            {direct_receiver->cleanup_owner_name}
        )) {
        diagnostics.error(
            statement.line,
            "lowering DynamicArray receiver cleanup could not be emitted: " + target_name
        );
        return false;
    }
    return true;
}

auto lower_void_null_safe_member_call_statement(
    syntax::StatementSyntax const& statement,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> bool {
    auto resolved = infer_member_call_receiver(statement.expression, context.lowering, session.state);
    if (resolved.result != MemberCallReceiverInferenceResult::found) {
        diagnostics.error(statement.line, "lowering null-safe member call receiver type is unknown");
        return false;
    }

    auto payload_type = maybe_payload_source_type_name(resolved.receiver_type_name);
    if (!payload_type.has_value()) {
        diagnostics.error(statement.line, "lowering null-safe member call receiver is not Maybe");
        return false;
    }

    auto method_lookup = find_lowered_method_signature(
        context.lowering,
        *payload_type,
        resolved.method_name
    );
    auto const target_name = *payload_type + "." + resolved.method_name;
    if (method_lookup.result == LoweredMethodLookupResult::not_found) {
        diagnostics.error(statement.line, "lowering member call target is unknown: " + target_name);
        return false;
    }
    if (method_lookup.result == LoweredMethodLookupResult::ambiguous) {
        diagnostics.error(statement.line, "lowering member call target is ambiguous: " + target_name);
        return false;
    }
    if (method_lookup.method == nullptr ||
        !has_supported_function_signature_types(method_lookup.method->signature) ||
        method_lookup.method->signature.return_type != "void") {
        diagnostics.error(statement.line, "lowering member call target is not lowerable: " + target_name);
        return false;
    }

    auto const& function = method_lookup.method->signature;
    auto const expected_argument_count = function.parameter_types.empty()
        ? std::size_t {0}
        : function.parameter_types.size() - 1;
    if (expected_argument_count != statement.expression.arguments.size()) {
        record_expression_lowering_failure(
            session.failures,
            ExpressionLoweringFailureReason::call_arity_mismatch,
            target_name + " expects " + std::to_string(expected_argument_count) +
                " arguments, got " + std::to_string(statement.expression.arguments.size())
        );
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering member call statement failed",
                session.failures.expression
            )
        );
        return false;
    }

    auto receiver_abi = maybe_value_abi_for_source_type(resolved.receiver_type_name, context.lowering);
    if (!receiver_abi.has_value()) {
        diagnostics.error(
            statement.line,
            "lowering does not yet support null-safe member call receiver ABI: " + target_name
        );
        return false;
    }

    if (statement.expression.left == nullptr || statement.expression.left->left == nullptr) {
        diagnostics.error(statement.line, "lowering null-safe member call has unsupported receiver shape");
        return false;
    }

    auto lowered_receiver = lower_expression(
        *statement.expression.left->left,
        receiver_abi->llvm_type,
        IntegerSignedness::not_integer,
        context,
        session,
        output,
        resolved.receiver_type_name
    );
    if (!lowered_receiver.has_value()) {
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering member call statement failed",
                session.failures.expression
            )
        );
        return false;
    }

    auto const merge_block = llvm_block_name(
        "nullsafe.call.merge",
        next_llvm_block_index(session.state.next_block_index)
    );
    auto const block_index = next_llvm_block_index(session.state.next_block_index);
    auto const some_block = llvm_block_name("nullsafe.call.some", block_index);
    auto const empty_block = llvm_block_name("nullsafe.call.empty", block_index);

    auto tag_name = next_llvm_temporary_name(session.state.next_temporary_index);
    output << "  " << tag_name << " = extractvalue " << receiver_abi->llvm_type << " "
           << lowered_receiver->value << ", 0\n";
    output << "  br i1 " << tag_name << ", label %" << some_block
           << ", label %" << empty_block << "\n";

    session.state.current_block = empty_block;
    output << empty_block << ":\n";
    output << "  br label %" << merge_block << "\n";

    session.state.current_block = some_block;
    output << some_block << ":\n";
    auto payload_name = next_llvm_temporary_name(session.state.next_temporary_index);
    output << "  " << payload_name << " = extractvalue " << receiver_abi->llvm_type << " "
           << lowered_receiver->value << ", 1\n";
    auto receiver_payload = LoweredExpression {
        .type = receiver_abi->payload_llvm_type,
        .value = std::move(payload_name),
        .signedness = IntegerSignedness::not_integer,
    };

    auto arguments = lower_member_call_arguments(
        std::move(receiver_payload),
        std::span<syntax::ExpressionSyntax const>(
            statement.expression.arguments.data(),
            statement.expression.arguments.size()
        ),
        function,
        context,
        session,
        output
    );
    if (!arguments.has_value()) {
        record_expression_lowering_failure(
            session.failures,
            ExpressionLoweringFailureReason::call_argument_failure,
            target_name
        );
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering member call statement failed",
                session.failures.expression
            )
        );
        return false;
    }

    emit_void_call(function, *arguments, output);
    output << "  br label %" << merge_block << "\n";
    output << merge_block << ":\n";
    session.state.current_block = merge_block;
    return true;
}

auto lower_dynamic_array_push_statement(
    syntax::StatementSyntax const& statement,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> bool {
    auto const& expression = statement.expression;
    if (!context.options.enable_dynamic_array_append_lowering ||
        expression.kind != syntax::ExpressionKind::call ||
        expression.left == nullptr ||
        expression.left->kind != syntax::ExpressionKind::member_access ||
        expression.left->text != "push" ||
        expression.left->left == nullptr ||
        expression.arguments.size() != 1) {
        return false;
    }

    auto const& receiver = *expression.left->left;
    auto source_type = source_type_name_for_expression(
        receiver,
        context.lowering,
        session.state
    );
    if (!source_type.has_value() || !is_dynamic_array_source_type(*source_type)) {
        return false;
    }

    auto owner_name = std::string {};
    auto storage = std::string {};
    if (receiver.kind == syntax::ExpressionKind::name) {
        owner_name = receiver.text;
        if (is_moved_owned_dynamic_array_binding(owner_name, session.state)) {
            diagnostics.error(statement.line, "use after move: " + owner_name);
            return true;
        }
        auto const owner_is_mutable_local = session.state.mutable_bindings.contains(owner_name);
        auto const owner_is_exclusive_receiver =
            owner_name == "this" && session.state.exclusive_receiver_bindings.contains(owner_name);
        if (!owner_is_mutable_local && !owner_is_exclusive_receiver &&
            !is_bound_dynamic_array_parameter(owner_name, session.state)) {
            return false;
        }
        auto named_storage = aggregate_storage_for_name(owner_name, session.state);
        if (!named_storage.has_value()) {
            return false;
        }
        storage = std::move(*named_storage);
    } else {
        auto aggregate_target = lower_assignment_target(
            receiver,
            context,
            session,
            diagnostics,
            output
        );
        if (!aggregate_target.has_value()) {
            return true;
        }
        if (!aggregate_target->owner_name.has_value()) {
            diagnostics.error(statement.line, "lowering DynamicArray push receiver owner is unknown");
            return true;
        }
        owner_name = std::move(*aggregate_target->owner_name);
        storage = std::move(aggregate_target->pointer);
        if (auto consumed_owner = consumed_owned_binding_or_descendant_name(
                session.state.ownership_transfers,
                owner_name
            )) {
            diagnostics.error(statement.line, "use after move: " + *consumed_owner);
            return true;
        }
    }

    auto element_source_type = dynamic_array_element_source_type_name(*source_type);
    if (!element_source_type.has_value()) {
        return false;
    }
    auto const element_requires_ownership_transfer =
        is_owned_transfer_source_type(*element_source_type, context.lowering);
    auto const element_is_trivially_finalizable_choice =
        context.lowering.choices.contains(*element_source_type) &&
        is_trivially_finalizable_source_type(*element_source_type, context.lowering);
    if (element_requires_ownership_transfer &&
        !element_is_trivially_finalizable_choice &&
        !has_authorized_dynamic_array_element_owned_cleanup_type(*element_source_type, context)) {
        diagnostics.error(
            statement.line,
            "lowering DynamicArray push to owned element requires authorized element drop: owner " +
                owner_name + " element " + *element_source_type
        );
        return true;
    }
    auto plan = plan_dynamic_array_construction(*source_type, 0, context.lowering);
    if (!plan.has_value()) {
        diagnostics.error(statement.line, "source dynamic array append could not be planned");
        return true;
    }
    plan->owner_name = owner_name;

    auto value_type = lowered_type_for_source_type_name(*element_source_type, context.lowering);
    if (!value_type.has_value()) {
        diagnostics.error(statement.line, "source dynamic array append element type is not lowerable");
        return true;
    }
    auto value = lower_expression(
        expression.arguments.front(),
        value_type->type,
        value_type->signedness,
        context,
        session,
        output,
        std::optional<std::string_view> {*element_source_type}
    );
    if (!value.has_value()) {
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering dynamic array push argument failed",
                session.failures.expression
            )
        );
        return true;
    }

    auto prefix = "%" + owner_name + ".dynamic_array_append" +
        std::to_string(session.state.next_temporary_index++);
    output << emit_dynamic_array_descriptor_load(
        prefix + ".descriptor",
        storage
    );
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
    output << emit_dynamic_array_descriptor_field_projection(
        prefix + ".capacity",
        prefix + ".descriptor",
        DynamicArrayDescriptorField::capacity
    );
    output << emit_dynamic_array_bounds_check(
        prefix + ".has_capacity",
        prefix + ".length",
        prefix + ".capacity",
        DynamicArrayBoundsCheckKind::append_has_capacity
    );
    auto const append_entry_block = session.state.current_block;
    auto block_index = next_llvm_block_index(session.state.next_block_index);
    auto append_block = llvm_block_name("dynamic_array.append.ready", block_index);
    auto grow_block = llvm_block_name("dynamic_array.append.grow", block_index);
    emit_llvm_conditional_branch(
        output,
        prefix + ".has_capacity",
        append_block,
        grow_block
    );
    emit_llvm_block_label(output, grow_block);
    output << "  " << prefix << ".capacity.is_zero = icmp eq i64 " << prefix << ".capacity, 0\n";
    output << "  " << prefix << ".doubled.capacity = mul i64 " << prefix << ".capacity, 2\n";
    output << "  " << prefix << ".next.capacity = select i1 " << prefix << ".capacity.is_zero";
    output << ", i64 1, i64 " << prefix << ".doubled.capacity\n";
    output << emit_dynamic_array_grow_call(
        *plan,
        prefix + ".grown",
        prefix + ".descriptor",
        prefix + ".next.capacity"
    );
    output << "  br label %" << append_block << "\n";
    emit_llvm_block_label(output, append_block);
    session.state.current_block = append_block;
    output << "  " << prefix << ".active = phi " << dynamic_array_descriptor_llvm_type();
    output << " [ " << prefix << ".descriptor, %" << append_entry_block << " ],";
    output << " [ " << prefix << ".grown, %" << grow_block << " ]\n";
    output << emit_dynamic_array_descriptor_field_projection(
        prefix + ".active.data",
        prefix + ".active",
        DynamicArrayDescriptorField::data
    );
    output << emit_dynamic_array_descriptor_field_projection(
        prefix + ".active.length",
        prefix + ".active",
        DynamicArrayDescriptorField::length
    );
    output << emit_dynamic_array_element_address(
        *plan,
        prefix + ".element.addr",
        prefix + ".active.data",
        prefix + ".active.length"
    );
    output << emit_dynamic_array_element_store(
        *plan,
        value->value,
        prefix + ".element.addr"
    );
    output << emit_dynamic_array_descriptor_length_update(
        prefix + ".updated",
        prefix + ".next.length",
        prefix + ".active",
        prefix + ".active.length"
    );
    output << emit_dynamic_array_descriptor_write_back(
        prefix + ".updated",
        storage
    );
    if (auto consumed_name = consumed_owned_push_argument_name(
            expression.arguments.front(),
            *element_source_type,
            context,
            session
        )) {
        mark_owned_binding_consumed(session.state.ownership_transfers, std::move(*consumed_name));
    }
    return true;
}

auto binding_source_type(syntax::StatementSyntax const& statement) -> std::optional<std::string> {
    if (!statement.annotated_type.name.empty()) {
        return render_source_type_name(statement.annotated_type);
    }
    // A standalone integer initializer has no context from the enclosing return type.
    if (statement.expression.kind == syntax::ExpressionKind::integer_literal) {
        return "Int64";
    }
    return std::nullopt;
}

}  // namespace

auto value_expression_for(
    syntax::StatementSyntax const& statement
) -> syntax::ExpressionSyntax const* {
    if (statement.kind == syntax::StatementKind::return_statement ||
        statement.kind == syntax::StatementKind::expression_statement) {
        return &statement.expression;
    }
    return nullptr;
}

auto lower_let_statement(
    syntax::StatementSyntax const& statement,
    std::string_view expected_llvm_type,
    IntegerSignedness expected_signedness,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> bool {
    if (lower_dynamic_array_default_construction(
            statement,
            context,
            session,
            diagnostics,
            output,
            false
        )) {
        return !diagnostics.has_errors();
    }

    if (is_thread_expression(statement.expression)) {
        return lower_thread_let_statement(
            statement,
            ConcurrencyPlanKind::thread,
            context,
            session,
            diagnostics,
            output
        );
    }
    if (is_task_expression(statement.expression)) {
        return lower_thread_let_statement(
            statement,
            ConcurrencyPlanKind::task,
            context,
            session,
            diagnostics,
            output
        );
    }

    auto type = LoweredType {
        .type = std::string(expected_llvm_type),
        .signedness = expected_signedness,
    };
    auto annotated_source_type_name = binding_source_type(statement);
    if (annotated_source_type_name) {
        auto annotated_type = lowered_type_for_source_type_name(*annotated_source_type_name, context.lowering);
        if (!annotated_type.has_value() || annotated_type->type == "void") {
            if (auto choice_diagnostic = unsupported_choice_abi_diagnostic(
                    statement.annotated_type,
                    context.lowering,
                    "let binding type"
                )) {
                diagnostics.error(statement.line, *choice_diagnostic);
                return false;
            }
            diagnostics.error(
                statement.line,
                "lowering does not yet support let type: " + *annotated_source_type_name
            );
            return false;
        }
        type = std::move(*annotated_type);
    } else {
        if (auto detail = generic_specialization_source_ambiguity_detail(
                statement.expression,
                context.lowering,
                session.state
            )) {
            diagnostics.error(
                statement.line,
                append_expression_lowering_failure(
                    "lowering does not yet support this let initializer",
                    ExpressionLoweringFailure {
                        .reason = ExpressionLoweringFailureReason::ambiguous_generic_specialization,
                        .detail = *detail,
                    }
                )
            );
            return false;
        }
        if (auto inferred = infer_expression_type(statement.expression, context, session.state)) {
            type = std::move(*inferred);
            annotated_source_type_name =
                source_type_name_for_expression(statement.expression, context.lowering, session.state);
        }
    }

    auto const explicitly_typed_aggregate_projection =
        !statement.annotated_type.name.empty() &&
        is_aggregate_projection(statement.expression);
    auto const projection_intent = explicitly_typed_aggregate_projection
        ? AggregateProjectionAccessIntent::explicit_transfer
        : AggregateProjectionAccessIntent::value_read;
    if (reject_owned_aggregate_projection_access(
            statement.expression,
            context,
            session,
            projection_intent
        )) {
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering does not yet support this let initializer",
                session.failures.expression
            )
        );
        return false;
    }

    auto lowered = explicitly_typed_aggregate_projection &&
            is_indexed_aggregate_projection(statement.expression) &&
            !is_statically_indexed_aggregate_projection(statement.expression)
        ? lower_runtime_indexed_owned_projection_transfer(
            statement.expression,
            *annotated_source_type_name,
            type.type,
            type.signedness,
            context,
            session,
            output
        )
        : lower_expression(
            statement.expression,
            type.type,
            type.signedness,
            context,
            session,
            output,
            annotated_source_type_name
        );
    if (!lowered.has_value()) {
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering does not yet support this let initializer",
                session.failures.expression
            )
        );
        return false;
    }
    release_moved_owned_cleanup_expression(statement.expression, context.lowering, session.state);
    auto const direct_binding = lowered->type == "ptr" || lowered->type == "float" ||
        lowered->type == "double" || is_aggregate_llvm_type(lowered->type);
    auto local_name = direct_binding
        ? lowered->value
        : next_llvm_local_value_name(statement.name, session.state.local_name_counts);
    if (!direct_binding) {
        output << "  " << local_name << " = add " << lowered->type << " 0, " << lowered->value << "\n";
    }
    session.state.immutable_bindings[statement.name] = LoweredExpression {
        .type = lowered->type,
        .value = std::move(local_name),
        .signedness = lowered->signedness,
    };
    session.state.immutable_integer_constant_values.erase(statement.name);
    if (lowered->type.starts_with("i")) {
        if (auto literal = decimal_integer_literal_text(statement.expression)) {
            auto canonical_literal = std::string {*literal};
            auto first_nonzero = canonical_literal.find_first_not_of('0');
            session.state.immutable_integer_constant_values[statement.name] =
                first_nonzero == std::string::npos ? "0" : canonical_literal.substr(first_nonzero);
        } else if (lowered->signedness == IntegerSignedness::unsigned_integer) {
            if (auto constant = folded_integer_index_constant(
                    statement.expression,
                    session.state,
                    context.lowering
                ); constant.has_value() &&
                    lowered->type == "i" + std::to_string(constant->bit_width) &&
                    constant->signedness == lowered->signedness) {
                session.state.immutable_integer_constant_values[statement.name] =
                    std::to_string(constant->value);
            }
        }
    }
    bind_addressable_aggregate_value(
        statement.name,
        session.state.immutable_bindings.at(statement.name),
        session,
        output
    );
    if (annotated_source_type_name) {
        session.state.source_type_names[statement.name] = *annotated_source_type_name;
    } else if (auto inferred_source_type =
                   source_type_name_for_initializer(
                       statement.expression,
                       context.lowering,
                       session.state,
                       lowered->type
                   )) {
        session.state.source_type_names[statement.name] = std::move(*inferred_source_type);
    }
    return seed_local_cleanup_plans(
        statement.name,
        statement.line,
        context,
        session,
        diagnostics,
        output
    );
}

auto lower_var_statement(
    syntax::StatementSyntax const& statement,
    std::string_view fallback_llvm_type,
    IntegerSignedness fallback_signedness,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> bool {
    if (lower_dynamic_array_default_construction(
            statement,
            context,
            session,
            diagnostics,
            output,
            true
        )) {
        return !diagnostics.has_errors();
    }

    auto type = LoweredType {
        .type = std::string(fallback_llvm_type),
        .signedness = fallback_signedness,
    };
    auto annotated_source_type_name = binding_source_type(statement);
    if (annotated_source_type_name) {
        auto annotated_type = lowered_type_for_source_type_name(*annotated_source_type_name, context.lowering);
        if (!annotated_type.has_value() || annotated_type->type == "void") {
            if (auto choice_diagnostic = unsupported_choice_abi_diagnostic(
                    statement.annotated_type,
                    context.lowering,
                    "var binding type"
                )) {
                diagnostics.error(statement.line, *choice_diagnostic);
                return false;
            }
            diagnostics.error(
                statement.line,
                "lowering does not yet support var type: " + *annotated_source_type_name
            );
            return false;
        }
        type = std::move(*annotated_type);
    } else {
        if (auto detail = generic_specialization_source_ambiguity_detail(
                statement.expression,
                context.lowering,
                session.state
            )) {
            diagnostics.error(
                statement.line,
                append_expression_lowering_failure(
                    "lowering does not yet support this var initializer",
                    ExpressionLoweringFailure {
                        .reason = ExpressionLoweringFailureReason::ambiguous_generic_specialization,
                        .detail = *detail,
                    }
                )
            );
            return false;
        }
        if (auto inferred = infer_expression_type(statement.expression, context, session.state)) {
            type = std::move(*inferred);
            annotated_source_type_name =
                source_type_name_for_expression(statement.expression, context.lowering, session.state);
        }
    }

    auto const explicitly_typed_aggregate_projection =
        !statement.annotated_type.name.empty() &&
        is_aggregate_projection(statement.expression);
    if (reject_owned_aggregate_projection_access(
            statement.expression,
            context,
            session,
            explicitly_typed_aggregate_projection
                ? AggregateProjectionAccessIntent::explicit_transfer
                : AggregateProjectionAccessIntent::value_read
        )) {
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering does not yet support this var initializer",
                session.failures.expression
            )
        );
        return false;
    }

    auto lowered = lower_expression(
        statement.expression,
        type.type,
        type.signedness,
        context,
        session,
        output,
        annotated_source_type_name
    );
    if (!lowered.has_value()) {
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering does not yet support this var initializer",
                session.failures.expression
            )
        );
        return false;
    }
    release_moved_owned_cleanup_expression(statement.expression, context.lowering, session.state);

    auto storage = next_llvm_local_value_name(
        statement.name + ".addr",
        session.state.local_name_counts
    );
    output << "  " << storage << " = alloca " << type.type << "\n";
    output << "  store " << type.type << " " << lowered->value << ", ptr " << storage << "\n";
    session.state.mutable_bindings[statement.name] = MutableBinding {
        .type = std::move(type),
        .storage = std::move(storage),
    };
    if (annotated_source_type_name) {
        session.state.source_type_names[statement.name] = *annotated_source_type_name;
    } else if (auto inferred_source_type =
                   source_type_name_for_initializer(
                       statement.expression,
                       context.lowering,
                       session.state,
                       lowered->type
                   )) {
        session.state.source_type_names[statement.name] = std::move(*inferred_source_type);
    }
    return seed_local_cleanup_plans(
        statement.name,
        statement.line,
        context,
        session,
        diagnostics,
        output
    );
}

auto lower_assignment_statement(
    syntax::StatementSyntax const& statement,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> bool {
    auto target = lower_assignment_target(
        statement.assignment_target,
        context,
        session,
        diagnostics,
        output
    );
    if (!target.has_value()) {
        return false;
    }

    auto const explicitly_transferred_aggregate_projection =
        statement.assignment_operator == "=" &&
        target->source_type_name.has_value() &&
        is_owned_transfer_source_type(*target->source_type_name, context.lowering) &&
        is_aggregate_projection(statement.expression);
    if (reject_owned_aggregate_projection_access(
            statement.expression,
            context,
            session,
            explicitly_transferred_aggregate_projection
                ? AggregateProjectionAccessIntent::explicit_transfer
                : AggregateProjectionAccessIntent::value_read
        )) {
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering does not yet support this assignment value",
                session.failures.expression
            )
        );
        return false;
    }

    auto reinitializes_exact_moved_target = false;
    auto reinitializes_partially_moved_target = false;
    auto runtime_reinitialization_owner = std::optional<RuntimeIndexedPartialOwner> {};
    auto runtime_reinitialization_additional_index_operands = std::vector<std::string> {};
    auto runtime_reinitialization_secondary_index_expressions = std::vector<std::string> {};
    auto runtime_reinitialization_member_cleanup_index_operands =
        std::vector<RuntimeIndexedMemberCleanupIndexOperand> {};
    if (statement.assignment_operator == "=" &&
        target->ownership_owner_name.has_value() &&
        target->source_type_name.has_value() &&
        is_owned_transfer_source_type(*target->source_type_name, context.lowering)) {
        auto const& target_owner_name = *target->ownership_owner_name;
        reinitializes_exact_moved_target = is_owned_binding_consumed(
            session.state.ownership_transfers,
            target_owner_name
        );
        if (!reinitializes_exact_moved_target) {
            auto consumed_ancestor = consumed_owned_binding_or_ancestor_name(
                session.state.ownership_transfers,
                target_owner_name
            );
            auto consumed_descendant = consumed_owned_binding_or_descendant_name(
                session.state.ownership_transfers,
                target_owner_name
            );
            if (consumed_ancestor.has_value()) {
                diagnostics.error(
                    statement.line,
                    "use after move: " + *consumed_ancestor
                );
                return false;
            }
            reinitializes_partially_moved_target = consumed_descendant.has_value();
        }

        auto target_descendant_prefix = target_owner_name + ".";
        auto runtime_partial_owners = std::vector<RuntimeIndexedPartialOwner const*> {};
        for (auto const& runtime_owner :
             session.state.ownership_transfers.runtime_indexed_partial_owners) {
            if (runtime_owner.constructor_move_enabled &&
                (runtime_owner.owner_name == target_owner_name ||
                 runtime_owner.owner_name.starts_with(target_descendant_prefix))) {
                runtime_partial_owners.push_back(&runtime_owner);
            }
        }
        if (!runtime_partial_owners.empty()) {
            auto const* runtime_owner = runtime_partial_owners.front();
            auto const dynamic_array_member_reinitialization =
                runtime_owner->static_length_value.empty() &&
                !runtime_owner->moved_member_path.empty();
            auto const fixed_array_moves_are_disjoint =
                [&]() {
                    auto disjoint = runtime_partial_owners.size() >= 2;
                    for (auto index = std::size_t {0};
                         disjoint && index < runtime_partial_owners.size();
                         ++index) {
                        auto const* candidate = runtime_partial_owners[index];
                        disjoint =
                            candidate->owner_name == runtime_owner->owner_name &&
                            candidate->element_source_type_name ==
                                runtime_owner->element_source_type_name &&
                            !candidate->static_length_value.empty() &&
                            candidate->static_length_value ==
                                runtime_owner->static_length_value &&
                            !candidate->index_operand_value.empty() &&
                            candidate->resolved_index_constant.has_value() &&
                            candidate->resolved_index_constant->bit_width == 64 &&
                            candidate->resolved_index_constant->signedness ==
                                IntegerSignedness::unsigned_integer;
                        for (auto prior_index = std::size_t {0};
                             disjoint && prior_index < index;
                             ++prior_index) {
                            disjoint =
                                runtime_partial_owners[prior_index]
                                    ->resolved_index_constant->value !=
                                candidate->resolved_index_constant->value;
                        }
                    }
                    return disjoint;
                };
            auto const dynamic_array_member_moves_are_disjoint =
                [&]() {
                    auto disjoint = runtime_partial_owners.size() >= 2;
                    for (auto index = std::size_t {0};
                         disjoint && index < runtime_partial_owners.size();
                         ++index) {
                        auto const* candidate = runtime_partial_owners[index];
                        disjoint =
                            !candidate->moved_member_path.empty() &&
                            candidate->owner_name == runtime_owner->owner_name &&
                            candidate->element_source_type_name ==
                                runtime_owner->element_source_type_name &&
                            candidate->owner_llvm_type_name ==
                                dynamic_array_descriptor_llvm_type() &&
                            candidate->owner_llvm_type_name ==
                                runtime_owner->owner_llvm_type_name &&
                            candidate->static_length_value.empty() &&
                            !candidate->element_size_value.empty() &&
                            candidate->element_size_value ==
                                runtime_owner->element_size_value &&
                            !candidate->index_operand_value.empty() &&
                            candidate->resolved_index_constant.has_value() &&
                            candidate->resolved_index_constant->bit_width == 64 &&
                            candidate->resolved_index_constant->signedness ==
                                IntegerSignedness::unsigned_integer;
                        for (auto prior_index = std::size_t {0};
                             disjoint && prior_index < index;
                             ++prior_index) {
                            disjoint =
                                runtime_partial_owners[prior_index]
                                    ->resolved_index_constant->value !=
                                candidate->resolved_index_constant->value;
                        }
                    }
                    return disjoint;
                };
            auto const disjoint_fixed_array_moves = fixed_array_moves_are_disjoint();
            auto const disjoint_dynamic_array_member_moves =
                dynamic_array_member_moves_are_disjoint();
            auto const runtime_reinitialization_supported =
                (runtime_partial_owners.size() == 1 &&
                 (!runtime_owner->static_length_value.empty() ||
                  dynamic_array_member_reinitialization) &&
                 !runtime_owner->index_operand_value.empty()) ||
                disjoint_fixed_array_moves ||
                disjoint_dynamic_array_member_moves;
            if (!runtime_reinitialization_supported) {
                diagnostics.error(
                    statement.line,
                    "use after move: " + runtime_owner->owner_name + "[" +
                        runtime_owner->index_expression_text + "]"
                );
                return false;
            }
            if (disjoint_fixed_array_moves || disjoint_dynamic_array_member_moves) {
                auto const cleanup_primary_owner = std::ranges::find_if(
                    runtime_partial_owners,
                    [](auto const* candidate) {
                        return candidate->moved_member_path.empty();
                    }
                );
                auto const* selected_primary_owner =
                    cleanup_primary_owner != runtime_partial_owners.end()
                        ? *cleanup_primary_owner
                        : runtime_owner;
                runtime_reinitialization_owner = *selected_primary_owner;
                for (auto const* candidate : runtime_partial_owners) {
                    if (!candidate->moved_member_path.empty()) {
                        runtime_reinitialization_member_cleanup_index_operands.push_back(
                            RuntimeIndexedMemberCleanupIndexOperand {
                                .index_expression_text = candidate->index_expression_text,
                                .index_operand_value = candidate->index_operand_value,
                            }
                        );
                    }
                    if (candidate == selected_primary_owner) {
                        continue;
                    }
                    runtime_reinitialization_additional_index_operands.push_back(
                        candidate->index_operand_value
                    );
                    runtime_reinitialization_secondary_index_expressions.push_back(
                        candidate->index_expression_text
                    );
                }
                runtime_reinitialization_owner->additional_index_operand_values =
                    runtime_reinitialization_additional_index_operands;
            } else {
                runtime_reinitialization_owner = *runtime_owner;
            }
            reinitializes_partially_moved_target = true;
        }
    }

    auto lowered = std::optional<LoweredExpression> {};
    if (statement.assignment_operator != "=") {
        auto instruction = binary_instruction_for_assignment_operator(
            statement.assignment_operator,
            target->type.type,
            target->type.signedness
        );
        auto const is_integer_target = is_integer_llvm_type(target->type.type) &&
            target->type.signedness != IntegerSignedness::not_integer;
        auto const is_float_target =
            target->type.type == "float" || target->type.type == "double";
        if (!instruction.has_value() || (!is_integer_target && !is_float_target)) {
            auto const requirement = statement.assignment_operator == "%="
                ? "integer assignment target"
                : "integer or Float assignment target";
            diagnostics.error(
                statement.line,
                "lowering compound assignment operator '" + statement.assignment_operator +
                    "' requires an " + requirement
            );
            return false;
        }

        auto current_value = next_llvm_temporary_name(session.state.next_temporary_index);
        output << "  " << current_value << " = load " << target->type.type << ", ptr "
               << target->pointer << "\n";
        auto right = lower_expression(
            statement.expression,
            target->type.type,
            target->type.signedness,
            context,
            session,
            output,
            target->source_type_name
        );
        if (!right.has_value()) {
            diagnostics.error(
                statement.line,
                append_expression_lowering_failure(
                    "lowering does not yet support this assignment value",
                    session.failures.expression
                )
            );
            return false;
        }

        auto computed_value = next_llvm_temporary_name(session.state.next_temporary_index);
        output << "  " << computed_value << " = " << *instruction << " " << target->type.type
               << " " << current_value << ", " << right->value << "\n";
        lowered = LoweredExpression {
            .type = target->type.type,
            .value = std::move(computed_value),
            .signedness = target->type.signedness,
        };
    } else {
        lowered = explicitly_transferred_aggregate_projection &&
                is_indexed_aggregate_projection(statement.expression) &&
                !is_statically_indexed_aggregate_projection(statement.expression)
            ? lower_runtime_indexed_owned_projection_transfer(
                statement.expression,
                *target->source_type_name,
                target->type.type,
                target->type.signedness,
                context,
                session,
                output
            )
            : lower_expression(
                statement.expression,
                target->type.type,
                target->type.signedness,
                context,
                session,
                output,
                target->source_type_name
            );
    }
    if (!lowered.has_value()) {
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering does not yet support this assignment value",
                session.failures.expression
            )
        );
        return false;
    }

    if (runtime_reinitialization_owner.has_value() &&
        !runtime_reinitialization_additional_index_operands.empty()) {
        auto& emission_plans =
            session.state.ownership_transfers.runtime_indexed_cleanup_emission_plans;
        auto primary_plan_index = std::optional<std::size_t> {};
        auto secondary_plan_indices = std::vector<std::size_t> {};
        for (auto index = emission_plans.size(); index > 0; --index) {
            auto const& plan = emission_plans[index - 1];
            if (plan.owner_name != runtime_reinitialization_owner->owner_name) {
                continue;
            }
            if (!primary_plan_index.has_value() &&
                plan.index_expression_text ==
                    runtime_reinitialization_owner->index_expression_text) {
                primary_plan_index = index - 1;
            }
        }
        for (auto const& index_expression :
             runtime_reinitialization_secondary_index_expressions) {
            auto secondary_plan_index = std::optional<std::size_t> {};
            for (auto index = emission_plans.size(); index > 0; --index) {
                if (emission_plans[index - 1].owner_name ==
                        runtime_reinitialization_owner->owner_name &&
                    emission_plans[index - 1].index_expression_text == index_expression &&
                    (!primary_plan_index.has_value() || index - 1 != *primary_plan_index) &&
                    std::ranges::find(secondary_plan_indices, index - 1) ==
                        secondary_plan_indices.end()) {
                    secondary_plan_index = index - 1;
                    break;
                }
            }
            if (secondary_plan_index.has_value()) {
                secondary_plan_indices.push_back(*secondary_plan_index);
            }
        }
        if (!primary_plan_index.has_value() ||
            secondary_plan_indices.size() !=
                runtime_reinitialization_secondary_index_expressions.size()) {
            diagnostics.error(statement.line, "runtime-indexed replacement cleanup plan is missing");
            return false;
        }
        auto& primary_plan = emission_plans[*primary_plan_index];
        primary_plan.function_predecessor_block_name = session.state.current_block;
        primary_plan.ir_plan.additional_index_operand_values =
            runtime_reinitialization_additional_index_operands;
        primary_plan.ir_plan.member_cleanup_index_operands =
            runtime_reinitialization_member_cleanup_index_operands;
        primary_plan.gated_ir_slice_lines = render_runtime_indexed_cleanup_ir_plan(
            primary_plan.ir_plan
        );
        primary_plan.gated_ir_slice_line_count = primary_plan.gated_ir_slice_lines.size();
        std::ranges::sort(
            secondary_plan_indices,
            [](auto left, auto right) { return left > right; }
        );
        for (auto secondary_plan_index : secondary_plan_indices) {
            emission_plans.erase(
                emission_plans.begin() + static_cast<std::ptrdiff_t>(secondary_plan_index)
            );
        }
    }

    if (!reinitializes_exact_moved_target && !emit_dynamic_array_assignment_target_cleanup(
            *target,
            statement.line,
            context,
            session,
            diagnostics,
            output,
            runtime_reinitialization_owner.has_value()
                ? &*runtime_reinitialization_owner
                : nullptr
        )) {
        return false;
    }
    release_moved_owned_cleanup_expression(statement.expression, context.lowering, session.state);
    output << "  store " << target->type.type << " " << lowered->value
           << ", ptr " << target->pointer << "\n";
    if (reinitializes_exact_moved_target || reinitializes_partially_moved_target) {
        mark_owned_binding_reinitialized(
            session.state.ownership_transfers,
            *target->ownership_owner_name
        );
        if (!seed_record_type_dynamic_array_local_cleanup_plans(
                *target->owner_name,
                *target->source_type_name,
                target->pointer,
                statement.line,
                context,
                session,
                diagnostics,
                output
            )) {
            return false;
        }
    }
    if (target->consumes_owned_value_on_store && target->source_type_name.has_value()) {
        if (auto consumed_name = consumed_owned_push_argument_name(
                statement.expression,
                *target->source_type_name,
                context,
                session
            )) {
            mark_owned_binding_consumed(session.state.ownership_transfers, std::move(*consumed_name));
        }
    }
    return true;
}

auto lower_call_statement(
    syntax::StatementSyntax const& statement,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> bool {
    if (statement.kind != syntax::StatementKind::expression_statement ||
        statement.expression.kind != syntax::ExpressionKind::call) {
        diagnostics.error(statement.line, "lowering call statement requires a call expression");
        return false;
    }
    if (auto detail = generic_specialization_source_ambiguity_detail(
            statement.expression,
            context.lowering,
            session.state
        )) {
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering does not yet support this call statement",
                ExpressionLoweringFailure {
                    .reason = ExpressionLoweringFailureReason::ambiguous_generic_specialization,
                    .detail = *detail,
                }
            )
        );
        return false;
    }
    if (statement.expression.left != nullptr &&
        statement.expression.left->kind == syntax::ExpressionKind::null_safe_member_access) {
        if (auto void_target = null_safe_member_call_void_target_name(
                statement.expression,
                context,
                session.state
            )) {
            static_cast<void>(*void_target);
            return lower_void_null_safe_member_call_statement(
                statement,
                context,
                session,
                diagnostics,
                output
            );
        }

        auto source_type = source_type_name_for_expression(
            statement.expression,
            context.lowering,
            session.state
        );
        if (!source_type.has_value()) {
            diagnostics.error(
                statement.line,
                "lowering does not yet support this null-safe call statement result type"
            );
            return false;
        }
        auto type = lowered_type_for_source_type_name(*source_type, context.lowering);
        if (!type.has_value() || type->type.empty()) {
            diagnostics.error(
                statement.line,
                "lowering does not yet support this null-safe call statement result type"
            );
            return false;
        }
        auto lowered = lower_expression(
            statement.expression,
            type->type,
            type->signedness,
            context,
            session,
            output,
            std::optional<std::string_view> {*source_type}
        );
        if (!lowered.has_value()) {
            diagnostics.error(
                statement.line,
                append_expression_lowering_failure(
                    "lowering does not yet support this null-safe call statement",
                    session.failures.expression
                )
            );
            return false;
        }
        return true;
    }
    if (statement.expression.left != nullptr &&
        statement.expression.left->kind == syntax::ExpressionKind::member_access) {
        if (statement.expression.left->text == "join" &&
            statement.expression.left->left != nullptr &&
            statement.expression.left->left->kind == syntax::ExpressionKind::name) {
            auto binding = session.state.thread_bindings.find(statement.expression.left->left->text);
            if (binding != session.state.thread_bindings.end() &&
                binding->second.result_type.type == "void") {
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
                            "lowering does not yet support this Unit thread join",
                            session.failures.expression
                        )
                    );
                    return false;
                }
                return true;
            }
        }
        if (lower_dynamic_array_push_statement(statement, context, session, diagnostics, output)) {
            return !diagnostics.has_errors();
        }
        auto resolved = resolve_member_call(statement.expression, context, session.state);
        auto function = diagnose_member_call_statement(statement, resolved, diagnostics);
        if (function == nullptr) {
            return false;
        }

        auto const target_name = member_call_target_name(resolved);
        if (function->return_type == "void") {
            return lower_void_member_call_statement(
                statement,
                *statement.expression.left->left,
                resolved.receiver.receiver_type_name,
                target_name,
                *function,
                context,
                session,
                diagnostics,
                output
            );
        }

        auto lowered = lower_expression(
            statement.expression,
            function->return_type,
            function->return_signedness,
            context,
            session,
            output
        );
        if (!lowered.has_value()) {
            diagnostics.error(
                statement.line,
                append_expression_lowering_failure(
                    "lowering does not yet support this call statement",
                    session.failures.expression
                )
            );
            return false;
        }
        return true;
    }

    auto type = infer_expression_type(statement.expression, context, session.state);
    if (!type.has_value() || type->type.empty()) {
        diagnostics.error(statement.line, "lowering does not yet support this call statement result type");
        return false;
    }
    if (type->type == "void") {
        if (statement.expression.left != nullptr &&
            statement.expression.left->kind == syntax::ExpressionKind::name &&
            (statement.expression.left->text == "raw_write" ||
             statement.expression.left->text == "volatile_write")) {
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
                        "lowering does not yet support this call statement",
                        session.failures.expression
                    )
                );
                return false;
            }
            return true;
        }
        if (statement.expression.left == nullptr ||
            statement.expression.left->kind != syntax::ExpressionKind::name) {
            diagnostics.error(statement.line, "lowering call statement requires a direct function name");
            return false;
        }
        auto function = context.lowering.functions.find(statement.expression.left->text);
        if (function == context.lowering.functions.end()) {
            diagnostics.error(statement.line, "lowering call statement target is unknown");
            return false;
        }
        return lower_void_call_statement(
            statement,
            statement.expression.left->text,
            function->second,
            context,
            session,
            diagnostics,
            output
        );
    }
    auto lowered = lower_expression(
        statement.expression,
        type->type,
        type->signedness,
        context,
        session,
        output
    );
    if (!lowered.has_value()) {
        diagnostics.error(
            statement.line,
            append_expression_lowering_failure(
                "lowering does not yet support this call statement",
                session.failures.expression
            )
        );
        return false;
    }
    return true;
}

auto record_deferred_cleanup(
    syntax::StatementSyntax const& statement,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics
) -> bool {
    if (session.state.defer_cleanup_scopes.empty()) {
        diagnostics.error(statement.line, "lowering defer statements requires an active cleanup scope");
        return false;
    }

    session.state.defer_cleanup_scopes.back().blocks.push_back(deferred_cleanup_block_for(statement));
    return true;
}

auto lower_loop_control_statement(
    syntax::StatementSyntax const& statement,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    DeferredCleanupBlockLowerer lower_cleanup_block
) -> bool {
    if (statement.kind != syntax::StatementKind::break_statement &&
        statement.kind != syntax::StatementKind::continue_statement) {
        diagnostics.error(statement.line, "loop-control lowering requires break or continue");
        return false;
    }
    if (session.state.loop_targets.empty()) {
        diagnostics.error(statement.line, "loop-control lowering requires an active loop");
        return false;
    }

    auto const targets = session.state.loop_targets.back();
    auto const& target = statement.kind == syntax::StatementKind::break_statement
        ? targets.break_target
        : targets.continue_target;
    if (!emit_deferred_cleanup_to_depth(
            targets.defer_cleanup_depth,
            context,
            session,
            diagnostics,
            output,
            lower_cleanup_block
        )) {
        return false;
    }
    if (!emit_abandoned_concurrency_handle_cleanup(context, session, diagnostics, output, targets.concurrency_baseline)) {
        return false;
    }
    if (statement.kind == syntax::StatementKind::break_statement &&
        targets.break_concurrency_states != nullptr) {
        targets.break_concurrency_states->push_back(ContinuingConcurrencyBranchState {
            .thread_bindings = session.state.thread_bindings,
            .task_bindings = session.state.task_bindings,
            .exit_block = session.state.current_block,
        });
    }
    if (statement.kind == syntax::StatementKind::continue_statement &&
        targets.carried_concurrency_state != nullptr) {
        store_loop_carried_concurrency_state(
            *targets.carried_concurrency_state,
            session.state,
            output
        );
    }
    emit_llvm_branch(output, target);
    return true;
}

auto lower_value_statement_block(
    std::vector<syntax::StatementSyntax> const& statements,
    std::string_view expected_llvm_type,
    IntegerSignedness expected_signedness,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    FinalControlFlowLowerer lower_final_control_flow,
    DeferredCleanupBlockLowerer lower_cleanup_block,
    std::optional<std::string_view> expected_source_type_name
) -> std::optional<LoweredExpression> {
    auto statement_pointers = statement_pointers_for(statements);
    return lower_value_statement_block(
        statement_pointers,
        expected_llvm_type,
        expected_signedness,
        context,
        session,
        diagnostics,
        output,
        lower_final_control_flow,
        lower_cleanup_block,
        expected_source_type_name
    );
}

auto lower_value_statement_block(
    std::vector<syntax::StatementSyntax const*> const& statements,
    std::string_view expected_llvm_type,
    IntegerSignedness expected_signedness,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    FinalControlFlowLowerer lower_final_control_flow,
    DeferredCleanupBlockLowerer lower_cleanup_block,
    std::optional<std::string_view> expected_source_type_name
) -> std::optional<LoweredExpression> {
    if (statements.empty()) {
        return std::nullopt;
    }
    DeferredCleanupScope defer_scope(session.state);

    for (auto index = std::size_t {0}; index + 1 < statements.size(); ++index) {
        auto const* statement = statements[index];
        if (statement == nullptr ||
            !lower_prefix_statement(
                *statement,
                expected_llvm_type,
                expected_signedness,
                context,
                session,
                diagnostics,
                output
            )) {
            return std::nullopt;
        }
    }

    auto const* final_statement = statements.back();
    if (final_statement == nullptr) {
        return std::nullopt;
    }
    if (final_statement->kind == syntax::StatementKind::if_statement ||
        final_statement->kind == syntax::StatementKind::switch_statement) {
        auto lowered = lower_final_control_flow(
            *final_statement,
            expected_llvm_type,
            expected_signedness,
            context,
            session,
            diagnostics,
            output,
            expected_source_type_name
        );
        if (!lowered.has_value()) {
            return std::nullopt;
        }
        if (!emit_value_block_deferred_cleanup(
                defer_scope,
                context,
                session,
                diagnostics,
                output,
                lower_cleanup_block
            )) {
            return std::nullopt;
        }
        return lowered;
    }

    auto const* expression = value_expression_for(*final_statement);
    if (expression == nullptr) {
        return std::nullopt;
    }
    auto lowered = lower_expression(
        *expression,
        expected_llvm_type,
        expected_signedness,
        context,
        session,
        output,
        expected_source_type_name
    );
    if (!lowered.has_value()) {
        return std::nullopt;
    }
    if (!emit_value_block_deferred_cleanup(
            defer_scope,
            context,
            session,
            diagnostics,
            output,
            lower_cleanup_block
        )) {
        return std::nullopt;
    }
    return lowered;
}

auto lower_value_statement_block(
    std::vector<std::unique_ptr<syntax::StatementSyntax>> const& statements,
    std::string_view expected_llvm_type,
    IntegerSignedness expected_signedness,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output,
    FinalControlFlowLowerer lower_final_control_flow,
    DeferredCleanupBlockLowerer lower_cleanup_block,
    std::optional<std::string_view> expected_source_type_name
) -> std::optional<LoweredExpression> {
    auto statement_pointers = statement_pointers_for(statements);
    return lower_value_statement_block(
        statement_pointers,
        expected_llvm_type,
        expected_signedness,
        context,
        session,
        diagnostics,
        output,
        lower_final_control_flow,
        lower_cleanup_block,
        expected_source_type_name
    );
}

}  // namespace orison::lowering
