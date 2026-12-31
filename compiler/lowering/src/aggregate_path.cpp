#include "orison/lowering/aggregate_path.hpp"

#include "orison/lowering/llvm_names.hpp"
#include "orison/lowering/ownership_transfer.hpp"
#include "orison/lowering/source_type_queries.hpp"

#include <algorithm>
#include <ostream>
#include <string>
#include <utility>

namespace orison::lowering {
namespace {

auto is_array_llvm_type(std::string_view type) -> bool {
    return type.starts_with("[");
}

auto refresh_cursor_layout(
    AggregatePathCursor& cursor,
    LoweringContext const& context
) -> AggregatePathError {
    if (auto layout = context.records.find(cursor.source_type_name); layout != context.records.end()) {
        cursor.record_layout = &layout->second;
        cursor.llvm_type_name = cursor.record_layout->llvm_type_name;
        cursor.expects_record_layout = true;
        return AggregatePathError::none;
    }

    auto lowered_type = llvm_type_for_source_type_name(cursor.source_type_name, context);
    if (!lowered_type.has_value()) {
        cursor.record_layout = nullptr;
        cursor.llvm_type_name.clear();
        cursor.expects_record_layout = false;
        return AggregatePathError::unsupported_element_type;
    }

    cursor.record_layout = nullptr;
    cursor.llvm_type_name = std::move(*lowered_type);
    cursor.expects_record_layout = false;
    return AggregatePathError::none;
}

}  // namespace

auto collect_aggregate_path(syntax::ExpressionSyntax const& expression) -> AggregatePath {
    auto path = AggregatePath {};
    auto const* base_expression = &expression;
    while (true) {
        if (base_expression->kind == syntax::ExpressionKind::member_access &&
            base_expression->left != nullptr) {
            path.steps.push_back(AggregatePathStep {
                .kind = AggregatePathStepKind::member,
                .field_name = base_expression->text,
            });
            base_expression = base_expression->left.get();
            continue;
        }
        if (base_expression->kind == syntax::ExpressionKind::index_access &&
            base_expression->left != nullptr && base_expression->arguments.size() == 1) {
            path.steps.push_back(AggregatePathStep {
                .kind = AggregatePathStepKind::index,
                .index_expression = &base_expression->arguments.front(),
            });
            base_expression = base_expression->left.get();
            continue;
        }
        break;
    }

    std::reverse(path.steps.begin(), path.steps.end());
    path.base_expression = base_expression;
    return path;
}

auto collect_named_aggregate_path(
    syntax::ExpressionSyntax const& expression
) -> std::optional<AggregatePath> {
    if (expression.kind != syntax::ExpressionKind::member_access &&
        expression.kind != syntax::ExpressionKind::index_access) {
        return std::nullopt;
    }

    auto path = collect_aggregate_path(expression);
    if (path.steps.empty() || path.base_expression == nullptr ||
        path.base_expression->kind != syntax::ExpressionKind::name) {
        return std::nullopt;
    }
    return path;
}

auto collect_temporary_aggregate_path(
    syntax::ExpressionSyntax const& expression
) -> std::optional<AggregatePath> {
    if (expression.kind != syntax::ExpressionKind::member_access &&
        expression.kind != syntax::ExpressionKind::index_access) {
        return std::nullopt;
    }

    auto path = collect_aggregate_path(expression);
    if (path.steps.empty() || path.base_expression == nullptr ||
        path.base_expression->kind == syntax::ExpressionKind::name) {
        return std::nullopt;
    }
    return path;
}

auto initialize_aggregate_path_cursor(
    std::string pointer,
    std::string source_type_name,
    LoweringContext const& context
) -> std::optional<AggregatePathCursor> {
    auto cursor = AggregatePathCursor {
        .pointer = std::move(pointer),
        .source_type_name = std::move(source_type_name),
    };
    if (refresh_cursor_layout(cursor, context) != AggregatePathError::none) {
        return std::nullopt;
    }
    return cursor;
}

auto advance_aggregate_path_member(
    AggregatePathCursor& cursor,
    std::string_view field_name,
    LoweringContext const& context,
    std::string pointer_name,
    std::ostream& output
) -> AggregatePathResult {
    if (!cursor.expects_record_layout || cursor.record_layout == nullptr) {
        return {.error = AggregatePathError::expected_record};
    }

    auto const* field = find_record_field(*cursor.record_layout, field_name);
    if (field == nullptr) {
        return {.error = AggregatePathError::unknown_field};
    }
    if (field->llvm_type.empty() || field->llvm_type == "void") {
        return {.error = AggregatePathError::unsupported_field_type};
    }

    output << "  " << pointer_name << " = getelementptr " << cursor.llvm_type_name
           << ", ptr " << cursor.pointer << ", i32 0, i32 " << field->index << "\n";
    cursor.pointer = std::move(pointer_name);
    cursor.source_type_name = field->source_type_name;
    cursor.llvm_type_name = field->llvm_type;

    if (auto error = refresh_cursor_layout(cursor, context); error != AggregatePathError::none) {
        return {.error = error};
    }
    return {};
}

auto advance_aggregate_path_member_with_temporary(
    AggregatePathCursor& cursor,
    std::string_view field_name,
    LoweringContext const& context,
    std::size_t& next_temporary_index,
    std::ostream& output
) -> AggregatePathResult {
    auto field_pointer_name = next_llvm_temporary_name(next_temporary_index);
    return advance_aggregate_path_member(
        cursor,
        field_name,
        context,
        std::move(field_pointer_name),
        output
    );
}

auto advance_aggregate_path_index(
    AggregatePathCursor& cursor,
    std::string index_value,
    LoweringContext const& context,
    std::string pointer_name,
    std::ostream& output
) -> AggregatePathResult {
    if (!is_array_llvm_type(cursor.llvm_type_name)) {
        return {.error = AggregatePathError::expected_array};
    }

    auto array_type = resolved_source_type_alias_name(cursor.source_type_name, context);
    auto element_source_type = array_type ? array_element_source_type_name(*array_type) : std::nullopt;
    if (!element_source_type) {
        return {.error = AggregatePathError::unsupported_element_source_type};
    }

    output << "  " << pointer_name << " = getelementptr " << cursor.llvm_type_name
           << ", ptr " << cursor.pointer << ", i64 0, i64 " << index_value << "\n";
    cursor.pointer = std::move(pointer_name);
    cursor.source_type_name = std::move(*element_source_type);

    if (auto error = refresh_cursor_layout(cursor, context); error != AggregatePathError::none) {
        return {.error = error};
    }
    return {};
}

auto advance_aggregate_path_index_with_temporary(
    AggregatePathCursor& cursor,
    std::string index_value,
    LoweringContext const& context,
    std::size_t& next_temporary_index,
    std::ostream& output
) -> AggregatePathResult {
    auto element_pointer_name = next_llvm_temporary_name(next_temporary_index);
    return advance_aggregate_path_index(
        cursor,
        std::move(index_value),
        context,
        std::move(element_pointer_name),
        output
    );
}

auto emit_aggregate_path_cursor_load(
    AggregatePathCursor const& cursor,
    std::string_view llvm_type,
    IntegerSignedness signedness,
    std::string result_name,
    std::ostream& output
) -> LoweredExpression {
    output << "  " << result_name << " = load " << llvm_type << ", ptr " << cursor.pointer << "\n";
    return LoweredExpression {
        .type = std::string(llvm_type),
        .value = std::move(result_name),
        .signedness = signedness,
    };
}

auto describe_named_aggregate_projection_access(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state,
    AggregateProjectionAccessIntent intent
) -> AggregateProjectionAccessPlan {
    auto plan = AggregateProjectionAccessPlan {
        .intent = intent,
    };

    auto path = collect_named_aggregate_path(expression);
    if (!path.has_value() || path->base_expression == nullptr || path->steps.empty()) {
        return plan;
    }

    if (path->base_expression->kind == syntax::ExpressionKind::name) {
        plan.binding_name = path->base_expression->text;
        plan.receiver_projection = path->base_expression->text == "this";
    }

    for (auto const& step : path->steps) {
        if (step.kind != AggregatePathStepKind::member || step.field_name.empty()) {
            plan.binding_name.clear();
            break;
        }
        if (!plan.binding_name.empty()) {
            plan.binding_name += ".";
        }
        plan.binding_name += step.field_name;
    }

    auto base_source_type = source_type_name_for_expression(*path->base_expression, context, state);
    if (!base_source_type.has_value() ||
        dynamic_array_element_source_type_name(*base_source_type).has_value()) {
        plan.status = AggregateProjectionAccessStatus::non_owned_projection;
        return plan;
    }

    auto projected_source_type = source_type_name_for_expression(expression, context, state);
    if (!projected_source_type.has_value() ||
        !is_owned_transfer_source_type(*projected_source_type, context)) {
        plan.status = AggregateProjectionAccessStatus::non_owned_projection;
        if (projected_source_type.has_value()) {
            plan.source_type_name = std::move(*projected_source_type);
        }
        return plan;
    }
    plan.source_type_name = std::move(*projected_source_type);

    if (plan.receiver_projection || intent == AggregateProjectionAccessIntent::explicit_transfer) {
        plan.status = AggregateProjectionAccessStatus::allowed;
        return plan;
    }

    if (intent == AggregateProjectionAccessIntent::value_read) {
        plan.status = AggregateProjectionAccessStatus::requires_explicit_boundary;
        return plan;
    }

    plan.status = AggregateProjectionAccessStatus::boundary_not_enabled;
    return plan;
}

auto render_aggregate_path_error(AggregatePathError error) -> std::string_view {
    switch (error) {
    case AggregatePathError::none:
        return "none";
    case AggregatePathError::no_steps:
        return "no aggregate path steps";
    case AggregatePathError::unsupported_base:
        return "unsupported aggregate path base";
    case AggregatePathError::unsupported_source_type:
        return "unsupported aggregate source type";
    case AggregatePathError::expected_record:
        return "expected record";
    case AggregatePathError::unknown_field:
        return "unknown field";
    case AggregatePathError::unsupported_field_type:
        return "unsupported field type";
    case AggregatePathError::expected_array:
        return "expected array";
    case AggregatePathError::unsupported_element_source_type:
        return "unsupported element source type";
    case AggregatePathError::unsupported_element_type:
        return "unsupported element type";
    }
    return "unknown aggregate path error";
}

auto render_aggregate_projection_access_intent(
    AggregateProjectionAccessIntent intent
) -> std::string_view {
    switch (intent) {
    case AggregateProjectionAccessIntent::value_read:
        return "value_read";
    case AggregateProjectionAccessIntent::explicit_transfer:
        return "explicit_transfer";
    case AggregateProjectionAccessIntent::shared_borrow:
        return "shared_borrow";
    case AggregateProjectionAccessIntent::exclusive_borrow:
        return "exclusive_borrow";
    case AggregateProjectionAccessIntent::clone_value:
        return "clone_value";
    }
    return "unknown";
}

auto render_aggregate_projection_access_status(
    AggregateProjectionAccessStatus status
) -> std::string_view {
    switch (status) {
    case AggregateProjectionAccessStatus::not_named_aggregate_path:
        return "not_named_aggregate_path";
    case AggregateProjectionAccessStatus::non_owned_projection:
        return "non_owned_projection";
    case AggregateProjectionAccessStatus::allowed:
        return "allowed";
    case AggregateProjectionAccessStatus::requires_explicit_boundary:
        return "requires_explicit_boundary";
    case AggregateProjectionAccessStatus::boundary_not_enabled:
        return "boundary_not_enabled";
    }
    return "unknown";
}

auto aggregate_projection_access_diagnostic(
    AggregateProjectionAccessPlan const& plan
) -> std::string {
    switch (plan.status) {
    case AggregateProjectionAccessStatus::requires_explicit_boundary:
        return "aggregate path read of owned projection requires an explicit ownership transfer";
    case AggregateProjectionAccessStatus::boundary_not_enabled:
        return "aggregate projection " +
            std::string(render_aggregate_projection_access_intent(plan.intent)) +
            " boundary is not enabled";
    case AggregateProjectionAccessStatus::not_named_aggregate_path:
    case AggregateProjectionAccessStatus::non_owned_projection:
    case AggregateProjectionAccessStatus::allowed:
        return {};
    }
    return {};
}

auto aggregate_projection_access_plan_report(
    AggregateProjectionAccessPlan const& plan
) -> std::string {
    auto report = std::string {"aggregate projection access intent "};
    report += render_aggregate_projection_access_intent(plan.intent);
    report += " status ";
    report += render_aggregate_projection_access_status(plan.status);
    report += " binding ";
    report += plan.binding_name.empty() ? "<none>" : plan.binding_name;
    report += " source ";
    report += plan.source_type_name.empty() ? "<unknown>" : plan.source_type_name;
    report += " receiver ";
    report += plan.receiver_projection ? "true" : "false";

    auto diagnostic = aggregate_projection_access_diagnostic(plan);
    if (!diagnostic.empty()) {
        report += " diagnostic ";
        report += diagnostic;
    }
    return report;
}

}  // namespace orison::lowering
