#include "orison/lowering/source_type_queries.hpp"

#include "orison/lowering/aggregate_path.hpp"
#include "orison/lowering/addressable_binding.hpp"
#include "orison/lowering/dynamic_array_runtime.hpp"
#include "orison/lowering/generic_call_resolution.hpp"
#include "orison/lowering/llvm_names.hpp"
#include "orison/lowering/member_call_receiver.hpp"
#include "orison/lowering/null_safe_plan.hpp"
#include "orison/lowering/runtime_index_expression.hpp"
#include "orison/lowering/statement_pointer_adapter.hpp"
#include "orison/lowering/type_lowering.hpp"

#include <algorithm>
#include <array>
#include <iterator>
#include <memory>
#include <unordered_set>
#include <utility>

namespace orison::lowering {

auto source_type_name_for_record_constructor(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> std::optional<std::string>;

namespace {

auto is_trivially_finalizable_source_type_impl(
    std::string_view source_type_name,
    LoweringContext const& context,
    std::unordered_set<std::string>& visiting
) -> bool {
    // A declared aggregate such as ByteBuffer can start with a scalar name.
    auto source_type = std::string {source_type_name};
    if (!context.records.contains(source_type) && !context.choices.contains(source_type) &&
        is_scalar_or_nonowning_source_type(source_type_name)) {
        return true;
    }
    if (dynamic_array_element_source_type_name(source_type_name).has_value()) {
        return false;
    }
    if (auto element_source_type = array_element_source_type_name(source_type_name)) {
        return is_trivially_finalizable_source_type_impl(*element_source_type, context, visiting);
    }
    if (auto payload = maybe_payload_source_type_name(source_type_name)) {
        return is_trivially_finalizable_source_type_impl(*payload, context, visiting);
    }

    if (!visiting.insert(source_type).second) {
        return false;
    }
    auto record = context.records.find(source_type);
    auto result = false;
    if (record != context.records.end()) {
        result = std::ranges::all_of(
            record->second.fields,
            [&](LoweredRecordField const& field) {
                return is_trivially_finalizable_source_type_impl(field.source_type_name, context, visiting);
            }
        );
    } else if (auto choice = context.choices.find(source_type); choice != context.choices.end()) {
        result = std::ranges::all_of(
            choice->second.variants,
            [&](LoweredChoiceVariant const& variant) {
                return std::ranges::all_of(
                    variant.payloads,
                    [&](LoweredChoicePayload const& payload) {
                        return is_trivially_finalizable_source_type_impl(
                            payload.source_type_name,
                            context,
                            visiting
                        );
                    }
                );
            }
        );
    }
    visiting.erase(source_type);
    return result;
}

auto computed_dynamic_array_for_base_name(
    std::string_view cleanup_owner_name,
    FunctionLoweringState const& state
) -> std::string {
    auto name = llvm_identifier_fragment(cleanup_owner_name) + ".computed_for";
    name += state.computed_dynamic_array_for_unique_suffix;
    return name;
}

auto computed_dynamic_array_production_cleanup_authorized(
    FunctionLoweringState const& state,
    std::string_view cleanup_owner_name
) -> bool {
    return state.computed_dynamic_array_production_cleanup_authorized_owners.contains(
        std::string {cleanup_owner_name}
    );
}

auto append_aggregate_owner_step(
    std::string& owner_name,
    AggregatePathStep const& step
) -> bool {
    if (step.kind == AggregatePathStepKind::member && !step.field_name.empty()) {
        owner_name += ".";
        owner_name += step.field_name;
        return true;
    }
    if (step.kind == AggregatePathStepKind::index && step.index_expression != nullptr) {
        owner_name += aggregate_index_owner_suffix(*step.index_expression);
        return true;
    }
    return false;
}

auto aggregate_path_owner_name(
    AggregatePath const& path
) -> std::optional<std::string> {
    if (path.base_expression == nullptr || path.base_expression->text.empty()) {
        return std::nullopt;
    }

    auto owner_name = path.base_expression->text;
    for (auto const& step : path.steps) {
        if (!append_aggregate_owner_step(owner_name, step)) {
            return std::nullopt;
        }
    }
    return owner_name;
}

auto aggregate_member_path_owner_name(
    syntax::ExpressionSyntax const& expression
) -> std::optional<std::string> {
    auto path = collect_named_aggregate_path(expression);
    if (!path.has_value()) {
        return std::nullopt;
    }
    return aggregate_path_owner_name(*path);
}

auto static_indexed_aggregate_owner_name(
    syntax::ExpressionSyntax const& expression
) -> std::optional<std::string> {
    if (expression.kind != syntax::ExpressionKind::index_access) {
        return std::nullopt;
    }
    return aggregate_member_path_owner_name(expression);
}

auto returned_aggregate_computed_dynamic_array_owner_name_impl(
    syntax::ExpressionSyntax const& expression
) -> std::optional<std::string> {
    auto path = collect_temporary_aggregate_path(expression);
    if (!path.has_value() || path->base_expression == nullptr) {
        return std::nullopt;
    }

    auto owner_name = std::string {"returned_aggregate."};
    owner_name += llvm_identifier_fragment(runtime_index_expression_key(*path->base_expression));
    for (auto const& step : path->steps) {
        if (!append_aggregate_owner_step(owner_name, step)) {
            return std::nullopt;
        }
    }
    return owner_name;
}

auto named_or_static_indexed_dynamic_array_leaf(
    syntax::ExpressionSyntax const& expression
) -> bool {
    if (expression.kind == syntax::ExpressionKind::name) {
        return true;
    }
    if (expression.kind == syntax::ExpressionKind::member_access) {
        return aggregate_member_path_owner_name(expression).has_value();
    }
    return static_indexed_aggregate_owner_name(expression).has_value();
}

struct ReusableRuntimeIndexType {
    LoweredType type;
    bool contextual_literal = false;
};

auto reusable_runtime_index_type(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> std::optional<ReusableRuntimeIndexType>;

auto named_reusable_index_path(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> bool {
    if (expression.kind == syntax::ExpressionKind::name) {
        return true;
    }
    if (expression.kind == syntax::ExpressionKind::member_access) {
        return expression.left != nullptr &&
            named_reusable_index_path(*expression.left, context, state);
    }
    return expression.kind == syntax::ExpressionKind::index_access &&
        expression.left != nullptr && expression.arguments.size() == 1 &&
        named_reusable_index_path(*expression.left, context, state) &&
        reusable_runtime_index_type(expression.arguments.front(), context, state).has_value();
}

auto merge_reusable_runtime_index_types(
    ReusableRuntimeIndexType const& left,
    ReusableRuntimeIndexType const& right
) -> std::optional<ReusableRuntimeIndexType> {
    if (left.contextual_literal) {
        return right;
    }
    if (right.contextual_literal) {
        return left;
    }
    if (left.type.type != right.type.type || left.type.signedness != right.type.signedness) {
        return std::nullopt;
    }
    return left;
}

auto pure_boolean_expression(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> bool {
    using syntax::ExpressionKind;
    if (expression.kind == ExpressionKind::boolean_literal) {
        return true;
    }
    if (expression.kind == ExpressionKind::name) {
        auto source_type = state.source_type_names.find(expression.text);
        if (source_type == state.source_type_names.end()) {
            return false;
        }
        auto resolved_source_type = resolved_source_type_alias_name(source_type->second, context);
        return resolved_source_type.has_value() && *resolved_source_type == "Bool";
    }
    if (expression.kind == ExpressionKind::member_access ||
        expression.kind == ExpressionKind::index_access) {
        if (!named_reusable_index_path(expression, context, state)) {
            return false;
        }
        auto source_type = source_type_name_for_expression(expression, context, state);
        if (!source_type.has_value()) {
            return false;
        }
        auto resolved_source_type = resolved_source_type_alias_name(*source_type, context);
        return resolved_source_type.has_value() && *resolved_source_type == "Bool";
    }
    if (expression.kind == ExpressionKind::unary) {
        return expression.text == "not" && expression.left != nullptr &&
            pure_boolean_expression(*expression.left, context, state);
    }
    if (expression.kind != ExpressionKind::binary || expression.left == nullptr ||
        expression.right == nullptr) {
        return false;
    }
    if (expression.text == "and" || expression.text == "or") {
        return pure_boolean_expression(*expression.left, context, state) &&
            pure_boolean_expression(*expression.right, context, state);
    }
    if (expression.text != "==" && expression.text != "!=" && expression.text != "<" &&
        expression.text != "<=" && expression.text != ">" && expression.text != ">=") {
        return false;
    }
    auto left_type = reusable_runtime_index_type(*expression.left, context, state);
    auto right_type = reusable_runtime_index_type(*expression.right, context, state);
    return left_type.has_value() && right_type.has_value() &&
        merge_reusable_runtime_index_types(*left_type, *right_type).has_value();
}

auto reusable_record_constructor_type(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> std::optional<std::string> {
    if (expression.kind != syntax::ExpressionKind::call ||
        expression.left == nullptr ||
        expression.left->kind != syntax::ExpressionKind::name) {
        return std::nullopt;
    }

    auto constructor_type = source_type_name_for_record_constructor(expression, context, state);
    if (!constructor_type.has_value()) {
        return std::nullopt;
    }

    auto constructor_layout = context.records.find(*constructor_type);
    if (constructor_layout == context.records.end() ||
        constructor_layout->second.fields.size() != expression.arguments.size()) {
        return std::nullopt;
    }
    for (auto index = std::size_t {0}; index < expression.arguments.size(); ++index) {
        auto const& field = constructor_layout->second.fields[index];
        if (context.records.contains(field.source_type_name)) {
            auto nested_constructor_type = reusable_record_constructor_type(
                expression.arguments[index],
                context,
                state
            );
            if (!nested_constructor_type.has_value() ||
                *nested_constructor_type != field.source_type_name) {
                return std::nullopt;
            }
            continue;
        }

        auto argument_type = reusable_runtime_index_type(
            expression.arguments[index],
            context,
            state
        );
        auto field_type = lowered_type_for_source_type_name(field.source_type_name, context);
        if (!argument_type.has_value() || !field_type.has_value() ||
            field_type->signedness == IntegerSignedness::not_integer ||
            (!argument_type->contextual_literal &&
             (argument_type->type.type != field_type->type ||
              argument_type->type.signedness != field_type->signedness))) {
            return std::nullopt;
        }
    }
    return constructor_type;
}

auto reusable_runtime_index_type(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> std::optional<ReusableRuntimeIndexType> {
    using syntax::ExpressionKind;
    switch (expression.kind) {
        case ExpressionKind::name: {
            auto source_type = state.source_type_names.find(expression.text);
            if (source_type == state.source_type_names.end()) {
                return std::nullopt;
            }
            auto lowered_type = lowered_type_for_source_type_name(source_type->second, context);
            if (!lowered_type.has_value() ||
                lowered_type->signedness == IntegerSignedness::not_integer) {
                return std::nullopt;
            }
            return ReusableRuntimeIndexType {.type = std::move(*lowered_type)};
        }
        case ExpressionKind::member_access:
        case ExpressionKind::index_access: {
            if (!named_reusable_index_path(expression, context, state)) {
                auto path = collect_temporary_aggregate_path(expression);
                if (!path.has_value() || path->base_expression == nullptr ||
                    !reusable_record_constructor_type(
                        *path->base_expression,
                        context,
                        state
                    ).has_value() ||
                    std::ranges::any_of(path->steps, [](AggregatePathStep const& step) {
                        return step.kind != AggregatePathStepKind::member;
                    })) {
                    return std::nullopt;
                }
            }
            auto source_type = source_type_name_for_expression(expression, context, state);
            if (!source_type.has_value()) {
                return std::nullopt;
            }
            auto lowered_type = lowered_type_for_source_type_name(*source_type, context);
            if (!lowered_type.has_value() ||
                lowered_type->signedness == IntegerSignedness::not_integer) {
                return std::nullopt;
            }
            return ReusableRuntimeIndexType {.type = std::move(*lowered_type)};
        }
        case ExpressionKind::integer_literal:
            return ReusableRuntimeIndexType {.contextual_literal = true};
        case ExpressionKind::unary:
            if (expression.left == nullptr ||
                (expression.text != "+" && expression.text != "-" && expression.text != "bit_not")) {
                return std::nullopt;
            }
            return reusable_runtime_index_type(*expression.left, context, state);
        case ExpressionKind::cast: {
            auto lowered_type = lowered_type_for_source_type_name(expression.text, context);
            if (expression.left == nullptr || !lowered_type.has_value() ||
                lowered_type->signedness == IntegerSignedness::not_integer ||
                !reusable_runtime_index_type(*expression.left, context, state).has_value()) {
                return std::nullopt;
            }
            return ReusableRuntimeIndexType {.type = std::move(*lowered_type)};
        }
        case ExpressionKind::binary: {
            if (expression.left == nullptr || expression.right == nullptr ||
                (expression.text != "+" && expression.text != "-" && expression.text != "*" &&
                 expression.text != "/" && expression.text != "%" && expression.text != "bit_and" &&
                 expression.text != "bit_or" && expression.text != "bit_xor" &&
                 expression.text != "shift_left" && expression.text != "shift_right")) {
                return std::nullopt;
            }
            auto left_type = reusable_runtime_index_type(*expression.left, context, state);
            auto right_type = reusable_runtime_index_type(*expression.right, context, state);
            if (!left_type.has_value() || !right_type.has_value()) {
                return std::nullopt;
            }
            return merge_reusable_runtime_index_types(*left_type, *right_type);
        }
        case ExpressionKind::ternary: {
            if (expression.left == nullptr || expression.right == nullptr ||
                expression.alternate == nullptr ||
                !pure_boolean_expression(*expression.left, context, state)) {
                return std::nullopt;
            }
            auto then_type = reusable_runtime_index_type(*expression.right, context, state);
            auto else_type = reusable_runtime_index_type(*expression.alternate, context, state);
            if (!then_type.has_value() || !else_type.has_value()) {
                return std::nullopt;
            }
            return merge_reusable_runtime_index_types(*then_type, *else_type);
        }
        case ExpressionKind::float_literal:
        case ExpressionKind::string_literal:
        case ExpressionKind::boolean_literal:
        case ExpressionKind::array_literal:
        case ExpressionKind::task:
        case ExpressionKind::thread:
        case ExpressionKind::call:
        case ExpressionKind::null_safe_member_access:
            return std::nullopt;
    }
    return std::nullopt;
}

auto matching_name_indexed_distinct_root_paths(
    syntax::ExpressionSyntax const& left,
    syntax::ExpressionSyntax const& right,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> bool {
    auto left_path = collect_named_aggregate_path(left);
    auto right_path = collect_named_aggregate_path(right);
    if (!left_path.has_value() || !right_path.has_value() ||
        left_path->base_expression == nullptr || right_path->base_expression == nullptr ||
        left_path->base_expression->text == right_path->base_expression->text ||
        left_path->steps.size() != right_path->steps.size()) {
        return false;
    }

    auto saw_runtime_index = false;
    for (auto index = std::size_t {0}; index < left_path->steps.size(); ++index) {
        auto const& left_step = left_path->steps[index];
        auto const& right_step = right_path->steps[index];
        if (left_step.kind != right_step.kind) {
            return false;
        }
        if (left_step.kind == AggregatePathStepKind::member) {
            if (left_step.field_name != right_step.field_name) {
                return false;
            }
            continue;
        }
        if (left_step.index_expression == nullptr || right_step.index_expression == nullptr) {
            return false;
        }

        auto left_literal = decimal_integer_literal_text(*left_step.index_expression);
        auto right_literal = decimal_integer_literal_text(*right_step.index_expression);
        if (left_literal.has_value() || right_literal.has_value()) {
            if (!left_literal.has_value() || !right_literal.has_value() ||
                *left_literal != *right_literal) {
                return false;
            }
            continue;
        }
        if (!reusable_runtime_index_type(*left_step.index_expression, context, state).has_value() ||
            !reusable_runtime_index_type(*right_step.index_expression, context, state).has_value() ||
            runtime_index_expression_key(*left_step.index_expression) !=
                runtime_index_expression_key(*right_step.index_expression)) {
            return false;
        }
        saw_runtime_index = true;
    }
    return saw_runtime_index;
}

auto clone_expression(syntax::ExpressionSyntax const& expression) -> syntax::ExpressionSyntax {
    auto cloned = syntax::ExpressionSyntax {
        .kind = expression.kind,
        .line = expression.line,
        .text = expression.text,
        .generic_arguments = expression.generic_arguments,
    };
    cloned.arguments.reserve(expression.arguments.size());
    for (auto const& argument : expression.arguments) {
        cloned.arguments.push_back(clone_expression(argument));
    }
    if (expression.left != nullptr) {
        cloned.left = std::make_unique<syntax::ExpressionSyntax>(clone_expression(*expression.left));
    }
    if (expression.right != nullptr) {
        cloned.right = std::make_unique<syntax::ExpressionSyntax>(clone_expression(*expression.right));
    }
    if (expression.alternate != nullptr) {
        cloned.alternate = std::make_unique<syntax::ExpressionSyntax>(clone_expression(*expression.alternate));
    }
    return cloned;
}

auto member_expression(
    syntax::ExpressionSyntax base,
    std::string field_name
) -> syntax::ExpressionSyntax {
    auto expression = syntax::ExpressionSyntax {};
    expression.kind = syntax::ExpressionKind::member_access;
    expression.text = std::move(field_name);
    expression.left = std::make_unique<syntax::ExpressionSyntax>(std::move(base));
    return expression;
}

auto index_expression(
    syntax::ExpressionSyntax base,
    syntax::ExpressionSyntax index_argument
) -> syntax::ExpressionSyntax {
    auto expression = syntax::ExpressionSyntax {};
    expression.kind = syntax::ExpressionKind::index_access;
    expression.left = std::make_unique<syntax::ExpressionSyntax>(std::move(base));
    expression.arguments.push_back(std::move(index_argument));
    return expression;
}

auto projected_helper_call_base(
    syntax::ExpressionSyntax const& expression
) -> syntax::ExpressionSyntax const* {
    auto const* current = &expression;
    while ((current->kind == syntax::ExpressionKind::member_access ||
            current->kind == syntax::ExpressionKind::index_access) &&
           current->left != nullptr) {
        current = current->left.get();
    }
    if (current->kind == syntax::ExpressionKind::call &&
        current->left != nullptr &&
        current->left->kind == syntax::ExpressionKind::name) {
        return current;
    }
    return nullptr;
}

auto projected_argument_for_aggregate_chain(
    syntax::ExpressionSyntax const& expression,
    syntax::ExpressionSyntax argument
) -> syntax::ExpressionSyntax {
    if (expression.kind == syntax::ExpressionKind::member_access &&
        expression.left != nullptr) {
        auto projected_base = projected_argument_for_aggregate_chain(*expression.left, std::move(argument));
        return member_expression(std::move(projected_base), expression.text);
    }
    if (expression.kind == syntax::ExpressionKind::index_access &&
        expression.left != nullptr &&
        !expression.arguments.empty()) {
        auto projected_base = projected_argument_for_aggregate_chain(*expression.left, std::move(argument));
        return index_expression(std::move(projected_base), clone_expression(expression.arguments.front()));
    }
    return argument;
}

auto aggregate_projection_root_name(
    syntax::ExpressionSyntax const& expression
) -> std::optional<std::string> {
    auto const* current = &expression;
    while ((current->kind == syntax::ExpressionKind::member_access ||
            current->kind == syntax::ExpressionKind::index_access) &&
           current->left != nullptr) {
        current = current->left.get();
    }
    if (current->kind == syntax::ExpressionKind::name && !current->text.empty()) {
        return current->text;
    }
    return std::nullopt;
}

auto function_parameter_index_named(
    syntax::FunctionSyntax const& function,
    std::string_view name
) -> std::optional<std::size_t> {
    for (auto index = std::size_t {0}; index < function.parameters.size(); ++index) {
        if (function.parameters[index].name == name) {
            return index;
        }
    }
    return std::nullopt;
}

auto push_computed_dynamic_array_leaf_descriptor(
    syntax::ExpressionSyntax const& expression,
    std::string_view source_type_name,
    LoweringContext const& context,
    FunctionLoweringState const& state,
    std::vector<DynamicArrayIterableDescriptorPlan>& descriptors
) -> bool {
    auto descriptor = plan_dynamic_array_iterable_descriptor(expression, context, state);
    if (descriptor.source_type_name != source_type_name || descriptor.owner_name.empty()) {
        return false;
    }
    descriptors.push_back(std::move(descriptor));
    return true;
}

auto push_returned_aggregate_computed_dynamic_array_leaf_descriptor(
    syntax::ExpressionSyntax const& expression,
    std::string_view source_type_name,
    LoweringContext const& context,
    std::vector<DynamicArrayIterableDescriptorPlan>& descriptors
) -> bool {
    if (auto const* helper_call = projected_helper_call_base(expression)) {
        if (!helper_call->arguments.empty()) {
            return false;
        }
    }

    auto owner_name = returned_aggregate_computed_dynamic_array_owner_name_impl(expression);
    if (!owner_name.has_value()) {
        return false;
    }

    auto sequence = dynamic_sequence_source_type(source_type_name);
    if (!sequence.has_value() || sequence->kind != DynamicSequenceKind::dynamic_array) {
        return false;
    }

    auto cleanup_plan = plan_dynamic_array_descriptor_cleanup(
        *owner_name,
        source_type_name,
        context
    );
    if (!cleanup_plan.has_value() || cleanup_plan->descriptor_storage_name.empty()) {
        return false;
    }

    descriptors.push_back(DynamicArrayIterableDescriptorPlan {
        .kind = DynamicArrayIterableDescriptorPlanKind::named_descriptor_owner,
        .cleanup_owner_proof_status =
            DynamicArrayIterableCleanupOwnerProofStatus::audit_runtime_aggregate_descriptor,
        .source_type_name = std::string {source_type_name},
        .element_source_type_name = std::move(sequence->element_source_type_name),
        .owner_name = std::move(*owner_name),
        .descriptor_storage = std::move(cleanup_plan->descriptor_storage_name),
        .can_lower_now = false,
        .cleanup_owner_proven = false,
    });
    return true;
}

auto apply_forwarded_owner_resolution_failure_reason(
    ComputedDynamicArrayIterableUnsupportedReason& unsupported_reason,
    bool depth_exhausted,
    bool alias_reassigned,
    bool multiple_result_statements,
    bool argument_shape,
    bool callee_shape,
    bool owner_read
) -> void {
    if (unsupported_reason != ComputedDynamicArrayIterableUnsupportedReason::none) {
        return;
    }
    if (depth_exhausted) {
        unsupported_reason =
            ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_depth_exhausted;
    } else if (alias_reassigned) {
        unsupported_reason =
            ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_alias_reassigned;
    } else if (multiple_result_statements) {
        unsupported_reason =
            ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_multiple_result_statements;
    } else if (argument_shape) {
        unsupported_reason =
            ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_argument_shape;
    } else if (callee_shape) {
        unsupported_reason =
            ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_callee_shape;
    } else if (owner_read) {
        unsupported_reason =
            ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_owner_read;
    } else {
        unsupported_reason =
            ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_unsupported_shape;
    }
}

auto matching_dynamic_array_cleanup_plan(
    std::vector<DynamicArrayDescriptorCleanupPlan> const& cleanup_plans,
    std::string_view owner_name,
    std::string_view source_type_name
) -> DynamicArrayDescriptorCleanupPlan const* {
    for (auto const& cleanup_plan : cleanup_plans) {
        if (cleanup_plan.owner_name == owner_name &&
            cleanup_plan.source_type_name == source_type_name) {
            return &cleanup_plan;
        }
    }
    return nullptr;
}

auto matching_dynamic_array_cleanup_plan(
    FunctionLoweringState const& state,
    std::string_view owner_name,
    std::string_view source_type_name
) -> DynamicArrayDescriptorCleanupPlan const* {
    if (auto const* cleanup_plan = matching_dynamic_array_cleanup_plan(
            state.dynamic_array_local_cleanup_plans,
            owner_name,
            source_type_name
        )) {
        return cleanup_plan;
    }
    return matching_dynamic_array_cleanup_plan(
        state.dynamic_array_iterable_cleanup_owner_plans,
        owner_name,
        source_type_name
    );
}

auto final_value_statement_for(
    syntax::FunctionSyntax const& function
) -> syntax::StatementSyntax const* {
    if (function.body_statements.empty()) {
        return nullptr;
    }
    return &function.body_statements.back();
}

auto parameter_index_named(
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view name,
    std::string_view source_type_name
) -> std::optional<std::size_t> {
    if (function.parameters.size() != signature.parameter_source_type_names.size()) {
        return std::nullopt;
    }
    for (auto index = std::size_t {0}; index < function.parameters.size(); ++index) {
        if (function.parameters[index].name == name &&
            signature.parameter_source_type_names[index] == source_type_name) {
            return index;
        }
    }
    return std::nullopt;
}

auto local_alias_parameter_index_for_pair(
    syntax::StatementSyntax const& binding,
    syntax::StatementSyntax const& final_statement,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name
) -> std::optional<std::size_t> {
    if (final_statement.kind != syntax::StatementKind::expression_statement &&
        final_statement.kind != syntax::StatementKind::return_statement) {
        return std::nullopt;
    }

    if ((binding.kind != syntax::StatementKind::let_binding &&
        binding.kind != syntax::StatementKind::var_binding) ||
        binding.name != final_statement.expression.text ||
        render_source_type_name(binding.annotated_type) != source_type_name ||
        final_statement.expression.kind != syntax::ExpressionKind::name ||
        binding.expression.kind != syntax::ExpressionKind::name) {
        return std::nullopt;
    }

    return parameter_index_named(
        function,
        signature,
        binding.expression.text,
        source_type_name
    );
}

auto expression_mentions_name(
    syntax::ExpressionSyntax const& expression,
    std::string_view name
) -> bool {
    if (expression.kind == syntax::ExpressionKind::name && expression.text == name) {
        return true;
    }
    if (expression.left != nullptr && expression_mentions_name(*expression.left, name)) {
        return true;
    }
    if (expression.right != nullptr && expression_mentions_name(*expression.right, name)) {
        return true;
    }
    if (expression.alternate != nullptr && expression_mentions_name(*expression.alternate, name)) {
        return true;
    }
    for (auto const& argument : expression.arguments) {
        if (expression_mentions_name(argument, name)) {
            return true;
        }
    }
    return false;
}

auto expression_mentions_any_name(
    syntax::ExpressionSyntax const& expression,
    std::vector<std::string> const& names
) -> bool {
    return std::any_of(
        names.begin(),
        names.end(),
        [&expression](std::string const& name) {
            return expression_mentions_name(expression, name);
        }
    );
}

auto read_only_forwarding_marker_expression(
    syntax::ExpressionSyntax const& expression
) -> bool {
    switch (expression.kind) {
        case syntax::ExpressionKind::name:
        case syntax::ExpressionKind::integer_literal:
        case syntax::ExpressionKind::boolean_literal:
            return true;
        case syntax::ExpressionKind::member_access:
        case syntax::ExpressionKind::null_safe_member_access:
            return expression.left != nullptr &&
                read_only_forwarding_marker_expression(*expression.left);
        case syntax::ExpressionKind::index_access:
            if (expression.left == nullptr ||
                !read_only_forwarding_marker_expression(*expression.left)) {
                return false;
            }
            return std::all_of(
                expression.arguments.begin(),
                expression.arguments.end(),
                [](syntax::ExpressionSyntax const& argument) {
                    return read_only_forwarding_marker_expression(argument);
                }
            );
        case syntax::ExpressionKind::cast:
        case syntax::ExpressionKind::unary:
            return expression.left != nullptr &&
                read_only_forwarding_marker_expression(*expression.left);
        case syntax::ExpressionKind::binary:
            return expression.left != nullptr && expression.right != nullptr &&
                read_only_forwarding_marker_expression(*expression.left) &&
                read_only_forwarding_marker_expression(*expression.right);
        case syntax::ExpressionKind::ternary:
            return expression.left != nullptr && expression.right != nullptr &&
                expression.alternate != nullptr &&
                read_only_forwarding_marker_expression(*expression.left) &&
                read_only_forwarding_marker_expression(*expression.right) &&
                read_only_forwarding_marker_expression(*expression.alternate);
        default:
            return false;
    }
}

auto harmless_alias_forwarding_statement(
    syntax::StatementSyntax const& statement,
    std::string_view alias_name,
    std::string_view owner_name
) -> bool {
    if (statement.kind != syntax::StatementKind::let_binding &&
        statement.kind != syntax::StatementKind::var_binding) {
        return false;
    }
    if (statement.name == alias_name || statement.name == owner_name) {
        return false;
    }
    if (!read_only_forwarding_marker_expression(statement.expression)) {
        return false;
    }
    return !expression_mentions_name(statement.expression, alias_name);
}

auto statement_contains_assignment(
    syntax::StatementSyntax const& statement
) -> bool {
    if (statement.kind == syntax::StatementKind::assignment_statement) {
        return true;
    }
    for (auto const& nested : statement.nested_statements) {
        if (statement_contains_assignment(nested)) {
            return true;
        }
    }
    for (auto const& alternate : statement.alternate_statements) {
        if (statement_contains_assignment(alternate)) {
            return true;
        }
    }
    for (auto const& switch_case : statement.switch_cases) {
        for (auto const& case_statement : switch_case.statements) {
            if (case_statement != nullptr && statement_contains_assignment(*case_statement)) {
                return true;
            }
        }
    }
    return false;
}

auto statement_contains_owner_read(
    syntax::StatementSyntax const& statement,
    std::vector<std::string> const& owner_names
) -> bool {
    if (expression_mentions_any_name(statement.assignment_target, owner_names) ||
        expression_mentions_any_name(statement.expression, owner_names)) {
        return true;
    }
    for (auto const& nested : statement.nested_statements) {
        if (statement_contains_owner_read(nested, owner_names)) {
            return true;
        }
    }
    for (auto const& alternate : statement.alternate_statements) {
        if (statement_contains_owner_read(alternate, owner_names)) {
            return true;
        }
    }
    for (auto const& switch_case : statement.switch_cases) {
        for (auto const& case_statement : switch_case.statements) {
            if (case_statement != nullptr && statement_contains_owner_read(*case_statement, owner_names)) {
                return true;
            }
        }
    }
    return false;
}

auto statements_contain_owner_read(
    std::vector<syntax::StatementSyntax> const& statements,
    std::vector<std::string> const& owner_names
) -> bool {
    if (owner_names.empty()) {
        return false;
    }
    return std::any_of(
        statements.begin(),
        statements.end(),
        [&owner_names](syntax::StatementSyntax const& statement) {
            return statement_contains_owner_read(statement, owner_names);
        }
    );
}

auto forwarded_owner_parameter_names(
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name
) -> std::vector<std::string> {
    auto names = std::vector<std::string> {};
    if (function.parameters.size() != signature.parameter_source_type_names.size()) {
        return names;
    }
    for (auto index = std::size_t {0}; index < function.parameters.size(); ++index) {
        if (signature.parameter_source_type_names[index] == source_type_name) {
            names.push_back(function.parameters[index].name);
        }
    }
    return names;
}

auto statements_contain_assignment(
    std::vector<syntax::StatementSyntax> const& statements
) -> bool {
    return std::any_of(
        statements.begin(),
        statements.end(),
        [](syntax::StatementSyntax const& statement) {
            return statement_contains_assignment(statement);
        }
    );
}

auto statement_pointers_contain_assignment(
    std::vector<std::unique_ptr<syntax::StatementSyntax>> const& statements
) -> bool {
    return std::any_of(
        statements.begin(),
        statements.end(),
        [](std::unique_ptr<syntax::StatementSyntax> const& statement) {
            return statement != nullptr && statement_contains_assignment(*statement);
        }
    );
}

auto statement_result_candidate_count(
    syntax::StatementSyntax const& statement
) -> std::size_t {
    if (statement.kind == syntax::StatementKind::expression_statement ||
        statement.kind == syntax::StatementKind::return_statement) {
        return 1;
    }
    return 0;
}

auto statements_result_candidate_count(
    std::vector<syntax::StatementSyntax> const& statements
) -> std::size_t {
    auto count = std::size_t {0};
    for (auto const& statement : statements) {
        count += statement_result_candidate_count(statement);
    }
    return count;
}

auto statement_pointers_result_candidate_count(
    std::vector<std::unique_ptr<syntax::StatementSyntax>> const& statements
) -> std::size_t {
    auto count = std::size_t {0};
    for (auto const& statement : statements) {
        if (statement != nullptr) {
            count += statement_result_candidate_count(*statement);
        }
    }
    return count;
}

auto local_alias_parameter_index_for_block(
    std::vector<syntax::StatementSyntax> const& statements,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name
) -> std::optional<std::size_t> {
    if (statements.size() < 2) {
        return std::nullopt;
    }

    auto alias_index = local_alias_parameter_index_for_pair(
        statements.front(),
        statements.back(),
        function,
        signature,
        source_type_name
    );
    if (!alias_index.has_value()) {
        return std::nullopt;
    }

    auto const& alias_name = statements.front().name;
    auto const& owner_name = statements.front().expression.text;
    for (auto index = std::size_t {1}; index + 1 < statements.size(); ++index) {
        if (!harmless_alias_forwarding_statement(statements[index], alias_name, owner_name)) {
            return std::nullopt;
        }
    }

    return alias_index;
}

auto direct_parameter_indexes_for_statement(
    syntax::StatementSyntax const& statement,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name
) -> std::optional<std::vector<std::size_t>> {
    if ((statement.kind != syntax::StatementKind::expression_statement &&
        statement.kind != syntax::StatementKind::return_statement) ||
        statement.expression.kind != syntax::ExpressionKind::name) {
        return std::nullopt;
    }

    auto parameter_index = parameter_index_named(
        function,
        signature,
        statement.expression.text,
        source_type_name
    );
    if (!parameter_index.has_value()) {
        return std::nullopt;
    }

    auto result = std::vector<std::size_t> {};
    result.push_back(*parameter_index);
    return result;
}

auto direct_forwarding_parameter_indexes_for_block(
    std::vector<syntax::StatementSyntax> const& statements,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name
) -> std::optional<std::vector<std::size_t>> {
    if (statements.size() < 2) {
        return std::nullopt;
    }

    auto parameter_indexes = direct_parameter_indexes_for_statement(
        statements.back(),
        function,
        signature,
        source_type_name
    );
    if (!parameter_indexes.has_value()) {
        return std::nullopt;
    }

    auto const& owner_name = statements.back().expression.text;
    for (auto index = std::size_t {0}; index + 1 < statements.size(); ++index) {
        if (!harmless_alias_forwarding_statement(statements[index], std::string_view {}, owner_name)) {
            return std::nullopt;
        }
    }

    return parameter_indexes;
}

auto local_alias_parameter_index_for_pointer_block(
    std::vector<std::unique_ptr<syntax::StatementSyntax>> const& statements,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name
) -> std::optional<std::size_t> {
    if (statements.size() < 2 || statements.front() == nullptr || statements.back() == nullptr) {
        return std::nullopt;
    }

    auto alias_index = local_alias_parameter_index_for_pair(
        *statements.front(),
        *statements.back(),
        function,
        signature,
        source_type_name
    );
    if (!alias_index.has_value()) {
        return std::nullopt;
    }

    auto const& alias_name = statements.front()->name;
    auto const& owner_name = statements.front()->expression.text;
    for (auto index = std::size_t {1}; index + 1 < statements.size(); ++index) {
        if (statements[index] == nullptr ||
            !harmless_alias_forwarding_statement(*statements[index], alias_name, owner_name)) {
            return std::nullopt;
        }
    }

    return alias_index;
}

auto direct_forwarding_parameter_indexes_for_pointer_block(
    std::vector<std::unique_ptr<syntax::StatementSyntax>> const& statements,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name
) -> std::optional<std::vector<std::size_t>> {
    if (statements.size() < 2 || statements.back() == nullptr) {
        return std::nullopt;
    }

    auto parameter_indexes = direct_parameter_indexes_for_statement(
        *statements.back(),
        function,
        signature,
        source_type_name
    );
    if (!parameter_indexes.has_value()) {
        return std::nullopt;
    }

    auto const& owner_name = statements.back()->expression.text;
    for (auto index = std::size_t {0}; index + 1 < statements.size(); ++index) {
        if (statements[index] == nullptr ||
            !harmless_alias_forwarding_statement(*statements[index], std::string_view {}, owner_name)) {
            return std::nullopt;
        }
    }

    return parameter_indexes;
}

auto forwarded_dynamic_array_parameter_indexes_for_function(
    syntax::FunctionSyntax const& source_function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t remaining_depth = 16,
    bool* depth_exhausted = nullptr,
    bool* alias_reassigned = nullptr,
    bool* owner_read = nullptr,
    bool* multiple_result_statements = nullptr,
    bool* argument_shape = nullptr,
    bool* callee_shape = nullptr
) -> std::optional<std::vector<std::size_t>>;

auto forwarded_dynamic_array_parameter_indexes(
    std::string_view function_name,
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t remaining_depth = 16,
    bool* depth_exhausted = nullptr,
    bool* alias_reassigned = nullptr,
    bool* owner_read = nullptr,
    bool* multiple_result_statements = nullptr,
    bool* argument_shape = nullptr,
    bool* callee_shape = nullptr
) -> std::optional<std::vector<std::size_t>>;

auto single_forwarded_dynamic_array_parameter_index(std::size_t index) -> std::vector<std::size_t> {
    auto indexes = std::vector<std::size_t> {};
    indexes.push_back(index);
    return indexes;
}

auto forwarded_dynamic_array_parameter_indexes_for_statement(
    syntax::StatementSyntax const& statement,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t remaining_depth,
    bool* depth_exhausted,
    bool* alias_reassigned,
    bool* owner_read,
    bool* multiple_result_statements,
    bool* argument_shape,
    bool* callee_shape
) -> std::optional<std::vector<std::size_t>>;

auto forwarded_dynamic_array_parameter_indexes_for_expression(
    syntax::ExpressionSyntax const& expression,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t remaining_depth,
    bool* depth_exhausted,
    bool* alias_reassigned,
    bool* owner_read,
    bool* multiple_result_statements,
    bool* argument_shape,
    bool* callee_shape
) -> std::optional<std::vector<std::size_t>>;

auto deterministic_multi_result_parameter_indexes_for_block(
    std::vector<syntax::StatementSyntax> const& statements,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t remaining_depth,
    bool* depth_exhausted,
    bool* alias_reassigned,
    bool* owner_read,
    bool* multiple_result_statements,
    bool* argument_shape,
    bool* callee_shape
) -> std::optional<std::vector<std::size_t>>;

auto deterministic_multi_result_parameter_indexes_for_pointer_block(
    std::vector<std::unique_ptr<syntax::StatementSyntax>> const& statements,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t remaining_depth,
    bool* depth_exhausted,
    bool* alias_reassigned,
    bool* owner_read,
    bool* multiple_result_statements,
    bool* argument_shape,
    bool* callee_shape
) -> std::optional<std::vector<std::size_t>>;

auto local_forwarding_alias_parameter_index(
    syntax::StatementSyntax const& statement,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name
) -> std::optional<std::size_t> {
    if ((statement.kind != syntax::StatementKind::let_binding &&
        statement.kind != syntax::StatementKind::var_binding) ||
        statement.name.empty() ||
        statement.expression.kind != syntax::ExpressionKind::name ||
        render_source_type_name(statement.annotated_type) != source_type_name) {
        return std::nullopt;
    }

    return parameter_index_named(
        function,
        signature,
        statement.expression.text,
        source_type_name
    );
}

auto resolve_alias_aware_forwarded_name(
    std::string_view name,
    std::string_view alias_name,
    std::optional<std::size_t> alias_parameter_index,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name
) -> std::optional<std::size_t> {
    if (!alias_name.empty() && name == alias_name && alias_parameter_index.has_value()) {
        return alias_parameter_index;
    }
    return parameter_index_named(function, signature, name, source_type_name);
}

auto alias_aware_forwarded_dynamic_array_parameter_indexes_for_expression(
    syntax::ExpressionSyntax const& expression,
    std::string_view alias_name,
    std::optional<std::size_t> alias_parameter_index,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t remaining_depth,
    bool* depth_exhausted,
    bool* alias_reassigned,
    bool* owner_read,
    bool* multiple_result_statements,
    bool* argument_shape,
    bool* callee_shape
) -> std::optional<std::vector<std::size_t>> {
    if (expression.kind == syntax::ExpressionKind::name) {
        auto parameter_index = resolve_alias_aware_forwarded_name(
            expression.text,
            alias_name,
            alias_parameter_index,
            function,
            signature,
            source_type_name
        );
        if (parameter_index.has_value()) {
            return single_forwarded_dynamic_array_parameter_index(*parameter_index);
        }
        return std::nullopt;
    }

    if (expression.kind == syntax::ExpressionKind::ternary &&
        expression.right != nullptr && expression.alternate != nullptr) {
        auto then_indexes = alias_aware_forwarded_dynamic_array_parameter_indexes_for_expression(
            *expression.right,
            alias_name,
            alias_parameter_index,
            function,
            signature,
            source_type_name,
            context,
            remaining_depth,
            depth_exhausted,
            alias_reassigned,
            owner_read,
            multiple_result_statements,
            argument_shape,
            callee_shape
        );
        auto else_indexes = alias_aware_forwarded_dynamic_array_parameter_indexes_for_expression(
            *expression.alternate,
            alias_name,
            alias_parameter_index,
            function,
            signature,
            source_type_name,
            context,
            remaining_depth,
            depth_exhausted,
            alias_reassigned,
            owner_read,
            multiple_result_statements,
            argument_shape,
            callee_shape
        );
        if (!then_indexes.has_value() || !else_indexes.has_value()) {
            return std::nullopt;
        }
        then_indexes->insert(then_indexes->end(), else_indexes->begin(), else_indexes->end());
        return then_indexes;
    }

    if (expression.kind != syntax::ExpressionKind::call ||
        expression.left == nullptr ||
        expression.left->kind != syntax::ExpressionKind::name) {
        if (callee_shape != nullptr && expression.kind == syntax::ExpressionKind::call) {
            *callee_shape = true;
        }
        return std::nullopt;
    }

    auto forwarded_argument_indexes = forwarded_dynamic_array_parameter_indexes(
        expression.left->text,
        source_type_name,
        context,
        remaining_depth - 1,
        depth_exhausted,
        alias_reassigned,
        owner_read,
        multiple_result_statements,
        argument_shape,
        callee_shape
    );
    if (!forwarded_argument_indexes.has_value() || forwarded_argument_indexes->empty()) {
        return std::nullopt;
    }

    auto result = std::vector<std::size_t> {};
    result.reserve(forwarded_argument_indexes->size());
    for (auto forwarded_argument_index : *forwarded_argument_indexes) {
        if (forwarded_argument_index >= expression.arguments.size()) {
            if (argument_shape != nullptr) {
                *argument_shape = true;
            }
            return std::nullopt;
        }

        auto const& argument = expression.arguments[forwarded_argument_index];
        if (argument.kind == syntax::ExpressionKind::ternary) {
            auto argument_indexes =
                alias_aware_forwarded_dynamic_array_parameter_indexes_for_expression(
                    argument,
                    alias_name,
                    alias_parameter_index,
                    function,
                    signature,
                    source_type_name,
                    context,
                    remaining_depth,
                    depth_exhausted,
                    alias_reassigned,
                    owner_read,
                    multiple_result_statements,
                    argument_shape,
                    callee_shape
                );
            if (!argument_indexes.has_value() || argument_indexes->empty()) {
                if (argument_shape != nullptr) {
                    *argument_shape = true;
                }
                return std::nullopt;
            }
            result.insert(result.end(), argument_indexes->begin(), argument_indexes->end());
            continue;
        }
        if (argument.kind != syntax::ExpressionKind::name) {
            if (argument_shape != nullptr) {
                *argument_shape = true;
            }
            return std::nullopt;
        }

        auto caller_parameter_index = resolve_alias_aware_forwarded_name(
            argument.text,
            alias_name,
            alias_parameter_index,
            function,
            signature,
            source_type_name
        );
        if (!caller_parameter_index.has_value()) {
            if (argument_shape != nullptr) {
                *argument_shape = true;
            }
            return std::nullopt;
        }
        result.push_back(*caller_parameter_index);
    }

    return result;
}

auto forwarded_dynamic_array_parameter_indexes_for_statement_block(
    std::vector<syntax::StatementSyntax> const& statements,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t remaining_depth,
    bool* depth_exhausted = nullptr,
    bool* alias_reassigned = nullptr,
    bool* owner_read = nullptr,
    bool* multiple_result_statements = nullptr,
    bool* argument_shape = nullptr,
    bool* callee_shape = nullptr
) -> std::optional<std::vector<std::size_t>> {
    if (statements.empty()) {
        return std::nullopt;
    }
    if (statements.size() >= 2) {
        auto alias_index = local_alias_parameter_index_for_block(
            statements,
            function,
            signature,
            source_type_name
        );
        if (alias_index.has_value()) {
            return single_forwarded_dynamic_array_parameter_index(*alias_index);
        }
        auto direct_indexes = direct_forwarding_parameter_indexes_for_block(
            statements,
            function,
            signature,
            source_type_name
        );
        if (direct_indexes.has_value()) {
            return direct_indexes;
        }
    }
    if (statements.size() != 1) {
        auto deterministic_indexes = deterministic_multi_result_parameter_indexes_for_block(
            statements,
            function,
            signature,
            source_type_name,
            context,
            remaining_depth,
            depth_exhausted,
            alias_reassigned,
            owner_read,
            multiple_result_statements,
            argument_shape,
            callee_shape
        );
        if (deterministic_indexes.has_value()) {
            return deterministic_indexes;
        }
        if (alias_reassigned != nullptr && statements_contain_assignment(statements)) {
            *alias_reassigned = true;
        }
        if (multiple_result_statements != nullptr && statements_result_candidate_count(statements) > 1) {
            *multiple_result_statements = true;
        }
        return std::nullopt;
    }
    return forwarded_dynamic_array_parameter_indexes_for_statement(
        statements.back(),
        function,
        signature,
        source_type_name,
        context,
        remaining_depth,
        depth_exhausted,
        alias_reassigned,
        owner_read,
        multiple_result_statements,
        argument_shape,
        callee_shape
    );
}

auto forwarded_dynamic_array_parameter_indexes_for_statement_pointer_block(
    std::vector<std::unique_ptr<syntax::StatementSyntax>> const& statements,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t remaining_depth,
    bool* depth_exhausted = nullptr,
    bool* alias_reassigned = nullptr,
    bool* owner_read = nullptr,
    bool* multiple_result_statements = nullptr,
    bool* argument_shape = nullptr,
    bool* callee_shape = nullptr
) -> std::optional<std::vector<std::size_t>> {
    if (statements.empty()) {
        return std::nullopt;
    }
    if (statements.size() >= 2) {
        auto alias_index = local_alias_parameter_index_for_pointer_block(
            statements,
            function,
            signature,
            source_type_name
        );
        if (alias_index.has_value()) {
            return single_forwarded_dynamic_array_parameter_index(*alias_index);
        }
        auto direct_indexes = direct_forwarding_parameter_indexes_for_pointer_block(
            statements,
            function,
            signature,
            source_type_name
        );
        if (direct_indexes.has_value()) {
            return direct_indexes;
        }
    }
    if (statements.size() != 1 || statements.back() == nullptr) {
        auto deterministic_indexes = deterministic_multi_result_parameter_indexes_for_pointer_block(
            statements,
            function,
            signature,
            source_type_name,
            context,
            remaining_depth,
            depth_exhausted,
            alias_reassigned,
            owner_read,
            multiple_result_statements,
            argument_shape,
            callee_shape
        );
        if (deterministic_indexes.has_value()) {
            return deterministic_indexes;
        }
        if (alias_reassigned != nullptr && statement_pointers_contain_assignment(statements)) {
            *alias_reassigned = true;
        }
        if (multiple_result_statements != nullptr && statement_pointers_result_candidate_count(statements) > 1) {
            *multiple_result_statements = true;
        }
        return std::nullopt;
    }
    return forwarded_dynamic_array_parameter_indexes_for_statement(
        *statements.back(),
        function,
        signature,
        source_type_name,
        context,
        remaining_depth,
        depth_exhausted,
        alias_reassigned,
        owner_read,
        multiple_result_statements,
        argument_shape,
        callee_shape
    );
}

auto forwarded_dynamic_array_parameter_indexes_for_expression(
    syntax::ExpressionSyntax const& expression,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t remaining_depth,
    bool* depth_exhausted,
    bool* alias_reassigned,
    bool* owner_read,
    bool* multiple_result_statements,
    bool* argument_shape,
    bool* callee_shape
) -> std::optional<std::vector<std::size_t>> {
    return alias_aware_forwarded_dynamic_array_parameter_indexes_for_expression(
        expression,
        std::string_view {},
        std::nullopt,
        function,
        signature,
        source_type_name,
        context,
        remaining_depth,
        depth_exhausted,
        alias_reassigned,
        owner_read,
        multiple_result_statements,
        argument_shape,
        callee_shape
    );
}

auto append_forwarded_dynamic_array_parameter_indexes(
    std::vector<std::size_t>& target,
    std::vector<std::size_t> const& source
) -> void {
    target.insert(target.end(), source.begin(), source.end());
}

auto append_deterministic_multi_result_statement_indexes(
    std::vector<std::size_t>& target,
    syntax::StatementSyntax const& statement,
    std::string_view alias_name,
    std::optional<std::size_t> alias_parameter_index,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t remaining_depth,
    bool* depth_exhausted,
    bool* alias_reassigned,
    bool* owner_read,
    bool* multiple_result_statements,
    bool* argument_shape,
    bool* callee_shape
) -> bool {
    if (statement.kind != syntax::StatementKind::expression_statement &&
        statement.kind != syntax::StatementKind::return_statement) {
        return false;
    }

    auto indexes = alias_aware_forwarded_dynamic_array_parameter_indexes_for_expression(
        statement.expression,
        alias_name,
        alias_parameter_index,
        function,
        signature,
        source_type_name,
        context,
        remaining_depth,
        depth_exhausted,
        alias_reassigned,
        owner_read,
        multiple_result_statements,
        argument_shape,
        callee_shape
    );
    if (!indexes.has_value() || indexes->empty()) {
        return false;
    }
    append_forwarded_dynamic_array_parameter_indexes(target, *indexes);
    return true;
}

auto deterministic_multi_result_parameter_indexes_for_block(
    std::vector<syntax::StatementSyntax> const& statements,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t remaining_depth,
    bool* depth_exhausted,
    bool* alias_reassigned,
    bool* owner_read,
    bool* multiple_result_statements,
    bool* argument_shape,
    bool* callee_shape
) -> std::optional<std::vector<std::size_t>> {
    if (statements_result_candidate_count(statements) <= 1) {
        return std::nullopt;
    }

    auto alias_name = std::string_view {};
    auto owner_name = std::string_view {};
    auto alias_parameter_index = std::optional<std::size_t> {};
    if (!statements.empty()) {
        alias_parameter_index = local_forwarding_alias_parameter_index(
            statements.front(),
            function,
            signature,
            source_type_name
        );
        if (alias_parameter_index.has_value()) {
            alias_name = statements.front().name;
            owner_name = statements.front().expression.text;
        }
    }

    auto result = std::vector<std::size_t> {};
    for (auto index = std::size_t {0}; index < statements.size(); ++index) {
        auto const& statement = statements[index];
        if (statement.kind == syntax::StatementKind::expression_statement ||
            statement.kind == syntax::StatementKind::return_statement) {
            if (!append_deterministic_multi_result_statement_indexes(
                result,
                statement,
                alias_name,
                alias_parameter_index,
                function,
                signature,
                source_type_name,
                context,
                remaining_depth,
                depth_exhausted,
                alias_reassigned,
                owner_read,
                multiple_result_statements,
                argument_shape,
                callee_shape
            )) {
                return std::nullopt;
            }
            continue;
        }
        if (alias_parameter_index.has_value() && index == 0) {
            continue;
        }
        if (!harmless_alias_forwarding_statement(statement, alias_name, owner_name)) {
            return std::nullopt;
        }
    }

    if (result.empty()) {
        return std::nullopt;
    }
    return result;
}

auto deterministic_multi_result_parameter_indexes_for_pointer_block(
    std::vector<std::unique_ptr<syntax::StatementSyntax>> const& statements,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t remaining_depth,
    bool* depth_exhausted,
    bool* alias_reassigned,
    bool* owner_read,
    bool* multiple_result_statements,
    bool* argument_shape,
    bool* callee_shape
) -> std::optional<std::vector<std::size_t>> {
    if (statement_pointers_result_candidate_count(statements) <= 1) {
        return std::nullopt;
    }

    auto alias_name = std::string_view {};
    auto owner_name = std::string_view {};
    auto alias_parameter_index = std::optional<std::size_t> {};
    if (!statements.empty() && statements.front() != nullptr) {
        alias_parameter_index = local_forwarding_alias_parameter_index(
            *statements.front(),
            function,
            signature,
            source_type_name
        );
        if (alias_parameter_index.has_value()) {
            alias_name = statements.front()->name;
            owner_name = statements.front()->expression.text;
        }
    }

    auto result = std::vector<std::size_t> {};
    for (auto index = std::size_t {0}; index < statements.size(); ++index) {
        if (statements[index] == nullptr) {
            return std::nullopt;
        }
        auto const& statement = *statements[index];
        if (statement.kind == syntax::StatementKind::expression_statement ||
            statement.kind == syntax::StatementKind::return_statement) {
            if (!append_deterministic_multi_result_statement_indexes(
                result,
                statement,
                alias_name,
                alias_parameter_index,
                function,
                signature,
                source_type_name,
                context,
                remaining_depth,
                depth_exhausted,
                alias_reassigned,
                owner_read,
                multiple_result_statements,
                argument_shape,
                callee_shape
            )) {
                return std::nullopt;
            }
            continue;
        }
        if (alias_parameter_index.has_value() && index == 0) {
            continue;
        }
        if (!harmless_alias_forwarding_statement(statement, alias_name, owner_name)) {
            return std::nullopt;
        }
    }

    if (result.empty()) {
        return std::nullopt;
    }
    return result;
}

auto forwarded_dynamic_array_parameter_indexes_for_statement(
    syntax::StatementSyntax const& statement,
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t remaining_depth,
    bool* depth_exhausted,
    bool* alias_reassigned,
    bool* owner_read,
    bool* multiple_result_statements,
    bool* argument_shape,
    bool* callee_shape
) -> std::optional<std::vector<std::size_t>> {
    if (statement.kind == syntax::StatementKind::expression_statement ||
        statement.kind == syntax::StatementKind::return_statement) {
        return forwarded_dynamic_array_parameter_indexes_for_expression(
            statement.expression,
            function,
            signature,
            source_type_name,
            context,
            remaining_depth,
            depth_exhausted,
            alias_reassigned,
            owner_read,
            multiple_result_statements,
            argument_shape,
            callee_shape
        );
    }

    if (statement.kind == syntax::StatementKind::if_statement) {
        auto then_indexes = forwarded_dynamic_array_parameter_indexes_for_statement_block(
            statement.nested_statements,
            function,
            signature,
            source_type_name,
            context,
            remaining_depth,
            depth_exhausted,
            alias_reassigned,
            owner_read,
            multiple_result_statements,
            argument_shape,
            callee_shape
        );
        auto else_indexes = forwarded_dynamic_array_parameter_indexes_for_statement_block(
            statement.alternate_statements,
            function,
            signature,
            source_type_name,
            context,
            remaining_depth,
            depth_exhausted,
            alias_reassigned,
            owner_read,
            multiple_result_statements,
            argument_shape,
            callee_shape
        );
        if (!then_indexes.has_value() || !else_indexes.has_value()) {
            return std::nullopt;
        }
        auto result = std::vector<std::size_t> {};
        result.reserve(then_indexes->size() + else_indexes->size());
        append_forwarded_dynamic_array_parameter_indexes(result, *then_indexes);
        append_forwarded_dynamic_array_parameter_indexes(result, *else_indexes);
        return result;
    }

    if (statement.kind == syntax::StatementKind::switch_statement) {
        auto result = std::vector<std::size_t> {};
        for (auto const& switch_case : statement.switch_cases) {
            auto case_indexes = forwarded_dynamic_array_parameter_indexes_for_statement_pointer_block(
                switch_case.statements,
                function,
                signature,
                source_type_name,
                context,
                remaining_depth,
                depth_exhausted,
                alias_reassigned,
                owner_read,
                multiple_result_statements,
                argument_shape,
                callee_shape
            );
            if (!case_indexes.has_value()) {
                return std::nullopt;
            }
            append_forwarded_dynamic_array_parameter_indexes(result, *case_indexes);
        }
        return result;
    }

    return std::nullopt;
}

auto forwarded_dynamic_array_parameter_indexes_for_function(
    syntax::FunctionSyntax const& source_function,
    LoweredFunctionSignature const& signature,
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t remaining_depth,
    bool* depth_exhausted,
    bool* alias_reassigned,
    bool* owner_read,
    bool* multiple_result_statements,
    bool* argument_shape,
    bool* callee_shape
) -> std::optional<std::vector<std::size_t>> {
    if (remaining_depth == 0) {
        if (depth_exhausted != nullptr) {
            *depth_exhausted = true;
        }
        return std::nullopt;
    }

    if (signature.source_return_type_name != source_type_name) {
        if (callee_shape != nullptr) {
            *callee_shape = true;
        }
        return std::nullopt;
    }

    auto const* statement = final_value_statement_for(source_function);
    if (statement == nullptr) {
        return std::nullopt;
    }

    auto result = forwarded_dynamic_array_parameter_indexes_for_statement_block(
        source_function.body_statements,
        source_function,
        signature,
        source_type_name,
        context,
        remaining_depth,
        depth_exhausted,
        alias_reassigned,
        owner_read,
        multiple_result_statements,
        argument_shape,
        callee_shape
    );
    if (!result.has_value() && owner_read != nullptr) {
        auto owner_names = forwarded_owner_parameter_names(
            source_function,
            signature,
            source_type_name
        );
        if (statements_contain_owner_read(source_function.body_statements, owner_names)) {
            *owner_read = true;
        }
    }
    return result;
}

auto forwarded_dynamic_array_parameter_indexes(
    std::string_view function_name,
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t remaining_depth,
    bool* depth_exhausted,
    bool* alias_reassigned,
    bool* owner_read,
    bool* multiple_result_statements,
    bool* argument_shape,
    bool* callee_shape
) -> std::optional<std::vector<std::size_t>> {
    auto signature = context.functions.find(std::string {function_name});
    auto source_function = context.source_functions.find(std::string {function_name});
    if (signature == context.functions.end() || source_function == context.source_functions.end()) {
        if (callee_shape != nullptr) {
            *callee_shape = true;
        }
        return std::nullopt;
    }
    return forwarded_dynamic_array_parameter_indexes_for_function(
        *source_function->second,
        signature->second,
        source_type_name,
        context,
        remaining_depth,
        depth_exhausted,
        alias_reassigned,
        owner_read,
        multiple_result_statements,
        argument_shape,
        callee_shape
    );
}

auto collect_computed_dynamic_array_leaf_descriptors(
    syntax::ExpressionSyntax const& expression,
    std::string_view source_type_name,
    LoweringContext const& context,
    FunctionLoweringState const& state,
    std::vector<DynamicArrayIterableDescriptorPlan>& descriptors,
    ComputedDynamicArrayIterableUnsupportedReason& unsupported_reason
) -> bool;

auto collect_direct_call_projected_forwarded_dynamic_array_descriptors(
    syntax::ExpressionSyntax const& expression,
    std::string_view source_type_name,
    LoweringContext const& context,
    FunctionLoweringState const& state,
    std::vector<DynamicArrayIterableDescriptorPlan>& descriptors
) -> bool {
    if (expression.kind != syntax::ExpressionKind::call ||
        expression.left == nullptr ||
        expression.left->kind != syntax::ExpressionKind::name) {
        return false;
    }

    auto source_function = context.source_functions.find(expression.left->text);
    auto source_signature = context.functions.find(expression.left->text);
    auto const* final_statement = source_function == context.source_functions.end()
        ? nullptr
        : final_value_statement_for(*source_function->second);
    auto const* final_expression = final_statement == nullptr ? nullptr : &final_statement->expression;
    if (source_function == context.source_functions.end() ||
        source_signature == context.functions.end() ||
        source_signature->second.source_return_type_name != source_type_name ||
        final_expression == nullptr ||
        final_expression->kind != syntax::ExpressionKind::call ||
        final_expression->left == nullptr ||
        final_expression->left->kind != syntax::ExpressionKind::name) {
        return false;
    }

    auto inner_depth_exhausted = false;
    auto inner_alias_reassigned = false;
    auto inner_owner_read = false;
    auto inner_multiple_result_statements = false;
    auto inner_argument_shape = false;
    auto inner_callee_shape = false;
    auto inner_forwarded_indexes = forwarded_dynamic_array_parameter_indexes(
        final_expression->left->text,
        source_type_name,
        context,
        16,
        &inner_depth_exhausted,
        &inner_alias_reassigned,
        &inner_owner_read,
        &inner_multiple_result_statements,
        &inner_argument_shape,
        &inner_callee_shape
    );
    if (!inner_forwarded_indexes.has_value() || inner_forwarded_indexes->empty()) {
        return false;
    }

    auto projected_descriptors = std::vector<DynamicArrayIterableDescriptorPlan> {};
    for (auto inner_forwarded_index : *inner_forwarded_indexes) {
        if (inner_forwarded_index >= final_expression->arguments.size()) {
            return false;
        }
        auto const& projected_argument = final_expression->arguments[inner_forwarded_index];
        auto root_name = aggregate_projection_root_name(projected_argument);
        if (!root_name.has_value()) {
            return false;
        }
        auto helper_parameter_index = function_parameter_index_named(
            *source_function->second,
            *root_name
        );
        if (!helper_parameter_index.has_value() ||
            *helper_parameter_index >= expression.arguments.size()) {
            return false;
        }
        auto substituted_argument = projected_argument_for_aggregate_chain(
            projected_argument,
            clone_expression(expression.arguments[*helper_parameter_index])
        );
        auto projected_unsupported_reason = ComputedDynamicArrayIterableUnsupportedReason::none;
        if (!collect_computed_dynamic_array_leaf_descriptors(
                substituted_argument,
                source_type_name,
                context,
                state,
                projected_descriptors,
                projected_unsupported_reason
            )) {
            return false;
        }
    }

    descriptors.insert(
        descriptors.end(),
        std::make_move_iterator(projected_descriptors.begin()),
        std::make_move_iterator(projected_descriptors.end())
    );
    return true;
}

auto collect_computed_dynamic_array_leaf_descriptors(
    syntax::ExpressionSyntax const& expression,
    std::string_view source_type_name,
    LoweringContext const& context,
    FunctionLoweringState const& state,
    std::vector<DynamicArrayIterableDescriptorPlan>& descriptors,
    ComputedDynamicArrayIterableUnsupportedReason& unsupported_reason
) -> bool {
    if (unsupported_reason == ComputedDynamicArrayIterableUnsupportedReason::none &&
        contains_runtime_indexed_projection(expression)) {
        unsupported_reason = ComputedDynamicArrayIterableUnsupportedReason::runtime_aggregate_index;
    }

    if (named_or_static_indexed_dynamic_array_leaf(expression)) {
        return push_computed_dynamic_array_leaf_descriptor(
            expression,
            source_type_name,
            context,
            state,
            descriptors
        );
    }

    if (contains_runtime_indexed_projection(expression) &&
        push_returned_aggregate_computed_dynamic_array_leaf_descriptor(
            expression,
            source_type_name,
            context,
            descriptors
        )) {
        return true;
    }

    if (expression.kind == syntax::ExpressionKind::call &&
        expression.left != nullptr &&
        expression.left->kind == syntax::ExpressionKind::name) {
        auto depth_exhausted = false;
        auto alias_reassigned = false;
        auto owner_read = false;
        auto multiple_result_statements = false;
        auto argument_shape = false;
        auto callee_shape = false;
        auto forwarded_indexes = forwarded_dynamic_array_parameter_indexes(
            expression.left->text,
            source_type_name,
            context,
            16,
            &depth_exhausted,
            &alias_reassigned,
            &owner_read,
            &multiple_result_statements,
            &argument_shape,
            &callee_shape
        );
        if (!forwarded_indexes.has_value() || forwarded_indexes->empty()) {
            if (argument_shape && collect_direct_call_projected_forwarded_dynamic_array_descriptors(
                    expression,
                    source_type_name,
                    context,
                    state,
                    descriptors
                )) {
                return true;
            }
            apply_forwarded_owner_resolution_failure_reason(
                unsupported_reason,
                depth_exhausted,
                alias_reassigned,
                multiple_result_statements,
                argument_shape,
                callee_shape,
                owner_read
            );
            return false;
        }
        for (auto forwarded_index : *forwarded_indexes) {
            if (forwarded_index >= expression.arguments.size() ||
                !collect_computed_dynamic_array_leaf_descriptors(
                    expression.arguments[forwarded_index],
                    source_type_name,
                    context,
                    state,
                    descriptors,
                    unsupported_reason
                )) {
                return false;
            }
        }
        return true;
    }

    if (expression.kind == syntax::ExpressionKind::call &&
        expression.left != nullptr &&
        expression.left->kind == syntax::ExpressionKind::member_access &&
        expression.left->left != nullptr) {
        auto receiver_type = source_type_name_for_expression(*expression.left->left, context, state);
        auto method = receiver_type.has_value()
            ? find_lowered_method_signature(context, *receiver_type, expression.left->text)
            : LoweredMethodLookup {};
        if (method.result != LoweredMethodLookupResult::found || method.method == nullptr ||
            method.method->source_method == nullptr) {
            return false;
        }

        auto depth_exhausted = false;
        auto alias_reassigned = false;
        auto owner_read = false;
        auto multiple_result_statements = false;
        auto argument_shape = false;
        auto callee_shape = false;
        auto forwarded_indexes = forwarded_dynamic_array_parameter_indexes_for_function(
            *method.method->source_method,
            method.method->signature,
            source_type_name,
            context,
            16,
            &depth_exhausted,
            &alias_reassigned,
            &owner_read,
            &multiple_result_statements,
            &argument_shape,
            &callee_shape
        );
        if (!forwarded_indexes.has_value() || forwarded_indexes->empty()) {
            apply_forwarded_owner_resolution_failure_reason(
                unsupported_reason,
                depth_exhausted,
                alias_reassigned,
                multiple_result_statements,
                argument_shape,
                callee_shape,
                owner_read
            );
            return false;
        }
        for (auto forwarded_index : *forwarded_indexes) {
            auto const* forwarded_expression = forwarded_index == 0
                ? expression.left->left.get()
                : forwarded_index <= expression.arguments.size()
                    ? &expression.arguments[forwarded_index - 1]
                    : nullptr;
            if (forwarded_expression == nullptr ||
                !collect_computed_dynamic_array_leaf_descriptors(
                    *forwarded_expression,
                    source_type_name,
                    context,
                    state,
                    descriptors,
                    unsupported_reason
                )) {
                return false;
            }
        }
        return true;
    }

    if (expression.kind == syntax::ExpressionKind::member_access ||
        expression.kind == syntax::ExpressionKind::index_access) {
        auto const* helper_call = projected_helper_call_base(expression);
        if (helper_call == nullptr) {
            return false;
        }
        auto depth_exhausted = false;
        auto alias_reassigned = false;
        auto owner_read = false;
        auto multiple_result_statements = false;
        auto argument_shape = false;
        auto callee_shape = false;
        auto forwarded_indexes = forwarded_dynamic_array_parameter_indexes(
            helper_call->left->text,
            source_type_name_for_expression(*helper_call, context, state).value_or(std::string {}),
            context,
            16,
            &depth_exhausted,
            &alias_reassigned,
            &owner_read,
            &multiple_result_statements,
            &argument_shape,
            &callee_shape
        );
        if (!forwarded_indexes.has_value() || forwarded_indexes->empty()) {
            apply_forwarded_owner_resolution_failure_reason(
                unsupported_reason,
                depth_exhausted,
                alias_reassigned,
                multiple_result_statements,
                argument_shape,
                callee_shape,
                owner_read
            );
            return false;
        }
        for (auto forwarded_index : *forwarded_indexes) {
            if (forwarded_index >= helper_call->arguments.size()) {
                return false;
            }
            auto projected_argument = projected_argument_for_aggregate_chain(
                expression,
                clone_expression(helper_call->arguments[forwarded_index])
            );
            if (!collect_computed_dynamic_array_leaf_descriptors(
                    projected_argument,
                    source_type_name,
                    context,
                    state,
                    descriptors,
                    unsupported_reason
                )) {
                return false;
            }
        }
        return true;
    }

    if (expression.kind != syntax::ExpressionKind::ternary ||
        expression.right == nullptr ||
        expression.alternate == nullptr) {
        return false;
    }

    return collect_computed_dynamic_array_leaf_descriptors(
        *expression.right,
        source_type_name,
        context,
        state,
        descriptors,
        unsupported_reason
    ) && collect_computed_dynamic_array_leaf_descriptors(
        *expression.alternate,
        source_type_name,
        context,
        state,
        descriptors,
        unsupported_reason
    );
}

auto computed_dynamic_array_single_owner_name(
    std::vector<DynamicArrayIterableDescriptorPlan> const& descriptors
) -> std::optional<std::string> {
    if (descriptors.empty() || descriptors.front().owner_name.empty()) {
        return std::nullopt;
    }

    auto const& owner_name = descriptors.front().owner_name;
    if (!std::all_of(
            descriptors.begin(),
            descriptors.end(),
            [&owner_name](DynamicArrayIterableDescriptorPlan const& descriptor) {
                return descriptor.owner_name == owner_name;
            }
        )) {
        return std::nullopt;
    }

    return owner_name;
}

}  // namespace

auto computed_dynamic_array_selected_owner_name(FunctionLoweringState const& state) -> std::string {
    return "computed_dynamic_array_selection" + state.computed_dynamic_array_for_unique_suffix;
}

auto split_top_level_generic_arguments(std::string_view text) -> std::vector<std::string> {
    auto arguments = std::vector<std::string> {};
    auto depth = std::size_t {0};
    auto start = std::size_t {0};
    for (auto index = std::size_t {0}; index < text.size(); ++index) {
        auto const character = text[index];
        if (character == '<') {
            ++depth;
            continue;
        }
        if (character == '>') {
            if (depth > 0) {
                --depth;
            }
            continue;
        }
        if (character == ',' && depth == 0) {
            auto argument = std::string {text.substr(start, index - start)};
            if (!argument.empty() && argument.front() == ' ') {
                argument.erase(argument.begin());
            }
            if (!argument.empty() && argument.back() == ' ') {
                argument.pop_back();
            }
            arguments.push_back(std::move(argument));
            start = index + 1;
        }
    }

    if (start < text.size()) {
        auto argument = std::string {text.substr(start)};
        if (!argument.empty() && argument.front() == ' ') {
            argument.erase(argument.begin());
        }
        if (!argument.empty() && argument.back() == ' ') {
            argument.pop_back();
        }
        arguments.push_back(std::move(argument));
    }
    return arguments;
}

auto parse_llvm_array_type(std::string_view type) -> std::optional<ParsedLlvmArrayType> {
    if (!type.starts_with("[") || !type.ends_with("]") || type.size() < 6) {
        return std::nullopt;
    }

    auto depth = std::size_t {0};
    auto separator = std::size_t {0};
    for (auto index = std::size_t {1}; index + 1 < type.size(); ++index) {
        auto const character = type[index];
        if (character == '[') {
            ++depth;
            continue;
        }
        if (character == ']') {
            if (depth > 0) {
                --depth;
            }
            continue;
        }
        if (depth == 0 && character == 'x' && index > 1 && index + 2 < type.size() &&
            type[index - 1] == ' ' && type[index + 1] == ' ') {
            separator = index;
            break;
        }
    }
    if (separator == 0) {
        return std::nullopt;
    }

    auto length_text = std::string {type.substr(1, separator - 2)};
    auto element_type = std::string {type.substr(separator + 2, type.size() - separator - 3)};
    if (length_text.empty() || element_type.empty()) {
        return std::nullopt;
    }

    auto length = std::size_t {0};
    for (auto character : length_text) {
        if (character < '0' || character > '9') {
            return std::nullopt;
        }
        length = (length * 10) + static_cast<std::size_t>(character - '0');
    }

    return ParsedLlvmArrayType {
        .element_type = std::move(element_type),
        .length = length,
    };
}

auto array_element_source_type_name(std::string_view type_name) -> std::optional<std::string> {
    constexpr auto prefix = std::string_view {"Array<"};
    if (!type_name.starts_with(prefix) || !type_name.ends_with(">") ||
        type_name.size() <= prefix.size() + 1) {
        return std::nullopt;
    }

    auto arguments = split_top_level_generic_arguments(
        type_name.substr(prefix.size(), type_name.size() - prefix.size() - 1)
    );
    if (arguments.size() != 2 || arguments[0].empty()) {
        return std::nullopt;
    }
    return arguments[0];
}

auto dynamic_array_element_source_type_name(std::string_view type_name) -> std::optional<std::string> {
    constexpr auto prefix = std::string_view {"DynamicArray<"};
    if (!type_name.starts_with(prefix) || !type_name.ends_with(">") ||
        type_name.size() <= prefix.size() + 1) {
        return std::nullopt;
    }

    auto arguments = split_top_level_generic_arguments(
        type_name.substr(prefix.size(), type_name.size() - prefix.size() - 1)
    );
    if (arguments.size() != 1 || arguments[0].empty()) {
        return std::nullopt;
    }
    return arguments[0];
}

auto view_source_type_parts(std::string_view type_name)
    -> std::optional<std::pair<DynamicSequenceKind, std::string>> {
    auto normalized = type_name;
    auto kind = DynamicSequenceKind::view;
    if (normalized.starts_with("shared.")) {
        normalized.remove_prefix(std::string_view {"shared."}.size());
        kind = DynamicSequenceKind::shared_view;
    } else if (normalized.starts_with("exclusive.")) {
        normalized.remove_prefix(std::string_view {"exclusive."}.size());
        kind = DynamicSequenceKind::exclusive_view;
    }

    constexpr auto prefix = std::string_view {"View<"};
    if (!normalized.starts_with(prefix) || !normalized.ends_with(">") ||
        normalized.size() <= prefix.size() + 1) {
        return std::nullopt;
    }

    auto arguments = split_top_level_generic_arguments(
        normalized.substr(prefix.size(), normalized.size() - prefix.size() - 1)
    );
    if (arguments.size() != 1 || arguments[0].empty()) {
        return std::nullopt;
    }
    return std::pair {kind, arguments[0]};
}

auto view_element_source_type_name(std::string_view type_name) -> std::optional<std::string> {
    auto parts = view_source_type_parts(type_name);
    if (!parts.has_value()) {
        return std::nullopt;
    }
    return parts->second;
}

auto dynamic_sequence_source_type(std::string_view type_name) -> std::optional<DynamicSequenceSourceType> {
    if (auto element_type = dynamic_array_element_source_type_name(type_name)) {
        return DynamicSequenceSourceType {
            .kind = DynamicSequenceKind::dynamic_array,
            .element_source_type_name = std::move(*element_type),
            .owns_storage = true,
            .permits_element_mutation = true,
        };
    }

    auto view_parts = view_source_type_parts(type_name);
    if (!view_parts.has_value()) {
        return std::nullopt;
    }

    return DynamicSequenceSourceType {
        .kind = view_parts->first,
        .element_source_type_name = std::move(view_parts->second),
        .owns_storage = false,
        .permits_element_mutation = view_parts->first == DynamicSequenceKind::exclusive_view,
    };
}

auto view_descriptor_llvm_type() -> std::string_view {
    return "{ ptr, i64 }";
}

auto dynamic_array_descriptor_llvm_type() -> std::string_view {
    return "{ ptr, i64, i64 }";
}

auto dynamic_array_lowering_invariants() -> DynamicArrayLoweringInvariants {
    return DynamicArrayLoweringInvariants {
        .descriptor_llvm_type = dynamic_array_descriptor_llvm_type(),
    };
}

auto returned_aggregate_computed_dynamic_array_owner_name(
    syntax::ExpressionSyntax const& expression
) -> std::optional<std::string> {
    return returned_aggregate_computed_dynamic_array_owner_name_impl(expression);
}

auto dynamic_array_iterable_cleanup_owner_proof_status(
    DynamicArrayDescriptorStorageStatus status
) -> DynamicArrayIterableCleanupOwnerProofStatus {
    switch (status) {
        case DynamicArrayDescriptorStorageStatus::predicted_owner_local:
            return DynamicArrayIterableCleanupOwnerProofStatus::predicted_owner_local;
        case DynamicArrayDescriptorStorageStatus::audit_parameter_descriptor:
            return DynamicArrayIterableCleanupOwnerProofStatus::audit_parameter_descriptor;
        case DynamicArrayDescriptorStorageStatus::audit_runtime_aggregate_descriptor:
            return DynamicArrayIterableCleanupOwnerProofStatus::audit_runtime_aggregate_descriptor;
        case DynamicArrayDescriptorStorageStatus::bound_parameter_descriptor:
            return DynamicArrayIterableCleanupOwnerProofStatus::proven_bound_parameter_descriptor;
        case DynamicArrayDescriptorStorageStatus::lowered_local_descriptor:
            return DynamicArrayIterableCleanupOwnerProofStatus::proven_lowered_local_descriptor;
    }
    return DynamicArrayIterableCleanupOwnerProofStatus::missing_cleanup_plan;
}

auto dynamic_array_iterable_cleanup_owner_proven(
    DynamicArrayIterableCleanupOwnerProofStatus status
) -> bool {
    return status == DynamicArrayIterableCleanupOwnerProofStatus::proven_bound_parameter_descriptor ||
        status == DynamicArrayIterableCleanupOwnerProofStatus::proven_lowered_local_descriptor;
}

auto attach_dynamic_array_iterable_cleanup_owner_proof(
    DynamicArrayIterableDescriptorPlan& plan,
    FunctionLoweringState const& state
) -> void {
    if (plan.owner_name.empty()) {
        plan.cleanup_owner_proof_status =
            DynamicArrayIterableCleanupOwnerProofStatus::missing_cleanup_plan;
        return;
    }

    for (auto const& cleanup_plan : state.dynamic_array_local_cleanup_plans) {
        if (cleanup_plan.owner_name != plan.owner_name ||
            cleanup_plan.source_type_name != plan.source_type_name) {
            continue;
        }
        if (!plan.descriptor_storage.empty() &&
            !cleanup_plan.descriptor_storage_name.empty() &&
            cleanup_plan.descriptor_storage_name != plan.descriptor_storage) {
            continue;
        }

        plan.cleanup_owner_proof_status =
            dynamic_array_iterable_cleanup_owner_proof_status(cleanup_plan.descriptor_storage_status);
        plan.cleanup_owner_proven =
            dynamic_array_iterable_cleanup_owner_proven(plan.cleanup_owner_proof_status);
        return;
    }
    for (auto const& cleanup_plan : state.dynamic_array_iterable_cleanup_owner_plans) {
        if (cleanup_plan.owner_name != plan.owner_name ||
            cleanup_plan.source_type_name != plan.source_type_name) {
            continue;
        }
        if (!plan.descriptor_storage.empty() &&
            !cleanup_plan.descriptor_storage_name.empty() &&
            cleanup_plan.descriptor_storage_name != plan.descriptor_storage) {
            continue;
        }

        plan.cleanup_owner_proof_status =
            dynamic_array_iterable_cleanup_owner_proof_status(cleanup_plan.descriptor_storage_status);
        plan.cleanup_owner_proven =
            dynamic_array_iterable_cleanup_owner_proven(plan.cleanup_owner_proof_status);
        return;
    }

    plan.cleanup_owner_proof_status =
        DynamicArrayIterableCleanupOwnerProofStatus::missing_cleanup_plan;
}

auto attach_runtime_indexed_aggregate_descriptor_storage(
    DynamicArrayIterableDescriptorPlan& plan,
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context
) -> bool {
    if (!contains_runtime_indexed_projection(expression)) {
        return false;
    }

    auto cleanup_plan = plan_dynamic_array_descriptor_cleanup(
        plan.owner_name,
        plan.source_type_name,
        context
    );
    if (!cleanup_plan.has_value()) {
        return false;
    }

    plan.kind = DynamicArrayIterableDescriptorPlanKind::named_descriptor_owner;
    plan.descriptor_storage = std::move(cleanup_plan->descriptor_storage_name);
    plan.can_lower_now = false;
    plan.cleanup_owner_proof_status =
        DynamicArrayIterableCleanupOwnerProofStatus::audit_runtime_aggregate_descriptor;
    plan.cleanup_owner_proven = false;
    return true;
}

auto plan_dynamic_array_iterable_descriptor(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> DynamicArrayIterableDescriptorPlan {
    auto plan = DynamicArrayIterableDescriptorPlan {};
    auto source_type_name = source_type_name_for_expression(expression, context, state);
    if (!source_type_name.has_value()) {
        return plan;
    }

    auto sequence = dynamic_sequence_source_type(*source_type_name);
    if (!sequence.has_value() || sequence->kind != DynamicSequenceKind::dynamic_array) {
        plan.source_type_name = std::move(*source_type_name);
        return plan;
    }

    plan.source_type_name = std::move(*source_type_name);
    plan.element_source_type_name = std::move(sequence->element_source_type_name);

    if (expression.kind != syntax::ExpressionKind::name) {
        if (auto owner_name = aggregate_member_path_owner_name(expression)) {
            plan.owner_name = std::move(*owner_name);
            if (auto const* cleanup_plan = matching_dynamic_array_cleanup_plan(
                    state,
                    plan.owner_name,
                    plan.source_type_name
                )) {
                plan.kind = DynamicArrayIterableDescriptorPlanKind::named_descriptor_owner;
                plan.descriptor_storage = cleanup_plan->descriptor_storage_name;
                plan.can_lower_now = !plan.descriptor_storage.empty();
                attach_dynamic_array_iterable_cleanup_owner_proof(plan, state);
                return plan;
            }

            plan.kind = DynamicArrayIterableDescriptorPlanKind::missing_named_descriptor_storage;
            if (attach_runtime_indexed_aggregate_descriptor_storage(plan, expression, context)) {
                return plan;
            }
            attach_dynamic_array_iterable_cleanup_owner_proof(plan, state);
            return plan;
        }
        plan.kind = DynamicArrayIterableDescriptorPlanKind::computed_owner_unproven;
        attach_dynamic_array_iterable_cleanup_owner_proof(plan, state);
        return plan;
    }

    plan.owner_name = expression.text;
    auto storage = aggregate_storage_for_name(expression.text, state);
    if (!storage.has_value()) {
        plan.kind = DynamicArrayIterableDescriptorPlanKind::missing_named_descriptor_storage;
        attach_dynamic_array_iterable_cleanup_owner_proof(plan, state);
        return plan;
    }

    plan.kind = DynamicArrayIterableDescriptorPlanKind::named_descriptor_owner;
    plan.descriptor_storage = std::move(*storage);
    plan.can_lower_now = true;
    attach_dynamic_array_iterable_cleanup_owner_proof(plan, state);
    return plan;
}

auto runtime_indexed_distinct_owner_selection_supported(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> bool {
    if (expression.kind != syntax::ExpressionKind::ternary ||
        expression.right == nullptr || expression.alternate == nullptr ||
        !matching_name_indexed_distinct_root_paths(
            *expression.right,
            *expression.alternate,
            context,
            state
        )) {
        return false;
    }

    auto left_path = collect_named_aggregate_path(*expression.right);
    auto right_path = collect_named_aggregate_path(*expression.alternate);
    auto left_root_type = source_type_name_for_expression(
        *left_path->base_expression,
        context,
        state
    );
    auto right_root_type = source_type_name_for_expression(
        *right_path->base_expression,
        context,
        state
    );
    return left_root_type.has_value() && right_root_type.has_value() &&
        *left_root_type == *right_root_type;
}

auto dynamic_array_iterable_cleanup_owner_proof_status_report(
    DynamicArrayIterableCleanupOwnerProofStatus status
) -> std::string {
    switch (status) {
        case DynamicArrayIterableCleanupOwnerProofStatus::not_dynamic_array:
            return "cleanup owner proof not required";
        case DynamicArrayIterableCleanupOwnerProofStatus::missing_cleanup_plan:
            return "cleanup owner proof missing";
        case DynamicArrayIterableCleanupOwnerProofStatus::predicted_owner_local:
            return "cleanup owner predicted from semantic descriptor origin";
        case DynamicArrayIterableCleanupOwnerProofStatus::audit_parameter_descriptor:
            return "cleanup owner audit-only parameter descriptor";
        case DynamicArrayIterableCleanupOwnerProofStatus::audit_runtime_aggregate_descriptor:
            return "cleanup owner audit-only runtime aggregate descriptor";
        case DynamicArrayIterableCleanupOwnerProofStatus::proven_bound_parameter_descriptor:
            return "cleanup owner proven from bound parameter descriptor";
        case DynamicArrayIterableCleanupOwnerProofStatus::proven_lowered_local_descriptor:
            return "cleanup owner proven from lowered local descriptor";
    }
    return "cleanup owner proof unknown";
}

auto dynamic_array_iterable_cleanup_owner_proof_report(
    DynamicArrayIterableDescriptorPlan const& plan
) -> std::string {
    return dynamic_array_iterable_cleanup_owner_proof_status_report(plan.cleanup_owner_proof_status);
}

auto dynamic_array_iterable_descriptor_plan_report(
    DynamicArrayIterableDescriptorPlan const& plan
) -> std::string {
    auto cleanup_report = dynamic_array_iterable_cleanup_owner_proof_report(plan);
    switch (plan.kind) {
        case DynamicArrayIterableDescriptorPlanKind::not_dynamic_array:
            return "not a DynamicArray iterable";
        case DynamicArrayIterableDescriptorPlanKind::named_descriptor_owner:
            return "named DynamicArray descriptor owner '" + plan.owner_name + "' lowers from " +
                plan.descriptor_storage + " [" + cleanup_report + "]";
        case DynamicArrayIterableDescriptorPlanKind::missing_named_descriptor_storage:
            return "named DynamicArray iterable '" + plan.owner_name +
                "' has no bound descriptor storage [" + cleanup_report + "]";
        case DynamicArrayIterableDescriptorPlanKind::computed_owner_unproven:
            return "computed DynamicArray iterable of type '" + plan.source_type_name +
                "' requires a proven single descriptor owner before lowering [" + cleanup_report + "]";
    }
    return "unknown DynamicArray iterable descriptor plan";
}

auto plan_computed_dynamic_array_iterable_ownership_transfer(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> ComputedDynamicArrayIterableOwnershipPlan {
    auto plan = ComputedDynamicArrayIterableOwnershipPlan {};
    auto source_type_name = source_type_name_for_expression(expression, context, state);
    if (!source_type_name.has_value()) {
        return plan;
    }

    auto sequence = dynamic_sequence_source_type(*source_type_name);
    if (!sequence.has_value() || sequence->kind != DynamicSequenceKind::dynamic_array ||
        expression.kind == syntax::ExpressionKind::name) {
        plan.source_type_name = std::move(*source_type_name);
        return plan;
    }

    plan.source_type_name = std::move(*source_type_name);
    plan.element_source_type_name = std::move(sequence->element_source_type_name);
    auto branch_descriptors = std::vector<DynamicArrayIterableDescriptorPlan> {};
    if (!collect_computed_dynamic_array_leaf_descriptors(
            expression,
            plan.source_type_name,
            context,
            state,
            branch_descriptors,
            plan.unsupported_reason
        ) ||
        branch_descriptors.empty()) {
        plan.kind = ComputedDynamicArrayIterableOwnershipPlanKind::unsupported_computed_shape;
        return plan;
    }

    plan.branch_owner_names.reserve(branch_descriptors.size());
    plan.branch_descriptor_storage_names.reserve(branch_descriptors.size());
    plan.branch_cleanup_owner_proof_statuses.reserve(branch_descriptors.size());
    for (auto const& descriptor : branch_descriptors) {
        plan.branch_owner_names.push_back(descriptor.owner_name);
        plan.branch_descriptor_storage_names.push_back(descriptor.descriptor_storage);
        plan.branch_cleanup_owner_proof_statuses.push_back(descriptor.cleanup_owner_proof_status);
    }

    auto single_owner_name = computed_dynamic_array_single_owner_name(branch_descriptors);
    if (!single_owner_name.has_value()) {
        auto const direct_distinct_owner_selection =
            expression.right != nullptr &&
            expression.alternate != nullptr &&
            named_or_static_indexed_dynamic_array_leaf(*expression.right) &&
            named_or_static_indexed_dynamic_array_leaf(*expression.alternate) &&
            ((!contains_runtime_indexed_projection(*expression.right) &&
                 !contains_runtime_indexed_projection(*expression.alternate)) ||
                runtime_indexed_distinct_owner_selection_supported(expression, context, state)) &&
            branch_descriptors.size() == 2 &&
            branch_descriptors[0].owner_name != branch_descriptors[1].owner_name;
        auto const selected_owner_name = computed_dynamic_array_selected_owner_name(state);
        auto const selected_cleanup_plan = matching_dynamic_array_cleanup_plan(
            state,
            selected_owner_name,
            plan.source_type_name
        );
        if (direct_distinct_owner_selection && selected_cleanup_plan != nullptr) {
            plan.merged_transfers = state.ownership_transfers;
            plan.ownership_join_matches = true;
            plan.cleanup_owner_proven = true;
            plan.kind = ComputedDynamicArrayIterableOwnershipPlanKind::ternary_branch_selected_owner_proven;
            return plan;
        }
        plan.kind = ComputedDynamicArrayIterableOwnershipPlanKind::ternary_branch_owner_mismatch;
        return plan;
    }

    auto cleanup_owner_proven = true;
    for (auto const& descriptor : branch_descriptors) {
        cleanup_owner_proven = cleanup_owner_proven &&
            descriptor.cleanup_owner_proven &&
            descriptor.owner_name == *single_owner_name;
    }

    auto branch_states = std::vector<OwnershipTransferState> {};
    branch_states.reserve(branch_descriptors.size());
    for (auto const& descriptor : branch_descriptors) {
        auto branch_state = state.ownership_transfers;
        mark_owned_binding_consumed(branch_state, descriptor.owner_name);
        branch_states.push_back(std::move(branch_state));
    }

    auto merged = merge_ownership_transfer_states(branch_states);
    if (!merged.has_value()) {
        plan.kind = ComputedDynamicArrayIterableOwnershipPlanKind::ternary_branch_owner_mismatch;
        return plan;
    }

    plan.merged_transfers = std::move(*merged);
    plan.ownership_join_matches = true;
    plan.cleanup_owner_proven = cleanup_owner_proven;
    if (expression.kind == syntax::ExpressionKind::ternary) {
        plan.kind = plan.cleanup_owner_proven
            ? ComputedDynamicArrayIterableOwnershipPlanKind::ternary_single_owner_proven
            : ComputedDynamicArrayIterableOwnershipPlanKind::ternary_single_owner_unproven;
    } else {
        plan.kind = plan.cleanup_owner_proven
            ? ComputedDynamicArrayIterableOwnershipPlanKind::single_owner_proven
            : ComputedDynamicArrayIterableOwnershipPlanKind::single_owner_unproven;
    }
    return plan;
}

auto computed_dynamic_array_iterable_ownership_plan_report(
    ComputedDynamicArrayIterableOwnershipPlan const& plan
) -> std::string {
    auto output = std::string {"computed DynamicArray ownership plan "};
    switch (plan.kind) {
        case ComputedDynamicArrayIterableOwnershipPlanKind::not_computed_dynamic_array:
            output += "not computed dynamic array";
            return output;
        case ComputedDynamicArrayIterableOwnershipPlanKind::unsupported_computed_shape:
            output += "unsupported computed shape";
            break;
        case ComputedDynamicArrayIterableOwnershipPlanKind::single_owner_unproven:
            output += "single owner unproven";
            break;
        case ComputedDynamicArrayIterableOwnershipPlanKind::single_owner_proven:
            output += "single owner proven";
            break;
        case ComputedDynamicArrayIterableOwnershipPlanKind::ternary_branch_owner_mismatch:
            output += "ternary branch owner mismatch";
            break;
        case ComputedDynamicArrayIterableOwnershipPlanKind::ternary_branch_selected_owner_proven:
            output += "ternary branch-selected owner proven";
            break;
        case ComputedDynamicArrayIterableOwnershipPlanKind::ternary_single_owner_unproven:
            output += "ternary single owner unproven";
            break;
        case ComputedDynamicArrayIterableOwnershipPlanKind::ternary_single_owner_proven:
            output += "ternary single owner proven";
            break;
    }
    if (!plan.source_type_name.empty()) {
        output += " source ";
        output += plan.source_type_name;
    }
    if (!plan.element_source_type_name.empty()) {
        output += " element ";
        output += plan.element_source_type_name;
    }
    if (plan.unsupported_reason == ComputedDynamicArrayIterableUnsupportedReason::runtime_aggregate_index) {
        output += " unsupported reason runtime aggregate index";
    }
    if (plan.unsupported_reason ==
        ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_depth_exhausted) {
        output += " unsupported reason forwarded owner resolution depth exhausted";
    }
    if (plan.unsupported_reason ==
        ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_alias_reassigned) {
        output += " unsupported reason forwarded owner resolution alias reassigned";
    }
    if (plan.unsupported_reason ==
        ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_owner_read) {
        output += " unsupported reason forwarded owner resolution owner read";
    }
    if (plan.unsupported_reason ==
        ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_multiple_result_statements) {
        output += " unsupported reason forwarded owner resolution multiple result statements";
    }
    if (plan.unsupported_reason ==
        ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_argument_shape) {
        output += " unsupported reason forwarded owner resolution argument shape";
    }
    if (plan.unsupported_reason ==
        ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_callee_shape) {
        output += " unsupported reason forwarded owner resolution callee shape";
    }
    if (plan.unsupported_reason ==
        ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_unsupported_shape) {
        output += " unsupported reason forwarded owner resolution unsupported shape";
    }
    if (!plan.branch_owner_names.empty()) {
        output += " owners";
        for (auto const& owner : plan.branch_owner_names) {
            output += " ";
            output += owner;
        }
    }
    output += plan.ownership_join_matches ? " [ownership join ok]" : " [ownership join blocked]";
    output += plan.cleanup_owner_proven ? " [cleanup owner proven]" : " [cleanup owner blocked]";
    output += " (metadata only)";
    return output;
}

auto computed_dynamic_array_iterable_failure_summary_report(
    ComputedDynamicArrayIterableOwnershipPlan const& plan
) -> std::string {
    if (plan.kind == ComputedDynamicArrayIterableOwnershipPlanKind::unsupported_computed_shape) {
        auto output = std::string {"computed DynamicArray unsupported shape"};
        if (!plan.source_type_name.empty()) {
            output += ": cannot prove a single owner for ";
            output += plan.source_type_name;
        }
        if (plan.unsupported_reason == ComputedDynamicArrayIterableUnsupportedReason::runtime_aggregate_index) {
            output += "; runtime aggregate index owner proof is not supported";
        }
        if (plan.unsupported_reason ==
            ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_depth_exhausted) {
            output += "; forwarded owner resolution depth exhausted";
        }
        if (plan.unsupported_reason ==
            ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_alias_reassigned) {
            output += "; forwarded owner resolution alias reassigned";
        }
        if (plan.unsupported_reason ==
            ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_owner_read) {
            output += "; forwarded owner resolution owner read";
        }
        if (plan.unsupported_reason ==
            ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_multiple_result_statements) {
            output += "; forwarded owner resolution multiple result statements";
        }
        if (plan.unsupported_reason ==
            ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_argument_shape) {
            output += "; forwarded owner resolution argument shape";
        }
        if (plan.unsupported_reason ==
            ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_callee_shape) {
            output += "; forwarded owner resolution callee shape";
        }
        if (plan.unsupported_reason ==
            ComputedDynamicArrayIterableUnsupportedReason::forwarded_owner_resolution_unsupported_shape) {
            output += "; forwarded owner resolution unsupported shape";
        }
        return output;
    }

    if (plan.kind == ComputedDynamicArrayIterableOwnershipPlanKind::ternary_branch_owner_mismatch &&
        !plan.branch_owner_names.empty()) {
        auto output = std::string {
            "computed DynamicArray owner mismatch: expected one cleanup owner; branches resolve to"
        };
        for (auto const& owner : plan.branch_owner_names) {
            output += ' ';
            output += owner;
        }
        if (!plan.source_type_name.empty()) {
            output += " for ";
            output += plan.source_type_name;
        }
        return output;
    }

    if ((plan.kind == ComputedDynamicArrayIterableOwnershipPlanKind::single_owner_unproven ||
         plan.kind == ComputedDynamicArrayIterableOwnershipPlanKind::ternary_single_owner_unproven) &&
        !plan.branch_owner_names.empty()) {
        auto output = plan.kind == ComputedDynamicArrayIterableOwnershipPlanKind::single_owner_unproven
            ? std::string {
                  "computed DynamicArray cleanup owner unproven: expected proven cleanup owner; owner resolves to"
              }
            : std::string {
                  "computed DynamicArray cleanup owner unproven: expected proven cleanup owner; branches resolve to"
              };
        for (auto const& owner : plan.branch_owner_names) {
            output += ' ';
            output += owner;
        }
        if (!plan.source_type_name.empty()) {
            output += " for ";
            output += plan.source_type_name;
        }
        if (!plan.branch_cleanup_owner_proof_statuses.empty()) {
            output += "; branch cleanup proofs";
            for (auto index = std::size_t {0}; index < plan.branch_cleanup_owner_proof_statuses.size(); ++index) {
                output += ' ';
                if (index < plan.branch_owner_names.size()) {
                    output += plan.branch_owner_names[index];
                } else {
                    output += "<unknown>";
                }
                output += " [";
                output += dynamic_array_iterable_cleanup_owner_proof_status_report(
                    plan.branch_cleanup_owner_proof_statuses[index]
                );
                output += "]";
            }
        }
        return output;
    }

    return {};
}

auto plan_computed_dynamic_array_iterable_descriptor_handoff(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> ComputedDynamicArrayIterableDescriptorHandoffPlan {
    auto plan = ComputedDynamicArrayIterableDescriptorHandoffPlan {};
    plan.ownership_plan = plan_computed_dynamic_array_iterable_ownership_transfer(
        expression,
        context,
        state
    );
    plan.source_type_name = plan.ownership_plan.source_type_name;
    plan.element_source_type_name = plan.ownership_plan.element_source_type_name;
    plan.lowering_enabled = false;

    switch (plan.ownership_plan.kind) {
        case ComputedDynamicArrayIterableOwnershipPlanKind::not_computed_dynamic_array:
            plan.kind = ComputedDynamicArrayIterableDescriptorHandoffPlanKind::not_computed_dynamic_array;
            return plan;
        case ComputedDynamicArrayIterableOwnershipPlanKind::unsupported_computed_shape:
            plan.kind = ComputedDynamicArrayIterableDescriptorHandoffPlanKind::unsupported_computed_shape;
            return plan;
        case ComputedDynamicArrayIterableOwnershipPlanKind::single_owner_unproven:
            plan.kind = ComputedDynamicArrayIterableDescriptorHandoffPlanKind::cleanup_owner_unproven;
            break;
        case ComputedDynamicArrayIterableOwnershipPlanKind::single_owner_proven:
            break;
        case ComputedDynamicArrayIterableOwnershipPlanKind::ternary_branch_owner_mismatch:
            plan.kind = ComputedDynamicArrayIterableDescriptorHandoffPlanKind::ownership_join_blocked;
            return plan;
        case ComputedDynamicArrayIterableOwnershipPlanKind::ternary_branch_selected_owner_proven:
            plan.source_owner_name = computed_dynamic_array_selected_owner_name(state);
            plan.handoff_owner_name = plan.source_owner_name;
            break;
        case ComputedDynamicArrayIterableOwnershipPlanKind::ternary_single_owner_unproven:
            plan.kind = ComputedDynamicArrayIterableDescriptorHandoffPlanKind::cleanup_owner_unproven;
            if (!plan.ownership_plan.branch_owner_names.empty()) {
                plan.source_owner_name = plan.ownership_plan.branch_owner_names.front();
                plan.handoff_owner_name = plan.source_owner_name;
            }
            break;
        case ComputedDynamicArrayIterableOwnershipPlanKind::ternary_single_owner_proven:
            break;
    }

    if (plan.source_owner_name.empty()) {
        if (!plan.ownership_plan.branch_owner_names.empty()) {
            plan.source_owner_name = plan.ownership_plan.branch_owner_names.front();
            plan.handoff_owner_name = plan.source_owner_name;
        }
    }

    if (plan.source_owner_name.empty()) {
        plan.kind = ComputedDynamicArrayIterableDescriptorHandoffPlanKind::cleanup_owner_unproven;
        return plan;
    }

    if (auto const* cleanup_plan = matching_dynamic_array_cleanup_plan(
            state,
            plan.source_owner_name,
            plan.source_type_name
        )) {
        plan.descriptor_storage_name = cleanup_plan->descriptor_storage_name;
        plan.descriptor_storage_available = !plan.descriptor_storage_name.empty();
        auto const proof_status = dynamic_array_iterable_cleanup_owner_proof_status(
            cleanup_plan->descriptor_storage_status
        );
        plan.cleanup_owner_proven = dynamic_array_iterable_cleanup_owner_proven(proof_status);
    } else if (
        plan.ownership_plan.unsupported_reason ==
        ComputedDynamicArrayIterableUnsupportedReason::runtime_aggregate_index
    ) {
        auto cleanup_plan = plan_dynamic_array_descriptor_cleanup(
            plan.source_owner_name,
            plan.source_type_name,
            context
        );
        if (cleanup_plan.has_value()) {
            plan.descriptor_storage_name = std::move(cleanup_plan->descriptor_storage_name);
            plan.descriptor_storage_available = !plan.descriptor_storage_name.empty();
            plan.cleanup_owner_proven = false;
        }
    }
    if (plan.ownership_plan.unsupported_reason ==
        ComputedDynamicArrayIterableUnsupportedReason::runtime_aggregate_index) {
        plan.runtime_aggregate_cleanup_proof_detected =
            !plan.ownership_plan.branch_cleanup_owner_proof_statuses.empty() &&
            std::all_of(
                plan.ownership_plan.branch_cleanup_owner_proof_statuses.begin(),
                plan.ownership_plan.branch_cleanup_owner_proof_statuses.end(),
                [](DynamicArrayIterableCleanupOwnerProofStatus status) {
                    return status ==
                        DynamicArrayIterableCleanupOwnerProofStatus::audit_runtime_aggregate_descriptor;
                }
            );
        plan.runtime_aggregate_single_owner_proven =
            plan.ownership_plan.ownership_join_matches &&
            !plan.source_owner_name.empty() &&
            !plan.ownership_plan.branch_owner_names.empty() &&
            std::all_of(
                plan.ownership_plan.branch_owner_names.begin(),
                plan.ownership_plan.branch_owner_names.end(),
                [&plan](std::string const& owner_name) {
                    return owner_name == plan.source_owner_name;
                }
            );
        plan.runtime_aggregate_descriptor_storage_consistent =
            plan.descriptor_storage_available &&
            !plan.ownership_plan.branch_descriptor_storage_names.empty() &&
            std::all_of(
                plan.ownership_plan.branch_descriptor_storage_names.begin(),
                plan.ownership_plan.branch_descriptor_storage_names.end(),
                [&plan](std::string const& descriptor_storage_name) {
                    return descriptor_storage_name == plan.descriptor_storage_name;
                }
            );
    }
    plan.kind = plan.descriptor_storage_available && plan.cleanup_owner_proven
        ? ComputedDynamicArrayIterableDescriptorHandoffPlanKind::single_cleanup_owner_handoff_planned
        : ComputedDynamicArrayIterableDescriptorHandoffPlanKind::cleanup_owner_unproven;
    return plan;
}

auto computed_dynamic_array_iterable_descriptor_handoff_plan_report(
    ComputedDynamicArrayIterableDescriptorHandoffPlan const& plan
) -> std::string {
    auto output = std::string {"computed DynamicArray descriptor handoff plan "};
    switch (plan.kind) {
        case ComputedDynamicArrayIterableDescriptorHandoffPlanKind::not_computed_dynamic_array:
            output += "not computed dynamic array";
            return output;
        case ComputedDynamicArrayIterableDescriptorHandoffPlanKind::unsupported_computed_shape:
            output += "unsupported computed shape";
            break;
        case ComputedDynamicArrayIterableDescriptorHandoffPlanKind::ownership_join_blocked:
            output += "ownership join blocked";
            break;
        case ComputedDynamicArrayIterableDescriptorHandoffPlanKind::cleanup_owner_unproven:
            output += "cleanup owner unproven";
            break;
        case ComputedDynamicArrayIterableDescriptorHandoffPlanKind::single_cleanup_owner_handoff_planned:
            output += "single cleanup owner handoff planned";
            break;
    }
    if (!plan.source_type_name.empty()) {
        output += " source ";
        output += plan.source_type_name;
    }
    if (!plan.element_source_type_name.empty()) {
        output += " element ";
        output += plan.element_source_type_name;
    }
    if (!plan.source_owner_name.empty()) {
        output += " owner ";
        output += plan.source_owner_name;
    }
    if (!plan.handoff_owner_name.empty()) {
        output += " handoff ";
        output += plan.handoff_owner_name;
    }
    if (!plan.descriptor_storage_name.empty()) {
        output += " descriptor ";
        output += plan.descriptor_storage_name;
    }
    output += plan.descriptor_storage_available ? " [descriptor storage available]" :
        " [descriptor storage blocked]";
    output += plan.cleanup_owner_proven ? " [cleanup owner proven]" : " [cleanup owner blocked]";
    if (plan.ownership_plan.unsupported_reason ==
            ComputedDynamicArrayIterableUnsupportedReason::runtime_aggregate_index &&
        plan.descriptor_storage_available &&
        !plan.cleanup_owner_proven) {
        output += plan.runtime_aggregate_cleanup_proof_detected ?
            " [runtime aggregate audit proof detected]" : " [runtime aggregate audit proof missing]";
        output += plan.runtime_aggregate_single_owner_proven ?
            " [runtime aggregate single owner proven]" : " [runtime aggregate single owner blocked]";
        output += plan.runtime_aggregate_descriptor_storage_consistent ?
            " [runtime aggregate descriptor storage consistent]" :
            " [runtime aggregate descriptor storage mismatch]";
        output += " [runtime aggregate cleanup proof blocked]";
    }
    output += plan.lowering_enabled ? " [lowering enabled]" : " [lowering disabled]";
    output += " (metadata only)";
    return output;
}

auto authorize_runtime_index_aggregate_computed_dynamic_array_cleanup(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState& state
) -> bool {
    auto const plan = plan_computed_dynamic_array_iterable_descriptor_handoff(
        expression,
        context,
        state
    );
    if (plan.ownership_plan.unsupported_reason !=
            ComputedDynamicArrayIterableUnsupportedReason::runtime_aggregate_index ||
        plan.handoff_owner_name.empty() ||
        !plan.descriptor_storage_available ||
        !plan.runtime_aggregate_cleanup_proof_detected ||
        !plan.runtime_aggregate_single_owner_proven ||
        !plan.runtime_aggregate_descriptor_storage_consistent) {
        return false;
    }

    return state.computed_dynamic_array_production_cleanup_authorized_owners.insert(
        plan.handoff_owner_name
    ).second;
}

auto append_cleanup_authorization_contract_report(
    std::string output,
    bool contract_ready,
    std::vector<std::string> const& proof_inputs,
    std::vector<std::string> const& missing_requirements
) -> std::string {
    output += contract_ready ? " [authorization contract ready]" :
        " [authorization contract blocked]";
    for (auto const& proof_input : proof_inputs) {
        output += " [authorization proof input: ";
        output += proof_input;
        output += "]";
    }
    for (auto const& missing_requirement : missing_requirements) {
        output += " [authorization missing: ";
        output += missing_requirement;
        output += "]";
    }
    return output;
}

auto plan_computed_dynamic_array_iterable_cleanup_authorization_gate(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> ComputedDynamicArrayIterableCleanupAuthorizationGate {
    auto gate = ComputedDynamicArrayIterableCleanupAuthorizationGate {};
    gate.handoff_plan = plan_computed_dynamic_array_iterable_descriptor_handoff(
        expression,
        context,
        state
    );
    gate.source_type_name = gate.handoff_plan.source_type_name;
    gate.element_source_type_name = gate.handoff_plan.element_source_type_name;
    gate.cleanup_owner_name = gate.handoff_plan.handoff_owner_name;
    gate.descriptor_storage_name = gate.handoff_plan.descriptor_storage_name;
    gate.cleanup_owner_proven = gate.handoff_plan.cleanup_owner_proven;
    gate.production_cleanup_authorized = false;

    switch (gate.handoff_plan.kind) {
        case ComputedDynamicArrayIterableDescriptorHandoffPlanKind::not_computed_dynamic_array:
            gate.kind = ComputedDynamicArrayIterableCleanupAuthorizationGateKind::not_computed_dynamic_array;
            return gate;
        case ComputedDynamicArrayIterableDescriptorHandoffPlanKind::unsupported_computed_shape:
            gate.kind = ComputedDynamicArrayIterableCleanupAuthorizationGateKind::unsupported_computed_shape;
            return gate;
        case ComputedDynamicArrayIterableDescriptorHandoffPlanKind::ownership_join_blocked:
            gate.kind = ComputedDynamicArrayIterableCleanupAuthorizationGateKind::ownership_join_blocked;
            return gate;
        case ComputedDynamicArrayIterableDescriptorHandoffPlanKind::cleanup_owner_unproven:
            break;
        case ComputedDynamicArrayIterableDescriptorHandoffPlanKind::single_cleanup_owner_handoff_planned:
            gate.handoff_inputs_ready = gate.handoff_plan.descriptor_storage_available;
            if (gate.handoff_inputs_ready) {
                gate.cleanup_authorization_proof_inputs.push_back("descriptor storage handoff");
                gate.cleanup_authorization_proof_inputs.push_back("cleanup owner proof");
            }
            gate.production_cleanup_authorization_ready = gate.cleanup_owner_proven ||
                computed_dynamic_array_production_cleanup_authorized(state, gate.cleanup_owner_name);
            if (gate.production_cleanup_authorization_ready && !gate.cleanup_owner_proven) {
                gate.cleanup_authorization_proof_inputs.push_back(
                    "internal production cleanup authorization"
                );
            }
            gate.production_cleanup_authorized = gate.production_cleanup_authorization_ready;
            if (!gate.production_cleanup_authorization_ready) {
                gate.cleanup_authorization_missing_requirements.push_back(
                    "production cleanup authorization"
                );
            }
            gate.cleanup_authorization_contract_ready = gate.handoff_inputs_ready &&
                gate.cleanup_authorization_missing_requirements.empty();
            gate.kind = gate.production_cleanup_authorized
                ? ComputedDynamicArrayIterableCleanupAuthorizationGateKind::cleanup_authorized
                : ComputedDynamicArrayIterableCleanupAuthorizationGateKind::cleanup_authorization_blocked;
            return gate;
    }

    if (gate.handoff_plan.ownership_plan.unsupported_reason ==
        ComputedDynamicArrayIterableUnsupportedReason::runtime_aggregate_index) {
        if (gate.handoff_plan.runtime_aggregate_cleanup_proof_detected) {
            gate.cleanup_authorization_proof_inputs.push_back("runtime aggregate audit proof");
        }
        if (gate.handoff_plan.runtime_aggregate_single_owner_proven) {
            gate.cleanup_authorization_proof_inputs.push_back("runtime aggregate single owner");
        }
        if (gate.handoff_plan.runtime_aggregate_descriptor_storage_consistent) {
            gate.cleanup_authorization_proof_inputs.push_back(
                "runtime aggregate descriptor storage consistency"
            );
        }
        gate.cleanup_authorization_missing_requirements.push_back(
            "runtime aggregate production cleanup authorization"
        );
        gate.production_cleanup_authorization_ready =
            computed_dynamic_array_production_cleanup_authorized(state, gate.cleanup_owner_name);
        if (gate.production_cleanup_authorization_ready) {
            gate.cleanup_authorization_proof_inputs.push_back(
                "internal runtime aggregate production cleanup authorization"
            );
            gate.cleanup_authorization_missing_requirements.clear();
        }
        gate.handoff_inputs_ready =
            gate.handoff_plan.runtime_aggregate_cleanup_proof_detected &&
            gate.handoff_plan.runtime_aggregate_single_owner_proven &&
            gate.handoff_plan.runtime_aggregate_descriptor_storage_consistent;
        gate.cleanup_authorization_contract_ready = gate.handoff_inputs_ready &&
            gate.cleanup_authorization_missing_requirements.empty();
        gate.production_cleanup_authorized = gate.cleanup_authorization_contract_ready;
        if (!gate.handoff_inputs_ready) {
            gate.kind = ComputedDynamicArrayIterableCleanupAuthorizationGateKind::handoff_inputs_incomplete;
            return gate;
        }
        gate.kind = gate.production_cleanup_authorized
            ? ComputedDynamicArrayIterableCleanupAuthorizationGateKind::cleanup_authorized
            : ComputedDynamicArrayIterableCleanupAuthorizationGateKind::cleanup_authorization_blocked;
        return gate;
    }

    gate.handoff_inputs_ready = gate.handoff_plan.descriptor_storage_available &&
        !gate.cleanup_owner_name.empty();
    if (gate.handoff_inputs_ready) {
        gate.cleanup_authorization_proof_inputs.push_back("descriptor storage handoff");
        gate.cleanup_authorization_proof_inputs.push_back("cleanup owner binding");
    }
    gate.cleanup_authorization_missing_requirements.push_back("production cleanup authorization");
    gate.production_cleanup_authorization_ready =
        computed_dynamic_array_production_cleanup_authorized(state, gate.cleanup_owner_name);
    if (gate.production_cleanup_authorization_ready) {
        gate.cleanup_authorization_proof_inputs.push_back("internal production cleanup authorization");
        gate.cleanup_authorization_missing_requirements.clear();
    }
    gate.cleanup_authorization_contract_ready = gate.handoff_inputs_ready &&
        gate.cleanup_authorization_missing_requirements.empty();
    gate.kind = gate.handoff_inputs_ready
        ? ComputedDynamicArrayIterableCleanupAuthorizationGateKind::cleanup_authorization_blocked
        : ComputedDynamicArrayIterableCleanupAuthorizationGateKind::handoff_inputs_incomplete;
    return gate;
}

auto computed_dynamic_array_iterable_cleanup_authorization_gate_report(
    ComputedDynamicArrayIterableCleanupAuthorizationGate const& gate
) -> std::string {
    auto output = std::string {"computed DynamicArray cleanup authorization gate "};
    switch (gate.kind) {
        case ComputedDynamicArrayIterableCleanupAuthorizationGateKind::not_computed_dynamic_array:
            output += "not computed dynamic array";
            return output;
        case ComputedDynamicArrayIterableCleanupAuthorizationGateKind::unsupported_computed_shape:
            output += "unsupported computed shape";
            break;
        case ComputedDynamicArrayIterableCleanupAuthorizationGateKind::ownership_join_blocked:
            output += "ownership join blocked";
            break;
        case ComputedDynamicArrayIterableCleanupAuthorizationGateKind::handoff_inputs_incomplete:
            output += "handoff inputs incomplete";
            break;
        case ComputedDynamicArrayIterableCleanupAuthorizationGateKind::cleanup_authorization_blocked:
            output += "cleanup authorization blocked";
            break;
        case ComputedDynamicArrayIterableCleanupAuthorizationGateKind::cleanup_authorized:
            output += "cleanup authorized";
            break;
    }
    if (!gate.source_type_name.empty()) {
        output += " source ";
        output += gate.source_type_name;
    }
    if (!gate.element_source_type_name.empty()) {
        output += " element ";
        output += gate.element_source_type_name;
    }
    if (!gate.cleanup_owner_name.empty()) {
        output += " owner ";
        output += gate.cleanup_owner_name;
    }
    if (!gate.descriptor_storage_name.empty()) {
        output += " descriptor ";
        output += gate.descriptor_storage_name;
    }
    output += gate.handoff_inputs_ready ? " [handoff inputs ready]" : " [handoff inputs blocked]";
    output += gate.production_cleanup_authorization_ready ?
        " [production cleanup authorization ready]" :
        " [production cleanup authorization blocked]";
    output = append_cleanup_authorization_contract_report(
        std::move(output),
        gate.cleanup_authorization_contract_ready,
        gate.cleanup_authorization_proof_inputs,
        gate.cleanup_authorization_missing_requirements
    );
    output += gate.cleanup_owner_proven ? " [cleanup owner proven]" : " [cleanup owner blocked]";
    if (gate.handoff_plan.ownership_plan.unsupported_reason ==
        ComputedDynamicArrayIterableUnsupportedReason::runtime_aggregate_index) {
        output += gate.handoff_plan.runtime_aggregate_cleanup_proof_detected ?
            " [runtime aggregate audit proof detected]" : " [runtime aggregate audit proof missing]";
        output += gate.handoff_plan.runtime_aggregate_single_owner_proven ?
            " [runtime aggregate single owner proven]" : " [runtime aggregate single owner blocked]";
        output += gate.handoff_plan.runtime_aggregate_descriptor_storage_consistent ?
            " [runtime aggregate descriptor storage consistent]" :
            " [runtime aggregate descriptor storage mismatch]";
        output += " [runtime aggregate cleanup authorization blocked]";
    }
    output += gate.production_cleanup_authorized ? " [production cleanup authorized]" :
        " [production cleanup blocked]";
    output += " (metadata only)";
    return output;
}

auto plan_computed_dynamic_array_iterable_cleanup_sequence(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> ComputedDynamicArrayIterableCleanupSequencePlan {
    auto plan = ComputedDynamicArrayIterableCleanupSequencePlan {};
    plan.cleanup_authorization_gate = plan_computed_dynamic_array_iterable_cleanup_authorization_gate(
        expression,
        context,
        state
    );
    plan.handoff_plan = plan.cleanup_authorization_gate.handoff_plan;
    plan.source_type_name = plan.handoff_plan.source_type_name;
    plan.element_source_type_name = plan.handoff_plan.element_source_type_name;
    plan.cleanup_owner_name = plan.cleanup_authorization_gate.cleanup_owner_name;
    plan.descriptor_storage_name = plan.cleanup_authorization_gate.descriptor_storage_name;
    plan.handoff_inputs_ready = plan.cleanup_authorization_gate.handoff_inputs_ready;
    plan.cleanup_authorization_contract_ready =
        plan.cleanup_authorization_gate.cleanup_authorization_contract_ready;
    plan.cleanup_authorization_proof_inputs =
        plan.cleanup_authorization_gate.cleanup_authorization_proof_inputs;
    plan.cleanup_authorization_missing_requirements =
        plan.cleanup_authorization_gate.cleanup_authorization_missing_requirements;
    plan.production_cleanup_authorization_ready =
        plan.cleanup_authorization_gate.production_cleanup_authorization_ready;
    plan.cleanup_authorized = plan.cleanup_authorization_gate.production_cleanup_authorized;
    plan.cleanup_sequence_enabled = false;

    switch (plan.cleanup_authorization_gate.kind) {
        case ComputedDynamicArrayIterableCleanupAuthorizationGateKind::not_computed_dynamic_array:
            plan.kind = ComputedDynamicArrayIterableCleanupSequencePlanKind::not_computed_dynamic_array;
            return plan;
        case ComputedDynamicArrayIterableCleanupAuthorizationGateKind::unsupported_computed_shape:
            plan.kind = ComputedDynamicArrayIterableCleanupSequencePlanKind::unsupported_computed_shape;
            return plan;
        case ComputedDynamicArrayIterableCleanupAuthorizationGateKind::ownership_join_blocked:
            plan.kind = ComputedDynamicArrayIterableCleanupSequencePlanKind::ownership_join_blocked;
            return plan;
        case ComputedDynamicArrayIterableCleanupAuthorizationGateKind::handoff_inputs_incomplete:
            plan.kind = ComputedDynamicArrayIterableCleanupSequencePlanKind::cleanup_owner_unproven;
            return plan;
        case ComputedDynamicArrayIterableCleanupAuthorizationGateKind::cleanup_authorization_blocked:
            plan.kind = ComputedDynamicArrayIterableCleanupSequencePlanKind::cleanup_authorization_blocked;
            return plan;
        case ComputedDynamicArrayIterableCleanupAuthorizationGateKind::cleanup_authorized:
            break;
    }

    if (!plan.cleanup_authorized || plan.cleanup_owner_name.empty() || plan.descriptor_storage_name.empty()) {
        plan.kind = ComputedDynamicArrayIterableCleanupSequencePlanKind::cleanup_owner_unproven;
        return plan;
    }

    plan.kind = ComputedDynamicArrayIterableCleanupSequencePlanKind::loop_cleanup_sequence_planned;
    plan.loop_entry_cleanup_owner_name = plan.cleanup_owner_name + ".loop.entry";
    plan.loop_exit_cleanup_owner_name = plan.cleanup_owner_name;
    auto const operation_base_name = computed_dynamic_array_for_base_name(plan.cleanup_owner_name, state);
    plan.loop_entry_cleanup_operation_name = operation_base_name + ".cleanup.acquire";
    plan.loop_body_has_cleanup_responsibility = true;
    plan.function_cleanup_resumes_after_loop = true;
    return plan;
}

auto computed_dynamic_array_iterable_cleanup_sequence_plan_report(
    ComputedDynamicArrayIterableCleanupSequencePlan const& plan
) -> std::string {
    auto output = std::string {"computed DynamicArray cleanup sequence plan "};
    switch (plan.kind) {
        case ComputedDynamicArrayIterableCleanupSequencePlanKind::not_computed_dynamic_array:
            output += "not computed dynamic array";
            return output;
        case ComputedDynamicArrayIterableCleanupSequencePlanKind::unsupported_computed_shape:
            output += "unsupported computed shape";
            break;
        case ComputedDynamicArrayIterableCleanupSequencePlanKind::ownership_join_blocked:
            output += "ownership join blocked";
            break;
        case ComputedDynamicArrayIterableCleanupSequencePlanKind::cleanup_owner_unproven:
            output += "cleanup owner unproven";
            break;
        case ComputedDynamicArrayIterableCleanupSequencePlanKind::cleanup_authorization_blocked:
            output += "cleanup authorization blocked";
            break;
        case ComputedDynamicArrayIterableCleanupSequencePlanKind::loop_cleanup_sequence_planned:
            output += "loop cleanup sequence planned";
            break;
    }
    if (!plan.source_type_name.empty()) {
        output += " source ";
        output += plan.source_type_name;
    }
    if (!plan.element_source_type_name.empty()) {
        output += " element ";
        output += plan.element_source_type_name;
    }
    if (!plan.cleanup_owner_name.empty()) {
        output += " owner ";
        output += plan.cleanup_owner_name;
    }
    if (!plan.descriptor_storage_name.empty()) {
        output += " descriptor ";
        output += plan.descriptor_storage_name;
    }
    if (!plan.loop_entry_cleanup_owner_name.empty()) {
        output += " loop-entry ";
        output += plan.loop_entry_cleanup_owner_name;
    }
    if (!plan.loop_exit_cleanup_owner_name.empty()) {
        output += " loop-exit ";
        output += plan.loop_exit_cleanup_owner_name;
    }
    if (!plan.loop_entry_cleanup_operation_name.empty()) {
        output += " operation ";
        output += plan.loop_entry_cleanup_operation_name;
    }
    output += plan.loop_body_has_cleanup_responsibility ? " [loop cleanup owns descriptor]" :
        " [loop cleanup blocked]";
    output += plan.handoff_inputs_ready ? " [handoff inputs ready]" : " [handoff inputs blocked]";
    output += plan.production_cleanup_authorization_ready ?
        " [production cleanup authorization ready]" :
        " [production cleanup authorization blocked]";
    output = append_cleanup_authorization_contract_report(
        std::move(output),
        plan.cleanup_authorization_contract_ready,
        plan.cleanup_authorization_proof_inputs,
        plan.cleanup_authorization_missing_requirements
    );
    output += plan.cleanup_authorized ? " [cleanup authorized]" : " [cleanup authorization blocked]";
    if (plan.cleanup_authorization_gate.handoff_plan.ownership_plan.unsupported_reason ==
        ComputedDynamicArrayIterableUnsupportedReason::runtime_aggregate_index) {
        output += " [runtime aggregate cleanup authorization blocked]";
    }
    output += plan.function_cleanup_resumes_after_loop ? " [function cleanup resumes]" :
        " [function cleanup blocked]";
    output += plan.cleanup_sequence_enabled ? " [cleanup sequence enabled]" :
        " [cleanup sequence disabled]";
    output += " (metadata only)";
    return output;
}

auto render_computed_dynamic_array_cleanup_state_handoff(
    ComputedDynamicArrayCleanupStateHandoff const& handoff
) -> std::string {
    auto output = std::string {"  ; cleanup state handoff "};
    output += handoff.kind == ComputedDynamicArrayCleanupStateHandoffKind::acquire ? "acquire" : "resume";
    output += " operation ";
    output += handoff.operation_name;
    output += " from ";
    output += handoff.source_owner_name;
    output += " to ";
    output += handoff.target_owner_name;
    output += handoff.cleanup_calls_enabled ? " [cleanup calls enabled]" : " [cleanup calls disabled]";
    if (!handoff.cleanup_calls_enabled && !handoff.cleanup_calls_blocked_reason.empty()) {
        output += " [cleanup blocked: ";
        output += handoff.cleanup_calls_blocked_reason;
        output += "]";
    }
    output += "\n";
    return output;
}

auto plan_computed_dynamic_array_iterable_descriptor_render(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> ComputedDynamicArrayIterableDescriptorRenderPlan {
    auto plan = ComputedDynamicArrayIterableDescriptorRenderPlan {};
    plan.cleanup_sequence_plan = plan_computed_dynamic_array_iterable_cleanup_sequence(
        expression,
        context,
        state
    );
    plan.source_type_name = plan.cleanup_sequence_plan.source_type_name;
    plan.element_source_type_name = plan.cleanup_sequence_plan.element_source_type_name;
    plan.cleanup_owner_name = plan.cleanup_sequence_plan.cleanup_owner_name;
    plan.descriptor_storage_name = plan.cleanup_sequence_plan.descriptor_storage_name;
    plan.render_enabled = false;

    switch (plan.cleanup_sequence_plan.kind) {
        case ComputedDynamicArrayIterableCleanupSequencePlanKind::not_computed_dynamic_array:
            plan.kind = ComputedDynamicArrayIterableDescriptorRenderPlanKind::not_computed_dynamic_array;
            return plan;
        case ComputedDynamicArrayIterableCleanupSequencePlanKind::unsupported_computed_shape:
            plan.kind = ComputedDynamicArrayIterableDescriptorRenderPlanKind::unsupported_computed_shape;
            return plan;
        case ComputedDynamicArrayIterableCleanupSequencePlanKind::ownership_join_blocked:
            plan.kind = ComputedDynamicArrayIterableDescriptorRenderPlanKind::ownership_join_blocked;
            return plan;
        case ComputedDynamicArrayIterableCleanupSequencePlanKind::cleanup_owner_unproven:
            plan.kind = ComputedDynamicArrayIterableDescriptorRenderPlanKind::cleanup_owner_unproven;
            return plan;
        case ComputedDynamicArrayIterableCleanupSequencePlanKind::cleanup_authorization_blocked:
            plan.kind = ComputedDynamicArrayIterableDescriptorRenderPlanKind::cleanup_authorization_blocked;
            return plan;
        case ComputedDynamicArrayIterableCleanupSequencePlanKind::loop_cleanup_sequence_planned:
            break;
    }

    if (plan.cleanup_owner_name.empty() || plan.descriptor_storage_name.empty()) {
        plan.kind = ComputedDynamicArrayIterableDescriptorRenderPlanKind::cleanup_owner_unproven;
        return plan;
    }

    auto const base_name = computed_dynamic_array_for_base_name(plan.cleanup_owner_name, state);
    auto prefix = "%" + base_name;
    plan.descriptor_value_name = prefix + ".descriptor";
    plan.data_pointer_name = prefix + ".data";
    plan.length_name = prefix + ".length";
    plan.capacity_name = prefix + ".capacity";
    plan.rendered_ir.push_back(
        emit_dynamic_array_descriptor_load(plan.descriptor_value_name, plan.descriptor_storage_name)
    );
    plan.rendered_ir.push_back(
        emit_dynamic_array_descriptor_field_projection(
            plan.data_pointer_name,
            plan.descriptor_value_name,
            DynamicArrayDescriptorField::data
        )
    );
    plan.rendered_ir.push_back(
        emit_dynamic_array_descriptor_field_projection(
            plan.length_name,
            plan.descriptor_value_name,
            DynamicArrayDescriptorField::length
        )
    );
    plan.rendered_ir.push_back(
        emit_dynamic_array_descriptor_field_projection(
            plan.capacity_name,
            plan.descriptor_value_name,
            DynamicArrayDescriptorField::capacity
        )
    );
    plan.descriptor_load_planned = true;
    plan.data_projection_planned = true;
    plan.length_projection_planned = true;
    plan.capacity_projection_planned = true;
    plan.kind = ComputedDynamicArrayIterableDescriptorRenderPlanKind::descriptor_render_planned;
    return plan;
}

auto computed_dynamic_array_iterable_descriptor_render_plan_report(
    ComputedDynamicArrayIterableDescriptorRenderPlan const& plan
) -> std::string {
    auto output = std::string {"computed DynamicArray descriptor render plan "};
    switch (plan.kind) {
        case ComputedDynamicArrayIterableDescriptorRenderPlanKind::not_computed_dynamic_array:
            output += "not computed dynamic array";
            return output;
        case ComputedDynamicArrayIterableDescriptorRenderPlanKind::unsupported_computed_shape:
            output += "unsupported computed shape";
            break;
        case ComputedDynamicArrayIterableDescriptorRenderPlanKind::ownership_join_blocked:
            output += "ownership join blocked";
            break;
        case ComputedDynamicArrayIterableDescriptorRenderPlanKind::cleanup_owner_unproven:
            output += "cleanup owner unproven";
            break;
        case ComputedDynamicArrayIterableDescriptorRenderPlanKind::cleanup_authorization_blocked:
            output += "cleanup authorization blocked";
            break;
        case ComputedDynamicArrayIterableDescriptorRenderPlanKind::descriptor_render_planned:
            output += "descriptor load projection planned";
            break;
    }
    if (!plan.source_type_name.empty()) {
        output += " source ";
        output += plan.source_type_name;
    }
    if (!plan.element_source_type_name.empty()) {
        output += " element ";
        output += plan.element_source_type_name;
    }
    if (!plan.cleanup_owner_name.empty()) {
        output += " owner ";
        output += plan.cleanup_owner_name;
    }
    if (!plan.descriptor_storage_name.empty()) {
        output += " descriptor ";
        output += plan.descriptor_storage_name;
    }
    if (!plan.descriptor_value_name.empty()) {
        output += " value ";
        output += plan.descriptor_value_name;
    }
    if (!plan.data_pointer_name.empty()) {
        output += " data ";
        output += plan.data_pointer_name;
    }
    if (!plan.length_name.empty()) {
        output += " length ";
        output += plan.length_name;
    }
    if (!plan.capacity_name.empty()) {
        output += " capacity ";
        output += plan.capacity_name;
    }
    output += plan.descriptor_load_planned ? " [descriptor load planned]" :
        " [descriptor load blocked]";
    output += plan.data_projection_planned ? " [data projection planned]" :
        " [data projection blocked]";
    output += plan.length_projection_planned ? " [length projection planned]" :
        " [length projection blocked]";
    output += plan.capacity_projection_planned ? " [capacity projection planned]" :
        " [capacity projection blocked]";
    if (plan.cleanup_sequence_plan.kind ==
        ComputedDynamicArrayIterableCleanupSequencePlanKind::cleanup_authorization_blocked) {
        output += " [cleanup authorization blocked]";
    }
    output += plan.render_enabled ? " [render enabled]" : " [render disabled]";
    output += " (metadata only)";
    return output;
}

auto plan_computed_dynamic_array_iterable_loop_control_render(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> ComputedDynamicArrayIterableLoopControlRenderPlan {
    auto plan = ComputedDynamicArrayIterableLoopControlRenderPlan {};
    plan.descriptor_render_plan = plan_computed_dynamic_array_iterable_descriptor_render(
        expression,
        context,
        state
    );
    plan.source_type_name = plan.descriptor_render_plan.source_type_name;
    plan.element_source_type_name = plan.descriptor_render_plan.element_source_type_name;
    plan.cleanup_owner_name = plan.descriptor_render_plan.cleanup_owner_name;
    plan.render_enabled = false;

    switch (plan.descriptor_render_plan.kind) {
        case ComputedDynamicArrayIterableDescriptorRenderPlanKind::not_computed_dynamic_array:
            plan.kind = ComputedDynamicArrayIterableLoopControlRenderPlanKind::not_computed_dynamic_array;
            return plan;
        case ComputedDynamicArrayIterableDescriptorRenderPlanKind::unsupported_computed_shape:
            plan.kind = ComputedDynamicArrayIterableLoopControlRenderPlanKind::unsupported_computed_shape;
            return plan;
        case ComputedDynamicArrayIterableDescriptorRenderPlanKind::ownership_join_blocked:
            plan.kind = ComputedDynamicArrayIterableLoopControlRenderPlanKind::ownership_join_blocked;
            return plan;
        case ComputedDynamicArrayIterableDescriptorRenderPlanKind::cleanup_owner_unproven:
            plan.kind = ComputedDynamicArrayIterableLoopControlRenderPlanKind::cleanup_owner_unproven;
            return plan;
        case ComputedDynamicArrayIterableDescriptorRenderPlanKind::cleanup_authorization_blocked:
            plan.kind = ComputedDynamicArrayIterableLoopControlRenderPlanKind::cleanup_authorization_blocked;
            return plan;
        case ComputedDynamicArrayIterableDescriptorRenderPlanKind::descriptor_render_planned:
            break;
    }

    if (plan.cleanup_owner_name.empty() || plan.descriptor_render_plan.length_name.empty()) {
        plan.kind = ComputedDynamicArrayIterableLoopControlRenderPlanKind::cleanup_owner_unproven;
        return plan;
    }

    auto const block_prefix = computed_dynamic_array_for_base_name(plan.cleanup_owner_name, state);
    auto prefix = "%" + block_prefix;
    plan.condition_block_name = block_prefix + ".condition";
    plan.body_block_name = block_prefix + ".body";
    plan.continue_block_name = block_prefix + ".continue";
    plan.exit_block_name = block_prefix + ".exit";
    plan.incoming_block_name = state.current_block;
    plan.index_name = prefix + ".index";
    plan.next_index_name = prefix + ".next.index";
    plan.bounds_check_name = prefix + ".more";

    plan.rendered_ir.push_back("  br label %" + plan.condition_block_name + "\n");
    plan.rendered_ir.push_back(plan.condition_block_name + ":\n");
    plan.rendered_ir.push_back(
        "  " + plan.index_name + " = phi i64 [ 0, %" + plan.incoming_block_name + " ], [ " +
        plan.next_index_name +
        ", %" + plan.continue_block_name + " ]\n"
    );
    plan.rendered_ir.push_back(
        emit_dynamic_array_bounds_check(
            plan.bounds_check_name,
            plan.index_name,
            plan.descriptor_render_plan.length_name,
            DynamicArrayBoundsCheckKind::index_within_length
        )
    );
    plan.rendered_ir.push_back(
        "  br i1 " + plan.bounds_check_name + ", label %" + plan.body_block_name +
        ", label %" + plan.exit_block_name + "\n"
    );
    plan.entry_branch_planned = true;
    plan.index_phi_planned = true;
    plan.bounds_check_planned = true;
    plan.conditional_branch_planned = true;
    plan.kind = ComputedDynamicArrayIterableLoopControlRenderPlanKind::loop_control_render_planned;
    return plan;
}

auto computed_dynamic_array_iterable_loop_control_render_plan_report(
    ComputedDynamicArrayIterableLoopControlRenderPlan const& plan
) -> std::string {
    auto output = std::string {"computed DynamicArray loop control render plan "};
    switch (plan.kind) {
        case ComputedDynamicArrayIterableLoopControlRenderPlanKind::not_computed_dynamic_array:
            output += "not computed dynamic array";
            return output;
        case ComputedDynamicArrayIterableLoopControlRenderPlanKind::unsupported_computed_shape:
            output += "unsupported computed shape";
            break;
        case ComputedDynamicArrayIterableLoopControlRenderPlanKind::ownership_join_blocked:
            output += "ownership join blocked";
            break;
        case ComputedDynamicArrayIterableLoopControlRenderPlanKind::cleanup_owner_unproven:
            output += "cleanup owner unproven";
            break;
        case ComputedDynamicArrayIterableLoopControlRenderPlanKind::cleanup_authorization_blocked:
            output += "cleanup authorization blocked";
            break;
        case ComputedDynamicArrayIterableLoopControlRenderPlanKind::loop_control_render_planned:
            output += "loop control render planned";
            break;
    }
    if (!plan.source_type_name.empty()) {
        output += " source ";
        output += plan.source_type_name;
    }
    if (!plan.element_source_type_name.empty()) {
        output += " element ";
        output += plan.element_source_type_name;
    }
    if (!plan.cleanup_owner_name.empty()) {
        output += " owner ";
        output += plan.cleanup_owner_name;
    }
    if (!plan.condition_block_name.empty()) {
        output += " condition ";
        output += plan.condition_block_name;
    }
    if (!plan.body_block_name.empty()) {
        output += " body ";
        output += plan.body_block_name;
    }
    if (!plan.continue_block_name.empty()) {
        output += " continue ";
        output += plan.continue_block_name;
    }
    if (!plan.exit_block_name.empty()) {
        output += " exit ";
        output += plan.exit_block_name;
    }
    if (!plan.index_name.empty()) {
        output += " index ";
        output += plan.index_name;
    }
    if (!plan.bounds_check_name.empty()) {
        output += " bounds ";
        output += plan.bounds_check_name;
    }
    output += plan.entry_branch_planned ? " [entry branch planned]" :
        " [entry branch blocked]";
    output += plan.index_phi_planned ? " [index phi planned]" : " [index phi blocked]";
    output += plan.bounds_check_planned ? " [bounds check planned]" :
        " [bounds check blocked]";
    output += plan.conditional_branch_planned ? " [conditional branch planned]" :
        " [conditional branch blocked]";
    if (plan.descriptor_render_plan.kind ==
        ComputedDynamicArrayIterableDescriptorRenderPlanKind::cleanup_authorization_blocked) {
        output += " [cleanup authorization blocked]";
    }
    output += plan.render_enabled ? " [render enabled]" : " [render disabled]";
    output += " (metadata only)";
    return output;
}

auto plan_computed_dynamic_array_iterable_element_address_render(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> ComputedDynamicArrayIterableElementAddressRenderPlan {
    auto plan = ComputedDynamicArrayIterableElementAddressRenderPlan {};
    plan.loop_control_render_plan = plan_computed_dynamic_array_iterable_loop_control_render(
        expression,
        context,
        state
    );
    plan.source_type_name = plan.loop_control_render_plan.source_type_name;
    plan.element_source_type_name = plan.loop_control_render_plan.element_source_type_name;
    plan.cleanup_owner_name = plan.loop_control_render_plan.cleanup_owner_name;
    plan.data_pointer_name = plan.loop_control_render_plan.descriptor_render_plan.data_pointer_name;
    plan.index_name = plan.loop_control_render_plan.index_name;
    plan.render_enabled = false;

    switch (plan.loop_control_render_plan.kind) {
        case ComputedDynamicArrayIterableLoopControlRenderPlanKind::not_computed_dynamic_array:
            plan.kind = ComputedDynamicArrayIterableElementAddressRenderPlanKind::not_computed_dynamic_array;
            return plan;
        case ComputedDynamicArrayIterableLoopControlRenderPlanKind::unsupported_computed_shape:
            plan.kind = ComputedDynamicArrayIterableElementAddressRenderPlanKind::unsupported_computed_shape;
            return plan;
        case ComputedDynamicArrayIterableLoopControlRenderPlanKind::ownership_join_blocked:
            plan.kind = ComputedDynamicArrayIterableElementAddressRenderPlanKind::ownership_join_blocked;
            return plan;
        case ComputedDynamicArrayIterableLoopControlRenderPlanKind::cleanup_owner_unproven:
            plan.kind = ComputedDynamicArrayIterableElementAddressRenderPlanKind::cleanup_owner_unproven;
            return plan;
        case ComputedDynamicArrayIterableLoopControlRenderPlanKind::cleanup_authorization_blocked:
            plan.kind = ComputedDynamicArrayIterableElementAddressRenderPlanKind::cleanup_authorization_blocked;
            return plan;
        case ComputedDynamicArrayIterableLoopControlRenderPlanKind::loop_control_render_planned:
            break;
    }

    auto element_llvm_type = llvm_type_for_source_type_name(plan.element_source_type_name, context);
    if (!element_llvm_type.has_value()) {
        plan.kind = ComputedDynamicArrayIterableElementAddressRenderPlanKind::element_type_unlowerable;
        return plan;
    }

    if (plan.cleanup_owner_name.empty() || plan.data_pointer_name.empty() || plan.index_name.empty()) {
        plan.kind = ComputedDynamicArrayIterableElementAddressRenderPlanKind::cleanup_owner_unproven;
        return plan;
    }

    auto const base_name = computed_dynamic_array_for_base_name(plan.cleanup_owner_name, state);
    plan.element_llvm_type_name = *element_llvm_type;
    plan.element_address_name = "%" + base_name + ".element.addr";
    auto descriptor_cleanup_plan = DynamicArrayDescriptorCleanupPlan {
        .owner_name = plan.cleanup_owner_name,
        .source_type_name = plan.source_type_name,
        .element_source_type_name = plan.element_source_type_name,
        .element_llvm_type = plan.element_llvm_type_name,
    };
    plan.rendered_ir.push_back(
        emit_dynamic_array_element_address(
            descriptor_cleanup_plan,
            plan.element_address_name,
            plan.data_pointer_name,
            plan.index_name
        )
    );
    plan.data_pointer_available = true;
    plan.index_available = true;
    plan.element_address_planned = true;
    plan.kind = ComputedDynamicArrayIterableElementAddressRenderPlanKind::element_address_render_planned;
    return plan;
}

auto computed_dynamic_array_iterable_element_address_render_plan_report(
    ComputedDynamicArrayIterableElementAddressRenderPlan const& plan
) -> std::string {
    auto output = std::string {"computed DynamicArray element address render plan "};
    switch (plan.kind) {
        case ComputedDynamicArrayIterableElementAddressRenderPlanKind::not_computed_dynamic_array:
            output += "not computed dynamic array";
            return output;
        case ComputedDynamicArrayIterableElementAddressRenderPlanKind::unsupported_computed_shape:
            output += "unsupported computed shape";
            break;
        case ComputedDynamicArrayIterableElementAddressRenderPlanKind::ownership_join_blocked:
            output += "ownership join blocked";
            break;
        case ComputedDynamicArrayIterableElementAddressRenderPlanKind::cleanup_owner_unproven:
            output += "cleanup owner unproven";
            break;
        case ComputedDynamicArrayIterableElementAddressRenderPlanKind::cleanup_authorization_blocked:
            output += "cleanup authorization blocked";
            break;
        case ComputedDynamicArrayIterableElementAddressRenderPlanKind::element_type_unlowerable:
            output += "element type unlowerable";
            break;
        case ComputedDynamicArrayIterableElementAddressRenderPlanKind::element_address_render_planned:
            output += "element address render planned";
            break;
    }
    if (!plan.source_type_name.empty()) {
        output += " source ";
        output += plan.source_type_name;
    }
    if (!plan.element_source_type_name.empty()) {
        output += " element ";
        output += plan.element_source_type_name;
    }
    if (!plan.element_llvm_type_name.empty()) {
        output += " lowers-to ";
        output += plan.element_llvm_type_name;
    }
    if (!plan.cleanup_owner_name.empty()) {
        output += " owner ";
        output += plan.cleanup_owner_name;
    }
    if (!plan.data_pointer_name.empty()) {
        output += " data ";
        output += plan.data_pointer_name;
    }
    if (!plan.index_name.empty()) {
        output += " index ";
        output += plan.index_name;
    }
    if (!plan.element_address_name.empty()) {
        output += " address ";
        output += plan.element_address_name;
    }
    output += plan.data_pointer_available ? " [data pointer available]" :
        " [data pointer blocked]";
    output += plan.index_available ? " [index available]" : " [index blocked]";
    output += plan.element_address_planned ? " [element address planned]" :
        " [element address blocked]";
    if (plan.loop_control_render_plan.kind ==
        ComputedDynamicArrayIterableLoopControlRenderPlanKind::cleanup_authorization_blocked) {
        output += " [cleanup authorization blocked]";
    }
    output += plan.render_enabled ? " [render enabled]" : " [render disabled]";
    output += " (metadata only)";
    return output;
}

auto plan_computed_dynamic_array_iterable_element_load_render(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> ComputedDynamicArrayIterableElementLoadRenderPlan {
    auto plan = ComputedDynamicArrayIterableElementLoadRenderPlan {};
    plan.element_address_render_plan = plan_computed_dynamic_array_iterable_element_address_render(
        expression,
        context,
        state
    );
    plan.source_type_name = plan.element_address_render_plan.source_type_name;
    plan.element_source_type_name = plan.element_address_render_plan.element_source_type_name;
    plan.element_llvm_type_name = plan.element_address_render_plan.element_llvm_type_name;
    plan.cleanup_owner_name = plan.element_address_render_plan.cleanup_owner_name;
    plan.element_address_name = plan.element_address_render_plan.element_address_name;
    plan.render_enabled = false;

    switch (plan.element_address_render_plan.kind) {
        case ComputedDynamicArrayIterableElementAddressRenderPlanKind::not_computed_dynamic_array:
            plan.kind = ComputedDynamicArrayIterableElementLoadRenderPlanKind::not_computed_dynamic_array;
            return plan;
        case ComputedDynamicArrayIterableElementAddressRenderPlanKind::unsupported_computed_shape:
            plan.kind = ComputedDynamicArrayIterableElementLoadRenderPlanKind::unsupported_computed_shape;
            return plan;
        case ComputedDynamicArrayIterableElementAddressRenderPlanKind::ownership_join_blocked:
            plan.kind = ComputedDynamicArrayIterableElementLoadRenderPlanKind::ownership_join_blocked;
            return plan;
        case ComputedDynamicArrayIterableElementAddressRenderPlanKind::cleanup_owner_unproven:
            plan.kind = ComputedDynamicArrayIterableElementLoadRenderPlanKind::cleanup_owner_unproven;
            return plan;
        case ComputedDynamicArrayIterableElementAddressRenderPlanKind::cleanup_authorization_blocked:
            plan.kind = ComputedDynamicArrayIterableElementLoadRenderPlanKind::cleanup_authorization_blocked;
            return plan;
        case ComputedDynamicArrayIterableElementAddressRenderPlanKind::element_type_unlowerable:
            plan.kind = ComputedDynamicArrayIterableElementLoadRenderPlanKind::element_type_unlowerable;
            return plan;
        case ComputedDynamicArrayIterableElementAddressRenderPlanKind::element_address_render_planned:
            break;
    }

    if (plan.element_llvm_type_name.empty() || plan.element_address_name.empty()) {
        plan.kind = ComputedDynamicArrayIterableElementLoadRenderPlanKind::element_address_unplanned;
        return plan;
    }

    auto const base_name = computed_dynamic_array_for_base_name(plan.cleanup_owner_name, state);
    plan.item_value_name = "%" + base_name + ".item";
    auto construction_plan = DynamicArrayConstructionPlan {
        .source_type_name = plan.source_type_name,
        .element_source_type_name = plan.element_source_type_name,
        .element_llvm_type = plan.element_llvm_type_name,
    };
    plan.rendered_ir.push_back(
        emit_dynamic_array_element_load(
            construction_plan,
            plan.item_value_name,
            plan.element_address_name
        )
    );
    plan.element_address_available = true;
    plan.item_value_planned = true;
    plan.kind = ComputedDynamicArrayIterableElementLoadRenderPlanKind::element_load_render_planned;
    return plan;
}

auto computed_dynamic_array_iterable_element_load_render_plan_report(
    ComputedDynamicArrayIterableElementLoadRenderPlan const& plan
) -> std::string {
    auto output = std::string {"computed DynamicArray element load render plan "};
    switch (plan.kind) {
        case ComputedDynamicArrayIterableElementLoadRenderPlanKind::not_computed_dynamic_array:
            output += "not computed dynamic array";
            return output;
        case ComputedDynamicArrayIterableElementLoadRenderPlanKind::unsupported_computed_shape:
            output += "unsupported computed shape";
            break;
        case ComputedDynamicArrayIterableElementLoadRenderPlanKind::ownership_join_blocked:
            output += "ownership join blocked";
            break;
        case ComputedDynamicArrayIterableElementLoadRenderPlanKind::cleanup_owner_unproven:
            output += "cleanup owner unproven";
            break;
        case ComputedDynamicArrayIterableElementLoadRenderPlanKind::cleanup_authorization_blocked:
            output += "cleanup authorization blocked";
            break;
        case ComputedDynamicArrayIterableElementLoadRenderPlanKind::element_type_unlowerable:
            output += "element type unlowerable";
            break;
        case ComputedDynamicArrayIterableElementLoadRenderPlanKind::element_address_unplanned:
            output += "element address unplanned";
            break;
        case ComputedDynamicArrayIterableElementLoadRenderPlanKind::element_load_render_planned:
            output += "element load render planned";
            break;
    }
    if (!plan.source_type_name.empty()) {
        output += " source ";
        output += plan.source_type_name;
    }
    if (!plan.element_source_type_name.empty()) {
        output += " element ";
        output += plan.element_source_type_name;
    }
    if (!plan.element_llvm_type_name.empty()) {
        output += " lowers-to ";
        output += plan.element_llvm_type_name;
    }
    if (!plan.cleanup_owner_name.empty()) {
        output += " owner ";
        output += plan.cleanup_owner_name;
    }
    if (!plan.element_address_name.empty()) {
        output += " address ";
        output += plan.element_address_name;
    }
    if (!plan.item_value_name.empty()) {
        output += " item ";
        output += plan.item_value_name;
    }
    output += plan.element_address_available ? " [element address available]" :
        " [element address blocked]";
    output += plan.item_value_planned ? " [item value planned]" : " [item value blocked]";
    if (plan.element_address_render_plan.kind ==
        ComputedDynamicArrayIterableElementAddressRenderPlanKind::cleanup_authorization_blocked) {
        output += " [cleanup authorization blocked]";
    }
    output += plan.render_enabled ? " [render enabled]" : " [render disabled]";
    output += " (metadata only)";
    return output;
}

auto plan_computed_dynamic_array_iterable_loop_continue_render(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> ComputedDynamicArrayIterableLoopContinueRenderPlan {
    auto plan = ComputedDynamicArrayIterableLoopContinueRenderPlan {};
    plan.element_load_render_plan = plan_computed_dynamic_array_iterable_element_load_render(
        expression,
        context,
        state
    );
    plan.source_type_name = plan.element_load_render_plan.source_type_name;
    plan.element_source_type_name = plan.element_load_render_plan.element_source_type_name;
    plan.cleanup_owner_name = plan.element_load_render_plan.cleanup_owner_name;
    plan.continue_block_name =
        plan.element_load_render_plan.element_address_render_plan.loop_control_render_plan.continue_block_name;
    plan.condition_block_name =
        plan.element_load_render_plan.element_address_render_plan.loop_control_render_plan.condition_block_name;
    plan.index_name = plan.element_load_render_plan.element_address_render_plan.loop_control_render_plan.index_name;
    plan.next_index_name =
        plan.element_load_render_plan.element_address_render_plan.loop_control_render_plan.next_index_name;
    plan.render_enabled = false;

    switch (plan.element_load_render_plan.kind) {
        case ComputedDynamicArrayIterableElementLoadRenderPlanKind::not_computed_dynamic_array:
            plan.kind = ComputedDynamicArrayIterableLoopContinueRenderPlanKind::not_computed_dynamic_array;
            return plan;
        case ComputedDynamicArrayIterableElementLoadRenderPlanKind::unsupported_computed_shape:
            plan.kind = ComputedDynamicArrayIterableLoopContinueRenderPlanKind::unsupported_computed_shape;
            return plan;
        case ComputedDynamicArrayIterableElementLoadRenderPlanKind::ownership_join_blocked:
            plan.kind = ComputedDynamicArrayIterableLoopContinueRenderPlanKind::ownership_join_blocked;
            return plan;
        case ComputedDynamicArrayIterableElementLoadRenderPlanKind::cleanup_owner_unproven:
            plan.kind = ComputedDynamicArrayIterableLoopContinueRenderPlanKind::cleanup_owner_unproven;
            return plan;
        case ComputedDynamicArrayIterableElementLoadRenderPlanKind::cleanup_authorization_blocked:
            plan.kind = ComputedDynamicArrayIterableLoopContinueRenderPlanKind::cleanup_authorization_blocked;
            return plan;
        case ComputedDynamicArrayIterableElementLoadRenderPlanKind::element_type_unlowerable:
            plan.kind = ComputedDynamicArrayIterableLoopContinueRenderPlanKind::element_type_unlowerable;
            return plan;
        case ComputedDynamicArrayIterableElementLoadRenderPlanKind::element_address_unplanned:
            plan.kind = ComputedDynamicArrayIterableLoopContinueRenderPlanKind::element_address_unplanned;
            return plan;
        case ComputedDynamicArrayIterableElementLoadRenderPlanKind::element_load_render_planned:
            break;
    }

    if (plan.continue_block_name.empty() || plan.condition_block_name.empty() ||
        plan.index_name.empty() || plan.next_index_name.empty()) {
        plan.kind = ComputedDynamicArrayIterableLoopContinueRenderPlanKind::element_load_unplanned;
        return plan;
    }

    plan.rendered_ir.push_back(plan.continue_block_name + ":\n");
    plan.rendered_ir.push_back(
        "  " + plan.next_index_name + " = add i64 " + plan.index_name + ", 1\n"
    );
    plan.rendered_ir.push_back("  br label %" + plan.condition_block_name + "\n");
    plan.continue_block_planned = true;
    plan.next_index_planned = true;
    plan.backedge_branch_planned = true;
    plan.kind = ComputedDynamicArrayIterableLoopContinueRenderPlanKind::loop_continue_render_planned;
    return plan;
}

auto computed_dynamic_array_iterable_loop_continue_render_plan_report(
    ComputedDynamicArrayIterableLoopContinueRenderPlan const& plan
) -> std::string {
    auto output = std::string {"computed DynamicArray loop continue render plan "};
    switch (plan.kind) {
        case ComputedDynamicArrayIterableLoopContinueRenderPlanKind::not_computed_dynamic_array:
            output += "not computed dynamic array";
            return output;
        case ComputedDynamicArrayIterableLoopContinueRenderPlanKind::unsupported_computed_shape:
            output += "unsupported computed shape";
            break;
        case ComputedDynamicArrayIterableLoopContinueRenderPlanKind::ownership_join_blocked:
            output += "ownership join blocked";
            break;
        case ComputedDynamicArrayIterableLoopContinueRenderPlanKind::cleanup_owner_unproven:
            output += "cleanup owner unproven";
            break;
        case ComputedDynamicArrayIterableLoopContinueRenderPlanKind::cleanup_authorization_blocked:
            output += "cleanup authorization blocked";
            break;
        case ComputedDynamicArrayIterableLoopContinueRenderPlanKind::element_type_unlowerable:
            output += "element type unlowerable";
            break;
        case ComputedDynamicArrayIterableLoopContinueRenderPlanKind::element_address_unplanned:
            output += "element address unplanned";
            break;
        case ComputedDynamicArrayIterableLoopContinueRenderPlanKind::element_load_unplanned:
            output += "element load unplanned";
            break;
        case ComputedDynamicArrayIterableLoopContinueRenderPlanKind::loop_continue_render_planned:
            output += "loop continue render planned";
            break;
    }
    if (!plan.source_type_name.empty()) {
        output += " source ";
        output += plan.source_type_name;
    }
    if (!plan.element_source_type_name.empty()) {
        output += " element ";
        output += plan.element_source_type_name;
    }
    if (!plan.cleanup_owner_name.empty()) {
        output += " owner ";
        output += plan.cleanup_owner_name;
    }
    if (!plan.continue_block_name.empty()) {
        output += " continue ";
        output += plan.continue_block_name;
    }
    if (!plan.condition_block_name.empty()) {
        output += " condition ";
        output += plan.condition_block_name;
    }
    if (!plan.index_name.empty()) {
        output += " index ";
        output += plan.index_name;
    }
    if (!plan.next_index_name.empty()) {
        output += " next-index ";
        output += plan.next_index_name;
    }
    output += plan.continue_block_planned ? " [continue block planned]" :
        " [continue block blocked]";
    output += plan.next_index_planned ? " [next index planned]" : " [next index blocked]";
    output += plan.backedge_branch_planned ? " [backedge branch planned]" :
        " [backedge branch blocked]";
    if (plan.element_load_render_plan.kind ==
        ComputedDynamicArrayIterableElementLoadRenderPlanKind::cleanup_authorization_blocked) {
        output += " [cleanup authorization blocked]";
    }
    output += plan.render_enabled ? " [render enabled]" : " [render disabled]";
    output += " (metadata only)";
    return output;
}

auto plan_computed_dynamic_array_iterable_loop_render_sequence(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> ComputedDynamicArrayIterableLoopRenderSequencePlan {
    auto plan = ComputedDynamicArrayIterableLoopRenderSequencePlan {};
    plan.loop_continue_render_plan = plan_computed_dynamic_array_iterable_loop_continue_render(
        expression,
        context,
        state
    );
    plan.source_type_name = plan.loop_continue_render_plan.source_type_name;
    plan.element_source_type_name = plan.loop_continue_render_plan.element_source_type_name;
    plan.cleanup_owner_name = plan.loop_continue_render_plan.cleanup_owner_name;
    auto const& element_load_plan = plan.loop_continue_render_plan.element_load_render_plan;
    auto const& element_address_plan = element_load_plan.element_address_render_plan;
    auto const& loop_control_plan = element_address_plan.loop_control_render_plan;
    auto const& descriptor_plan = loop_control_plan.descriptor_render_plan;
    plan.body_block_name = loop_control_plan.body_block_name;
    plan.render_enabled = false;

    switch (plan.loop_continue_render_plan.kind) {
        case ComputedDynamicArrayIterableLoopContinueRenderPlanKind::not_computed_dynamic_array:
            plan.kind = ComputedDynamicArrayIterableLoopRenderSequencePlanKind::not_computed_dynamic_array;
            return plan;
        case ComputedDynamicArrayIterableLoopContinueRenderPlanKind::unsupported_computed_shape:
            plan.kind = ComputedDynamicArrayIterableLoopRenderSequencePlanKind::unsupported_computed_shape;
            return plan;
        case ComputedDynamicArrayIterableLoopContinueRenderPlanKind::ownership_join_blocked:
            plan.kind = ComputedDynamicArrayIterableLoopRenderSequencePlanKind::ownership_join_blocked;
            return plan;
        case ComputedDynamicArrayIterableLoopContinueRenderPlanKind::cleanup_owner_unproven:
            plan.kind = ComputedDynamicArrayIterableLoopRenderSequencePlanKind::cleanup_owner_unproven;
            return plan;
        case ComputedDynamicArrayIterableLoopContinueRenderPlanKind::cleanup_authorization_blocked:
            plan.kind = ComputedDynamicArrayIterableLoopRenderSequencePlanKind::cleanup_authorization_blocked;
            return plan;
        case ComputedDynamicArrayIterableLoopContinueRenderPlanKind::element_type_unlowerable:
            plan.kind = ComputedDynamicArrayIterableLoopRenderSequencePlanKind::element_type_unlowerable;
            return plan;
        case ComputedDynamicArrayIterableLoopContinueRenderPlanKind::element_address_unplanned:
            plan.kind = ComputedDynamicArrayIterableLoopRenderSequencePlanKind::element_address_unplanned;
            return plan;
        case ComputedDynamicArrayIterableLoopContinueRenderPlanKind::element_load_unplanned:
            plan.kind = ComputedDynamicArrayIterableLoopRenderSequencePlanKind::element_load_unplanned;
            return plan;
        case ComputedDynamicArrayIterableLoopContinueRenderPlanKind::loop_continue_render_planned:
            break;
    }

    if (plan.body_block_name.empty() || descriptor_plan.rendered_ir.empty() ||
        loop_control_plan.rendered_ir.empty() || element_address_plan.rendered_ir.empty() ||
        element_load_plan.rendered_ir.empty() || plan.loop_continue_render_plan.rendered_ir.empty()) {
        plan.kind = ComputedDynamicArrayIterableLoopRenderSequencePlanKind::loop_continue_unplanned;
        return plan;
    }

    plan.rendered_ir.insert(
        plan.rendered_ir.end(),
        descriptor_plan.rendered_ir.begin(),
        descriptor_plan.rendered_ir.end()
    );
    plan.rendered_ir.insert(
        plan.rendered_ir.end(),
        loop_control_plan.rendered_ir.begin(),
        loop_control_plan.rendered_ir.end()
    );
    plan.rendered_ir.push_back(plan.body_block_name + ":\n");
    plan.rendered_ir.insert(
        plan.rendered_ir.end(),
        element_address_plan.rendered_ir.begin(),
        element_address_plan.rendered_ir.end()
    );
    plan.rendered_ir.insert(
        plan.rendered_ir.end(),
        element_load_plan.rendered_ir.begin(),
        element_load_plan.rendered_ir.end()
    );
    plan.rendered_ir.insert(
        plan.rendered_ir.end(),
        plan.loop_continue_render_plan.rendered_ir.begin(),
        plan.loop_continue_render_plan.rendered_ir.end()
    );

    plan.descriptor_render_planned = descriptor_plan.descriptor_load_planned &&
        descriptor_plan.data_projection_planned && descriptor_plan.length_projection_planned &&
        descriptor_plan.capacity_projection_planned;
    plan.loop_control_render_planned = loop_control_plan.entry_branch_planned &&
        loop_control_plan.index_phi_planned && loop_control_plan.bounds_check_planned &&
        loop_control_plan.conditional_branch_planned;
    plan.body_block_planned = true;
    plan.element_address_render_planned = element_address_plan.element_address_planned;
    plan.element_load_render_planned = element_load_plan.item_value_planned;
    plan.loop_continue_render_planned = plan.loop_continue_render_plan.continue_block_planned &&
        plan.loop_continue_render_plan.next_index_planned &&
        plan.loop_continue_render_plan.backedge_branch_planned;
    plan.kind = ComputedDynamicArrayIterableLoopRenderSequencePlanKind::loop_render_sequence_planned;
    return plan;
}

auto computed_dynamic_array_iterable_loop_render_sequence_plan_report(
    ComputedDynamicArrayIterableLoopRenderSequencePlan const& plan
) -> std::string {
    auto output = std::string {"computed DynamicArray loop render sequence plan "};
    switch (plan.kind) {
        case ComputedDynamicArrayIterableLoopRenderSequencePlanKind::not_computed_dynamic_array:
            output += "not computed dynamic array";
            return output;
        case ComputedDynamicArrayIterableLoopRenderSequencePlanKind::unsupported_computed_shape:
            output += "unsupported computed shape";
            break;
        case ComputedDynamicArrayIterableLoopRenderSequencePlanKind::ownership_join_blocked:
            output += "ownership join blocked";
            break;
        case ComputedDynamicArrayIterableLoopRenderSequencePlanKind::cleanup_owner_unproven:
            output += "cleanup owner unproven";
            break;
        case ComputedDynamicArrayIterableLoopRenderSequencePlanKind::cleanup_authorization_blocked:
            output += "cleanup authorization blocked";
            break;
        case ComputedDynamicArrayIterableLoopRenderSequencePlanKind::element_type_unlowerable:
            output += "element type unlowerable";
            break;
        case ComputedDynamicArrayIterableLoopRenderSequencePlanKind::element_address_unplanned:
            output += "element address unplanned";
            break;
        case ComputedDynamicArrayIterableLoopRenderSequencePlanKind::element_load_unplanned:
            output += "element load unplanned";
            break;
        case ComputedDynamicArrayIterableLoopRenderSequencePlanKind::loop_continue_unplanned:
            output += "loop continue unplanned";
            break;
        case ComputedDynamicArrayIterableLoopRenderSequencePlanKind::loop_render_sequence_planned:
            output += "loop render sequence planned";
            break;
    }
    if (!plan.source_type_name.empty()) {
        output += " source ";
        output += plan.source_type_name;
    }
    if (!plan.element_source_type_name.empty()) {
        output += " element ";
        output += plan.element_source_type_name;
    }
    if (!plan.cleanup_owner_name.empty()) {
        output += " owner ";
        output += plan.cleanup_owner_name;
    }
    if (!plan.body_block_name.empty()) {
        output += " body ";
        output += plan.body_block_name;
    }
    output += plan.descriptor_render_planned ? " [descriptor render planned]" :
        " [descriptor render blocked]";
    output += plan.loop_control_render_planned ? " [loop control planned]" :
        " [loop control blocked]";
    output += plan.body_block_planned ? " [body block planned]" : " [body block blocked]";
    output += plan.element_address_render_planned ? " [element address planned]" :
        " [element address blocked]";
    output += plan.element_load_render_planned ? " [element load planned]" :
        " [element load blocked]";
    output += plan.loop_continue_render_planned ? " [loop continue planned]" :
        " [loop continue blocked]";
    if (plan.loop_continue_render_plan.kind ==
        ComputedDynamicArrayIterableLoopContinueRenderPlanKind::cleanup_authorization_blocked) {
        output += " [cleanup authorization blocked]";
    }
    output += plan.render_enabled ? " [render enabled]" : " [render disabled]";
    output += " (metadata only)";
    return output;
}

auto plan_computed_dynamic_array_iterable_loop_exit_cleanup(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> ComputedDynamicArrayIterableLoopExitCleanupPlan {
    auto plan = ComputedDynamicArrayIterableLoopExitCleanupPlan {};
    plan.loop_render_sequence_plan = plan_computed_dynamic_array_iterable_loop_render_sequence(
        expression,
        context,
        state
    );
    plan.source_type_name = plan.loop_render_sequence_plan.source_type_name;
    plan.element_source_type_name = plan.loop_render_sequence_plan.element_source_type_name;
    plan.cleanup_owner_name = plan.loop_render_sequence_plan.cleanup_owner_name;
    auto const& loop_continue_plan = plan.loop_render_sequence_plan.loop_continue_render_plan;
    auto const& loop_control_plan =
        loop_continue_plan.element_load_render_plan.element_address_render_plan.loop_control_render_plan;
    auto const& cleanup_sequence_plan =
        loop_control_plan.descriptor_render_plan.cleanup_sequence_plan;
    plan.exit_block_name = loop_control_plan.exit_block_name;
    plan.loop_entry_cleanup_owner_name = cleanup_sequence_plan.loop_entry_cleanup_owner_name;
    plan.loop_exit_cleanup_owner_name = cleanup_sequence_plan.loop_exit_cleanup_owner_name;
    plan.cleanup_sequence_enabled = false;
    plan.render_enabled = false;

    switch (plan.loop_render_sequence_plan.kind) {
        case ComputedDynamicArrayIterableLoopRenderSequencePlanKind::not_computed_dynamic_array:
            plan.kind = ComputedDynamicArrayIterableLoopExitCleanupPlanKind::not_computed_dynamic_array;
            return plan;
        case ComputedDynamicArrayIterableLoopRenderSequencePlanKind::unsupported_computed_shape:
            plan.kind = ComputedDynamicArrayIterableLoopExitCleanupPlanKind::unsupported_computed_shape;
            return plan;
        case ComputedDynamicArrayIterableLoopRenderSequencePlanKind::ownership_join_blocked:
            plan.kind = ComputedDynamicArrayIterableLoopExitCleanupPlanKind::ownership_join_blocked;
            return plan;
        case ComputedDynamicArrayIterableLoopRenderSequencePlanKind::cleanup_owner_unproven:
            plan.kind = ComputedDynamicArrayIterableLoopExitCleanupPlanKind::cleanup_owner_unproven;
            return plan;
        case ComputedDynamicArrayIterableLoopRenderSequencePlanKind::cleanup_authorization_blocked:
            plan.kind = ComputedDynamicArrayIterableLoopExitCleanupPlanKind::cleanup_authorization_blocked;
            return plan;
        case ComputedDynamicArrayIterableLoopRenderSequencePlanKind::element_type_unlowerable:
            plan.kind = ComputedDynamicArrayIterableLoopExitCleanupPlanKind::element_type_unlowerable;
            return plan;
        case ComputedDynamicArrayIterableLoopRenderSequencePlanKind::element_address_unplanned:
            plan.kind = ComputedDynamicArrayIterableLoopExitCleanupPlanKind::element_address_unplanned;
            return plan;
        case ComputedDynamicArrayIterableLoopRenderSequencePlanKind::element_load_unplanned:
            plan.kind = ComputedDynamicArrayIterableLoopExitCleanupPlanKind::element_load_unplanned;
            return plan;
        case ComputedDynamicArrayIterableLoopRenderSequencePlanKind::loop_continue_unplanned:
            plan.kind = ComputedDynamicArrayIterableLoopExitCleanupPlanKind::loop_continue_unplanned;
            return plan;
        case ComputedDynamicArrayIterableLoopRenderSequencePlanKind::loop_render_sequence_planned:
            break;
    }

    if (plan.exit_block_name.empty() || plan.loop_entry_cleanup_owner_name.empty() ||
        plan.loop_exit_cleanup_owner_name.empty() ||
        !cleanup_sequence_plan.function_cleanup_resumes_after_loop) {
        plan.kind = ComputedDynamicArrayIterableLoopExitCleanupPlanKind::loop_render_sequence_unplanned;
        return plan;
    }

    auto const operation_base_name = computed_dynamic_array_for_base_name(plan.cleanup_owner_name, state);
    plan.cleanup_resumption_operation_name = operation_base_name + ".cleanup.resume";
    plan.rendered_ir.push_back(plan.exit_block_name + ":\n");
    plan.rendered_ir.push_back(render_computed_dynamic_array_cleanup_state_handoff(
        ComputedDynamicArrayCleanupStateHandoff {
            .kind = ComputedDynamicArrayCleanupStateHandoffKind::resume,
            .operation_name = plan.cleanup_resumption_operation_name,
            .source_owner_name = plan.loop_entry_cleanup_owner_name,
            .target_owner_name = plan.loop_exit_cleanup_owner_name,
            .cleanup_calls_enabled = false,
        }
    ));
    plan.exit_block_planned = true;
    plan.cleanup_resumption_planned = true;
    plan.kind = ComputedDynamicArrayIterableLoopExitCleanupPlanKind::loop_exit_cleanup_planned;
    return plan;
}

auto computed_dynamic_array_iterable_loop_exit_cleanup_plan_report(
    ComputedDynamicArrayIterableLoopExitCleanupPlan const& plan
) -> std::string {
    auto output = std::string {"computed DynamicArray loop exit cleanup plan "};
    switch (plan.kind) {
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::not_computed_dynamic_array:
            output += "not computed dynamic array";
            return output;
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::unsupported_computed_shape:
            output += "unsupported computed shape";
            break;
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::ownership_join_blocked:
            output += "ownership join blocked";
            break;
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::cleanup_owner_unproven:
            output += "cleanup owner unproven";
            break;
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::cleanup_authorization_blocked:
            output += "cleanup authorization blocked";
            break;
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::element_type_unlowerable:
            output += "element type unlowerable";
            break;
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::element_address_unplanned:
            output += "element address unplanned";
            break;
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::element_load_unplanned:
            output += "element load unplanned";
            break;
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::loop_continue_unplanned:
            output += "loop continue unplanned";
            break;
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::loop_render_sequence_unplanned:
            output += "loop render sequence unplanned";
            break;
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::loop_exit_cleanup_planned:
            output += "loop exit cleanup planned";
            break;
    }
    if (!plan.source_type_name.empty()) {
        output += " source ";
        output += plan.source_type_name;
    }
    if (!plan.element_source_type_name.empty()) {
        output += " element ";
        output += plan.element_source_type_name;
    }
    if (!plan.cleanup_owner_name.empty()) {
        output += " owner ";
        output += plan.cleanup_owner_name;
    }
    if (!plan.exit_block_name.empty()) {
        output += " exit ";
        output += plan.exit_block_name;
    }
    if (!plan.loop_entry_cleanup_owner_name.empty()) {
        output += " from ";
        output += plan.loop_entry_cleanup_owner_name;
    }
    if (!plan.loop_exit_cleanup_owner_name.empty()) {
        output += " to ";
        output += plan.loop_exit_cleanup_owner_name;
    }
    if (!plan.cleanup_resumption_operation_name.empty()) {
        output += " operation ";
        output += plan.cleanup_resumption_operation_name;
    }
    output += plan.exit_block_planned ? " [exit block planned]" : " [exit block blocked]";
    output += plan.cleanup_resumption_planned ? " [cleanup resumes]" : " [cleanup blocked]";
    if (plan.loop_render_sequence_plan.kind ==
        ComputedDynamicArrayIterableLoopRenderSequencePlanKind::cleanup_authorization_blocked) {
        output += " [cleanup authorization blocked]";
    }
    output += plan.cleanup_sequence_enabled ? " [cleanup sequence enabled]" :
        " [cleanup sequence disabled]";
    output += plan.render_enabled ? " [render enabled]" : " [render disabled]";
    output += " (metadata only)";
    return output;
}

auto plan_computed_dynamic_array_iterable_production_emission_gate(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> ComputedDynamicArrayIterableProductionEmissionGatePlan {
    auto plan = ComputedDynamicArrayIterableProductionEmissionGatePlan {};
    plan.loop_exit_cleanup_plan = plan_computed_dynamic_array_iterable_loop_exit_cleanup(
        expression,
        context,
        state
    );
    plan.source_type_name = plan.loop_exit_cleanup_plan.source_type_name;
    plan.element_source_type_name = plan.loop_exit_cleanup_plan.element_source_type_name;
    plan.cleanup_owner_name = plan.loop_exit_cleanup_plan.cleanup_owner_name;
    plan.production_emission_mutation_allowed = false;
    plan.production_emission_enabled = false;
    auto const& early_cleanup_sequence_plan =
        plan.loop_exit_cleanup_plan.loop_render_sequence_plan.loop_continue_render_plan
            .element_load_render_plan.element_address_render_plan.loop_control_render_plan
            .descriptor_render_plan.cleanup_sequence_plan;
    plan.cleanup_authorization_contract_ready =
        early_cleanup_sequence_plan.cleanup_authorization_contract_ready;
    plan.cleanup_authorization_proof_inputs =
        early_cleanup_sequence_plan.cleanup_authorization_proof_inputs;
    plan.cleanup_authorization_missing_requirements =
        early_cleanup_sequence_plan.cleanup_authorization_missing_requirements;
    plan.production_cleanup_authorization_ready =
        early_cleanup_sequence_plan.production_cleanup_authorization_ready;

    switch (plan.loop_exit_cleanup_plan.kind) {
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::not_computed_dynamic_array:
            plan.kind = ComputedDynamicArrayIterableProductionEmissionGatePlanKind::not_computed_dynamic_array;
            return plan;
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::unsupported_computed_shape:
            plan.kind = ComputedDynamicArrayIterableProductionEmissionGatePlanKind::unsupported_computed_shape;
            return plan;
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::ownership_join_blocked:
            plan.kind = ComputedDynamicArrayIterableProductionEmissionGatePlanKind::ownership_join_blocked;
            return plan;
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::cleanup_owner_unproven:
            plan.kind = ComputedDynamicArrayIterableProductionEmissionGatePlanKind::cleanup_owner_unproven;
            return plan;
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::cleanup_authorization_blocked:
            plan.kind = ComputedDynamicArrayIterableProductionEmissionGatePlanKind::cleanup_authorization_blocked;
            return plan;
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::element_type_unlowerable:
            plan.kind = ComputedDynamicArrayIterableProductionEmissionGatePlanKind::element_type_unlowerable;
            return plan;
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::element_address_unplanned:
            plan.kind = ComputedDynamicArrayIterableProductionEmissionGatePlanKind::element_address_unplanned;
            return plan;
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::element_load_unplanned:
            plan.kind = ComputedDynamicArrayIterableProductionEmissionGatePlanKind::element_load_unplanned;
            return plan;
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::loop_continue_unplanned:
            plan.kind = ComputedDynamicArrayIterableProductionEmissionGatePlanKind::loop_continue_unplanned;
            return plan;
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::loop_render_sequence_unplanned:
            plan.kind = ComputedDynamicArrayIterableProductionEmissionGatePlanKind::loop_render_sequence_unplanned;
            return plan;
        case ComputedDynamicArrayIterableLoopExitCleanupPlanKind::loop_exit_cleanup_planned:
            break;
    }

    auto const& loop_render_plan = plan.loop_exit_cleanup_plan.loop_render_sequence_plan;
    auto const& loop_continue_plan = loop_render_plan.loop_continue_render_plan;
    auto const& cleanup_sequence_plan = loop_continue_plan.element_load_render_plan
                                            .element_address_render_plan
                                            .loop_control_render_plan
                                            .descriptor_render_plan
                                            .cleanup_sequence_plan;
    plan.ownership_ready = !plan.cleanup_owner_name.empty();
    plan.loop_render_ready = loop_render_plan.kind ==
        ComputedDynamicArrayIterableLoopRenderSequencePlanKind::loop_render_sequence_planned;
    plan.loop_cleanup_ownership_ready = cleanup_sequence_plan.loop_body_has_cleanup_responsibility &&
        !cleanup_sequence_plan.loop_entry_cleanup_operation_name.empty();
    plan.function_cleanup_resumption_ready = cleanup_sequence_plan.function_cleanup_resumes_after_loop &&
        plan.loop_exit_cleanup_plan.cleanup_resumption_planned;
    plan.exit_cleanup_ready = plan.loop_exit_cleanup_plan.exit_block_planned &&
        plan.loop_exit_cleanup_plan.cleanup_resumption_planned;
    if (!plan.ownership_ready || !plan.loop_render_ready ||
        !plan.loop_cleanup_ownership_ready || !plan.function_cleanup_resumption_ready ||
        !plan.exit_cleanup_ready) {
        plan.kind = ComputedDynamicArrayIterableProductionEmissionGatePlanKind::loop_exit_cleanup_unplanned;
        return plan;
    }

    plan.kind = ComputedDynamicArrayIterableProductionEmissionGatePlanKind::production_emission_gate_planned;
    plan.rendered_ir.insert(
        plan.rendered_ir.end(),
        loop_render_plan.rendered_ir.begin(),
        loop_render_plan.rendered_ir.end()
    );
    plan.rendered_ir.insert(
        plan.rendered_ir.end(),
        plan.loop_exit_cleanup_plan.rendered_ir.begin(),
        plan.loop_exit_cleanup_plan.rendered_ir.end()
    );
    plan.production_sequence_render_planned = !plan.rendered_ir.empty();
    plan.production_emission_mutation_allowed =
        plan.cleanup_authorization_contract_ready &&
        plan.production_cleanup_authorization_ready &&
        plan.production_sequence_render_planned;
    return plan;
}

auto computed_dynamic_array_iterable_production_emission_gate_ready(
    ComputedDynamicArrayIterableProductionEmissionGatePlan const& plan
) -> bool {
    return plan.kind ==
            ComputedDynamicArrayIterableProductionEmissionGatePlanKind::production_emission_gate_planned &&
        plan.ownership_ready &&
        plan.loop_render_ready &&
        plan.loop_cleanup_ownership_ready &&
        plan.function_cleanup_resumption_ready &&
        plan.exit_cleanup_ready &&
        plan.production_sequence_render_planned;
}

auto computed_dynamic_array_iterable_cleanup_transition_ready(
    ComputedDynamicArrayIterableProductionEmissionGatePlan const& plan
) -> bool {
    auto const& loop_exit_plan = plan.loop_exit_cleanup_plan;
    auto const& cleanup_sequence_plan =
        loop_exit_plan.loop_render_sequence_plan.loop_continue_render_plan.element_load_render_plan
            .element_address_render_plan.loop_control_render_plan.descriptor_render_plan.cleanup_sequence_plan;
    return
        cleanup_sequence_plan.cleanup_owner_name == loop_exit_plan.loop_exit_cleanup_owner_name &&
        cleanup_sequence_plan.loop_entry_cleanup_owner_name == loop_exit_plan.loop_entry_cleanup_owner_name &&
        !cleanup_sequence_plan.loop_entry_cleanup_operation_name.empty() &&
        !loop_exit_plan.cleanup_resumption_operation_name.empty();
}

auto computed_dynamic_array_iterable_runtime_aggregate_cleanup_proof_blocked(
    ComputedDynamicArrayIterableProductionEmissionGatePlan const& plan
) -> bool {
    auto const& handoff_plan =
        plan.loop_exit_cleanup_plan.loop_render_sequence_plan.loop_continue_render_plan
            .element_load_render_plan.element_address_render_plan.loop_control_render_plan
            .descriptor_render_plan.cleanup_sequence_plan.handoff_plan;
    return handoff_plan.ownership_plan.unsupported_reason ==
            ComputedDynamicArrayIterableUnsupportedReason::runtime_aggregate_index &&
        handoff_plan.descriptor_storage_available &&
        !plan.production_cleanup_authorization_ready &&
        !handoff_plan.cleanup_owner_proven;
}

auto computed_dynamic_array_iterable_production_emission_gate_plan_report(
    ComputedDynamicArrayIterableProductionEmissionGatePlan const& plan
) -> std::string {
    auto output = std::string {"computed DynamicArray production emission gate plan "};
    switch (plan.kind) {
        case ComputedDynamicArrayIterableProductionEmissionGatePlanKind::not_computed_dynamic_array:
            output += "not computed dynamic array";
            return output;
        case ComputedDynamicArrayIterableProductionEmissionGatePlanKind::unsupported_computed_shape:
            output += "unsupported computed shape";
            break;
        case ComputedDynamicArrayIterableProductionEmissionGatePlanKind::ownership_join_blocked:
            output += "ownership join blocked";
            break;
        case ComputedDynamicArrayIterableProductionEmissionGatePlanKind::cleanup_owner_unproven:
            output += "cleanup owner unproven";
            break;
        case ComputedDynamicArrayIterableProductionEmissionGatePlanKind::cleanup_authorization_blocked:
            output += "cleanup authorization blocked";
            break;
        case ComputedDynamicArrayIterableProductionEmissionGatePlanKind::element_type_unlowerable:
            output += "element type unlowerable";
            break;
        case ComputedDynamicArrayIterableProductionEmissionGatePlanKind::element_address_unplanned:
            output += "element address unplanned";
            break;
        case ComputedDynamicArrayIterableProductionEmissionGatePlanKind::element_load_unplanned:
            output += "element load unplanned";
            break;
        case ComputedDynamicArrayIterableProductionEmissionGatePlanKind::loop_continue_unplanned:
            output += "loop continue unplanned";
            break;
        case ComputedDynamicArrayIterableProductionEmissionGatePlanKind::loop_render_sequence_unplanned:
            output += "loop render sequence unplanned";
            break;
        case ComputedDynamicArrayIterableProductionEmissionGatePlanKind::loop_exit_cleanup_unplanned:
            output += "loop exit cleanup unplanned";
            break;
        case ComputedDynamicArrayIterableProductionEmissionGatePlanKind::production_emission_gate_planned:
            output += "production emission gate planned";
            break;
    }
    if (!plan.source_type_name.empty()) {
        output += " source ";
        output += plan.source_type_name;
    }
    if (!plan.element_source_type_name.empty()) {
        output += " element ";
        output += plan.element_source_type_name;
    }
    if (!plan.cleanup_owner_name.empty()) {
        output += " owner ";
        output += plan.cleanup_owner_name;
    }
    output += plan.ownership_ready ? " [ownership ready]" : " [ownership blocked]";
    output += plan.loop_render_ready ? " [loop render ready]" : " [loop render blocked]";
    output += plan.loop_cleanup_ownership_ready ? " [loop cleanup ownership ready]" :
        " [loop cleanup ownership blocked]";
    output += plan.function_cleanup_resumption_ready ? " [function cleanup resumption ready]" :
        " [function cleanup resumption blocked]";
    output += plan.exit_cleanup_ready ? " [exit cleanup ready]" : " [exit cleanup blocked]";
    output += plan.production_sequence_render_planned ? " [production sequence planned]" :
        " [production sequence blocked]";
    if (plan.loop_exit_cleanup_plan.kind ==
        ComputedDynamicArrayIterableLoopExitCleanupPlanKind::cleanup_authorization_blocked) {
        output += " [cleanup authorization blocked]";
    }
    output += plan.production_cleanup_authorization_ready ?
        " [production cleanup authorization ready]" :
        " [production cleanup authorization blocked]";
    output = append_cleanup_authorization_contract_report(
        std::move(output),
        plan.cleanup_authorization_contract_ready,
        plan.cleanup_authorization_proof_inputs,
        plan.cleanup_authorization_missing_requirements
    );
    if (computed_dynamic_array_iterable_runtime_aggregate_cleanup_proof_blocked(plan)) {
        output += " [runtime aggregate cleanup proof blocked]";
    }
    output += plan.production_emission_mutation_allowed ? " [production emission mutation allowed]" :
        " [production emission mutation blocked]";
    output += plan.production_emission_enabled ? " [production emission enabled]" :
        " [production emission disabled]";
    output += " (metadata only)";
    return output;
}

auto is_scalar_or_nonowning_source_type(std::string_view source_type_name) -> bool {
    constexpr auto scalar_names = std::array<std::string_view, 25> {
        "Address",
        "Bool",
        "Byte",
        "Char",
        "Float32",
        "Float64",
        "Int8",
        "Int16",
        "Int32",
        "Int64",
        "Int128",
        "IntSize",
        "UInt8",
        "UInt16",
        "UInt32",
        "UInt64",
        "UInt128",
        "UIntSize",
        "Unit",
        "Pointer",
        "Pointer<",
        "View",
        "View<",
        "shared.",
        "exclusive.",
    };

    for (auto scalar_name : scalar_names) {
        if (source_type_name == scalar_name || source_type_name.starts_with(scalar_name)) {
            return true;
        }
    }
    return false;
}

auto is_trivially_finalizable_source_type(
    std::string_view source_type_name,
    LoweringContext const& context
) -> bool {
    auto visiting = std::unordered_set<std::string> {};
    return is_trivially_finalizable_source_type_impl(source_type_name, context, visiting);
}

auto pointer_pointee_source_type_name(std::string_view type_name) -> std::optional<std::string> {
    constexpr auto prefix = std::string_view {"Pointer<"};
    if (!type_name.starts_with(prefix) || !type_name.ends_with(">") ||
        type_name.size() <= prefix.size() + 1) {
        return std::nullopt;
    }

    return std::string(type_name.substr(prefix.size(), type_name.size() - prefix.size() - 1));
}

auto maybe_payload_source_type_name(std::string_view type_name) -> std::optional<std::string> {
    constexpr auto prefix = std::string_view {"Maybe<"};
    if (!type_name.starts_with(prefix) || !type_name.ends_with(">") ||
        type_name.size() <= prefix.size() + 1) {
        return std::nullopt;
    }

    auto arguments = split_top_level_generic_arguments(
        type_name.substr(prefix.size(), type_name.size() - prefix.size() - 1)
    );
    if (arguments.size() != 1 || arguments.front().empty()) {
        return std::nullopt;
    }
    return arguments.front();
}

auto source_type_name_for_llvm_type(
    std::string_view llvm_type,
    LoweringContext const& context
) -> std::optional<std::string> {
    if (llvm_type == "i1") {
        return std::string {"Bool"};
    }
    if (llvm_type == "i8") {
        return std::string {"UInt8"};
    }
    if (llvm_type == "i16") {
        return std::string {"UInt16"};
    }
    if (llvm_type == "i32") {
        return std::string {"UInt32"};
    }
    if (llvm_type == "i64") {
        return std::string {"UInt64"};
    }
    if (llvm_type == "float") {
        return std::string {"Float32"};
    }
    if (llvm_type == "double") {
        return std::string {"Float64"};
    }

    for (auto const& [record_name, layout] : context.records) {
        if (layout.llvm_type_name == llvm_type) {
            return record_name;
        }
    }
    auto choice_source_type = std::optional<std::string> {};
    for (auto const& [choice_name, layout] : context.choices) {
        (void)choice_name;
        if (layout.llvm_type_name != llvm_type) {
            continue;
        }
        if (choice_source_type.has_value()) {
            return std::nullopt;
        }
        choice_source_type = layout.source_type_name;
    }
    if (choice_source_type.has_value()) {
        return choice_source_type;
    }

    if (auto array = parse_llvm_array_type(llvm_type)) {
        auto element_source_type = source_type_name_for_llvm_type(array->element_type, context);
        if (!element_source_type.has_value()) {
            return std::nullopt;
        }

        return std::string {"Array<"} + *element_source_type + ", " + std::to_string(array->length) + ">";
    }

    return std::nullopt;
}

auto find_record_field(
    LoweredRecordLayout const& layout,
    std::string_view field_name
) -> LoweredRecordField const* {
    for (auto const& field : layout.fields) {
        if (field.name == field_name) {
            return &field;
        }
    }
    return nullptr;
}

auto source_type_name_for_record_constructor(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> std::optional<std::string> {
    if (expression.kind != syntax::ExpressionKind::call || expression.left == nullptr ||
        expression.left->kind != syntax::ExpressionKind::name) {
        return std::nullopt;
    }

    auto inferred = std::optional<std::string> {};
    auto generic_prefix = expression.left->text + "<";
    for (auto const& [record_name, layout] : context.records) {
        if (!record_name.starts_with(generic_prefix) || layout.fields.size() != expression.arguments.size()) {
            continue;
        }

        auto matches = true;
        for (auto index = std::size_t {0}; index < expression.arguments.size(); ++index) {
            auto argument_type = source_type_name_for_expression(expression.arguments[index], context, state);
            if (!argument_type.has_value() || *argument_type != layout.fields[index].source_type_name) {
                matches = false;
                break;
            }
        }
        if (!matches) {
            continue;
        }
        if (inferred.has_value()) {
            return std::nullopt;
        }
        inferred = record_name;
    }
    if (inferred.has_value()) {
        return inferred;
    }

    auto exact_record = context.records.find(expression.left->text);
    if (exact_record != context.records.end()) {
        return expression.left->text;
    }
    return std::nullopt;
}

auto source_type_name_for_choice_constructor(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> std::optional<std::string> {
    auto constructor_name = std::string_view {};
    auto const* arguments = static_cast<std::vector<syntax::ExpressionSyntax> const*>(nullptr);
    if (expression.kind == syntax::ExpressionKind::name) {
        constructor_name = expression.text;
    } else if (expression.kind == syntax::ExpressionKind::call && expression.left != nullptr &&
               expression.left->kind == syntax::ExpressionKind::name) {
        constructor_name = expression.left->text;
        arguments = &expression.arguments;
    } else {
        return std::nullopt;
    }

    auto const argument_count = arguments == nullptr ? std::size_t {0} : arguments->size();
    auto inferred = std::optional<std::string> {};
    for (auto const& [choice_name, layout] : context.choices) {
        (void)choice_name;
        auto variant = std::ranges::find_if(layout.variants, [&](LoweredChoiceVariant const& candidate) {
            return candidate.name == constructor_name && candidate.payloads.size() == argument_count;
        });
        if (variant == layout.variants.end()) {
            continue;
        }

        auto matches = true;
        for (auto index = std::size_t {0}; index < argument_count; ++index) {
            auto argument_type = source_type_name_for_expression((*arguments)[index], context, state);
            auto expected_type = resolved_source_type_alias_name(variant->payloads[index].source_type_name, context);
            auto resolved_argument_type = argument_type.has_value()
                ? resolved_source_type_alias_name(*argument_type, context)
                : std::optional<std::string> {};
            if (!expected_type.has_value() || !resolved_argument_type.has_value() ||
                *expected_type != *resolved_argument_type) {
                matches = false;
                break;
            }
        }
        if (!matches) {
            continue;
        }

        auto source_type_name = layout.source_type_name.empty() ? layout.name : layout.source_type_name;
        if (source_type_name.empty()) {
            continue;
        }
        if (inferred.has_value() && *inferred != source_type_name) {
            return std::nullopt;
        }
        inferred = std::move(source_type_name);
    }
    return inferred;
}

auto generic_record_constructor_inference_failure_detail(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> std::optional<std::string> {
    if (expression.kind != syntax::ExpressionKind::call || expression.left == nullptr ||
        expression.left->kind != syntax::ExpressionKind::name) {
        return std::nullopt;
    }

    auto generic_record = context.generic_record_parameters.find(expression.left->text);
    if (generic_record == context.generic_record_parameters.end() || generic_record->second.empty()) {
        return std::nullopt;
    }
    if (source_type_name_for_record_constructor(expression, context, state).has_value()) {
        return std::nullopt;
    }

    auto message = std::string {};
    if (generic_record->second.size() == 1) {
        message = "generic parameter '" + generic_record->second.front() + "' cannot be inferred";
    } else {
        message = "generic parameters ";
        for (auto index = std::size_t {0}; index < generic_record->second.size(); ++index) {
            if (index > 0) {
                message += ", ";
            }
            message += "'";
            message += generic_record->second[index];
            message += "'";
        }
        message += " cannot be inferred";
    }
    message += " for record '";
    message += expression.left->text;
    message += "'";
    return message;
}

auto resolved_source_type_alias_name(
    std::string_view type_name,
    LoweringContext const& context
) -> std::optional<std::string> {
    auto alias = context.type_aliases.find(std::string(type_name));
    if (alias == context.type_aliases.end()) {
        return std::string {type_name};
    }

    auto target = std::string_view {alias->second};
    auto alias_path = std::unordered_set<std::string> {std::string {type_name}};
    while (true) {
        if (!alias_path.insert(std::string {target}).second) {
            return std::nullopt;
        }
        auto next = context.type_aliases.find(std::string(target));
        if (next == context.type_aliases.end()) {
            return std::string {target};
        }
        target = next->second;
    }
}

auto lowered_type_for_source_type_name(
    std::string_view type_name,
    LoweringContext const& context
) -> std::optional<LoweredType> {
    auto resolved_type_name = resolved_source_type_alias_name(type_name, context);
    if (!resolved_type_name.has_value()) {
        return std::nullopt;
    }
    if (*resolved_type_name != type_name) {
        return lowered_type_for_source_type_name(*resolved_type_name, context);
    }

    constexpr auto pointer_prefix = std::string_view {"Pointer<"};
    if (type_name.starts_with(pointer_prefix) && type_name.ends_with(">") &&
        type_name.size() > pointer_prefix.size() + 1) {
        return LoweredType {
            .type = "ptr",
            .signedness = IntegerSignedness::not_integer,
        };
    }

    if (view_element_source_type_name(type_name).has_value()) {
        return LoweredType {
            .type = std::string {view_descriptor_llvm_type()},
            .signedness = IntegerSignedness::not_integer,
        };
    }
    if (dynamic_array_element_source_type_name(type_name).has_value()) {
        return LoweredType {
            .type = std::string {dynamic_array_descriptor_llvm_type()},
            .signedness = IntegerSignedness::not_integer,
        };
    }

    auto type = syntax::TypeSyntax {.name = std::string(type_name)};
    if (auto lowered = llvm_type_for(type); lowered.has_value() && *lowered != "void") {
        return LoweredType {
            .type = std::string(*lowered),
            .signedness = integer_signedness_for(type),
        };
    }

    if (auto record = context.records.find(std::string(type_name)); record != context.records.end()) {
        return LoweredType {
            .type = record->second.llvm_type_name,
            .signedness = IntegerSignedness::not_integer,
        };
    }
    if (auto choice = context.choices.find(std::string(type_name));
        choice != context.choices.end() && !choice->second.llvm_type_name.empty()) {
        return LoweredType {
            .type = choice->second.llvm_type_name,
            .signedness = IntegerSignedness::not_integer,
        };
    }

    if (auto payload_type_name = maybe_payload_source_type_name(type_name)) {
        auto resolved_payload_type_name = resolved_source_type_alias_name(*payload_type_name, context);
        if (resolved_payload_type_name == "Unit") {
            return LoweredType {
                .type = "i1",
                .signedness = IntegerSignedness::not_integer,
            };
        }
        auto payload_type = lowered_type_for_source_type_name(*payload_type_name, context);
        if (payload_type.has_value()) {
            return LoweredType {
                .type = "{ i1, " + payload_type->type + " }",
                .signedness = IntegerSignedness::not_integer,
            };
        }
    }

    constexpr auto prefix = std::string_view {"Array<"};
    if (type_name.starts_with(prefix) && type_name.ends_with(">") &&
        type_name.size() > prefix.size() + 1) {
        auto arguments = split_top_level_generic_arguments(
            type_name.substr(prefix.size(), type_name.size() - prefix.size() - 1)
        );
        if (arguments.size() == 2 && !arguments[1].empty()) {
            auto element_type = lowered_type_for_source_type_name(arguments[0], context);
            if (element_type.has_value()) {
                return LoweredType {
                    .type = "[" + arguments[1] + " x " + element_type->type + "]",
                    .signedness = IntegerSignedness::not_integer,
                };
            }
        }
    }

    return std::nullopt;
}

auto llvm_type_for_source_type_name(
    std::string_view type_name,
    LoweringContext const& context
) -> std::optional<std::string> {
    auto type = lowered_type_for_source_type_name(type_name, context);
    if (!type.has_value()) {
        return std::nullopt;
    }
    return type->type;
}

auto source_type_name_for_expression(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> std::optional<std::string> {
    if (expression.kind == syntax::ExpressionKind::boolean_literal) {
        return std::string {"Bool"};
    }

    if (expression.kind == syntax::ExpressionKind::name) {
        auto source_type = state.source_type_names.find(expression.text);
        if (source_type != state.source_type_names.end()) {
            return source_type->second;
        }
        auto constant = context.constants.find(expression.text);
        if (constant != context.constants.end()) {
            return constant->second.source_type_name;
        }
        if (auto constructor_type = source_type_name_for_choice_constructor(expression, context, state)) {
            return constructor_type;
        }
    }

    if (expression.kind == syntax::ExpressionKind::cast && !expression.text.empty()) {
        return lowered_type_for_source_type_name(expression.text, context).has_value()
            ? std::optional<std::string> {expression.text}
            : std::nullopt;
    }

    if (expression.kind == syntax::ExpressionKind::array_literal) {
        if (expression.arguments.empty()) {
            return std::nullopt;
        }

        auto element_source_type = source_type_name_for_expression(expression.arguments.front(), context, state);
        if (!element_source_type.has_value()) {
            return std::nullopt;
        }

        for (auto index = std::size_t {1}; index < expression.arguments.size(); ++index) {
            auto next_element_source_type =
                source_type_name_for_expression(expression.arguments[index], context, state);
            if (!next_element_source_type.has_value() || *next_element_source_type != *element_source_type) {
                return std::nullopt;
            }
        }

        return std::string {"Array<"} + *element_source_type + ", " +
               std::to_string(expression.arguments.size()) + ">";
    }

    if (expression.kind == syntax::ExpressionKind::member_access && expression.left != nullptr) {
        if (expression.left->kind == syntax::ExpressionKind::member_access &&
            expression.left->left != nullptr) {
            auto choice_base_source_type =
                source_type_name_for_expression(*expression.left->left, context, state);
            if (choice_base_source_type.has_value()) {
                auto choice_source_type = pointer_pointee_source_type_name(*choice_base_source_type);
                auto choice = context.choices.find(choice_source_type.value_or(*choice_base_source_type));
                if (choice != context.choices.end()) {
                    for (auto const& variant : choice->second.variants) {
                        if (variant.name != expression.left->text) {
                            continue;
                        }
                        for (auto const& payload : variant.payloads) {
                            if (payload.name == expression.text && !payload.source_type_name.empty()) {
                                return payload.source_type_name;
                            }
                        }
                    }
                }
            }
        }

        auto base_source_type = source_type_name_for_expression(*expression.left, context, state);
        if (!base_source_type.has_value()) {
            return std::nullopt;
        }

        auto resolved_base_source_type = resolved_source_type_alias_name(*base_source_type, context);
        if (!resolved_base_source_type.has_value()) {
            return std::nullopt;
        }
        auto record_source_type = pointer_pointee_source_type_name(*resolved_base_source_type);
        auto layout = context.records.find(record_source_type.value_or(*resolved_base_source_type));
        if (layout == context.records.end()) {
            return std::nullopt;
        }

        auto const* field = find_record_field(layout->second, expression.text);
        if (field == nullptr || field->source_type_name.empty()) {
            return std::nullopt;
        }
        return field->source_type_name;
    }

    if (expression.kind == syntax::ExpressionKind::null_safe_member_access) {
        auto plan_result = plan_null_safe_member_access(expression, context, state);
        return plan_result.plan.has_value()
            ? std::optional<std::string> {plan_result.plan->result_maybe_type_name}
            : std::nullopt;
    }

    if (expression.kind == syntax::ExpressionKind::index_access && expression.left != nullptr &&
        expression.arguments.size() == 1) {
        auto base_source_type = source_type_name_for_expression(*expression.left, context, state);
        if (!base_source_type.has_value()) {
            return std::nullopt;
        }

        auto resolved_base_source_type = resolved_source_type_alias_name(*base_source_type, context);
        if (!resolved_base_source_type.has_value()) {
            return std::nullopt;
        }

        auto indexed_source_type = pointer_pointee_source_type_name(*resolved_base_source_type);
        auto array_element = array_element_source_type_name(
            indexed_source_type.value_or(*resolved_base_source_type)
        );
        if (array_element.has_value()) {
            return std::move(array_element);
        }
        auto view_element = view_element_source_type_name(
            indexed_source_type.value_or(*resolved_base_source_type)
        );
        if (view_element.has_value()) {
            return view_element;
        }
        return dynamic_array_element_source_type_name(
            indexed_source_type.value_or(*resolved_base_source_type)
        );
    }

    if (expression.kind == syntax::ExpressionKind::unary && expression.left != nullptr) {
        if (expression.text == "not") {
            return std::string {"Bool"};
        }
        if (expression.text == "await" && expression.left->kind == syntax::ExpressionKind::name) {
            auto task_binding = state.task_bindings.find(expression.left->text);
            if (task_binding != state.task_bindings.end() &&
                !task_binding->second.result_source_type_name.empty()) {
                return task_binding->second.result_source_type_name;
            }
            return std::nullopt;
        }
        if (expression.text == "+" || expression.text == "-" || expression.text == "bit_not") {
            return source_type_name_for_expression(*expression.left, context, state);
        }
    }

    if (expression.kind == syntax::ExpressionKind::binary && expression.left != nullptr &&
        expression.right != nullptr) {
        if (expression.text == "==" || expression.text == "!=" || expression.text == "<" ||
            expression.text == "<=" || expression.text == ">" || expression.text == ">=" ||
            expression.text == "and" || expression.text == "or") {
            return std::string {"Bool"};
        }
        if (expression.text == "+" || expression.text == "-" || expression.text == "*" ||
            expression.text == "/" || expression.text == "%" || expression.text == "bit_and" ||
            expression.text == "bit_or" || expression.text == "bit_xor" ||
            expression.text == "shift_left" || expression.text == "shift_right") {
            auto left_source_type = source_type_name_for_expression(*expression.left, context, state);
            auto right_source_type = source_type_name_for_expression(*expression.right, context, state);
            if (left_source_type.has_value() && right_source_type.has_value()) {
                auto left_type = lowered_type_for_source_type_name(*left_source_type, context);
                auto right_type = lowered_type_for_source_type_name(*right_source_type, context);
                if (!left_type.has_value() || !right_type.has_value() ||
                    left_type->type != right_type->type ||
                    left_type->signedness != right_type->signedness) {
                    return std::nullopt;
                }
                return left_source_type;
            }
            return left_source_type.has_value() ? left_source_type : right_source_type;
        }
    }

    if (expression.kind == syntax::ExpressionKind::ternary && expression.right != nullptr &&
        expression.alternate != nullptr) {
        auto then_source_type = source_type_name_for_expression(*expression.right, context, state);
        auto else_source_type = source_type_name_for_expression(*expression.alternate, context, state);
        if (!then_source_type.has_value() || !else_source_type.has_value() ||
            *then_source_type != *else_source_type) {
            return std::nullopt;
        }
        return then_source_type;
    }

    if (expression.kind == syntax::ExpressionKind::call && expression.left != nullptr &&
        expression.left->kind == syntax::ExpressionKind::name && expression.left->text == "raw_offset" &&
        !expression.arguments.empty()) {
        return source_type_name_for_expression(expression.arguments.front(), context, state);
    }

    if (expression.kind == syntax::ExpressionKind::call && expression.left != nullptr &&
        expression.left->kind == syntax::ExpressionKind::name && expression.left->text == "address_of" &&
        expression.arguments.size() == 1) {
        auto pointee_source_type =
            source_type_name_for_expression(expression.arguments.front(), context, state);
        return pointee_source_type.has_value()
            ? std::optional<std::string> {"Pointer<" + *pointee_source_type + ">"}
            : std::nullopt;
    }

    if (expression.kind == syntax::ExpressionKind::call && expression.left != nullptr &&
        expression.left->kind == syntax::ExpressionKind::name && expression.left->text == "Pointer" &&
        expression.arguments.size() == 1) {
        auto const& source = expression.arguments.front();
        if (source.kind != syntax::ExpressionKind::call || source.left == nullptr ||
            source.left->kind != syntax::ExpressionKind::name || source.left->text != "address_of" ||
            source.arguments.size() != 1) {
            return std::nullopt;
        }

        auto pointee_source_type = source_type_name_for_expression(source.arguments.front(), context, state);
        if (!pointee_source_type.has_value()) {
            return std::nullopt;
        }
        return std::string {"Pointer<"} + *pointee_source_type + ">";
    }

    if (expression.kind == syntax::ExpressionKind::call && expression.left != nullptr &&
        expression.left->kind == syntax::ExpressionKind::name) {
        if (auto constructor_type = source_type_name_for_record_constructor(expression, context, state)) {
            return constructor_type;
        }
        if (auto constructor_type = source_type_name_for_choice_constructor(expression, context, state)) {
            return constructor_type;
        }

        if (auto specialization = infer_generic_function_specialization(
                expression.left->text,
                expression,
                context,
                state
            )) {
            if (!specialization->source_return_type_name.empty()) {
                return specialization->source_return_type_name;
            }
            return source_type_name_for_llvm_type(specialization->return_type, context);
        }

        auto function = context.functions.find(expression.left->text);
        if (function == context.functions.end() || function->second.return_type.empty() ||
            function->second.return_type == "void") {
            return std::nullopt;
        }
        if (!function->second.source_return_type_name.empty()) {
            return function->second.source_return_type_name;
        }

        return source_type_name_for_llvm_type(function->second.return_type, context);
    }

    if (expression.kind == syntax::ExpressionKind::call && expression.left != nullptr &&
        (expression.left->kind == syntax::ExpressionKind::member_access ||
         expression.left->kind == syntax::ExpressionKind::null_safe_member_access) &&
        expression.left->left != nullptr) {
        auto receiver_type = source_type_name_for_expression(*expression.left->left, context, state);
        if (!receiver_type.has_value()) {
            return std::nullopt;
        }

        auto lookup_receiver_type = *receiver_type;
        if (expression.left->kind == syntax::ExpressionKind::null_safe_member_access) {
            auto payload_type = maybe_payload_source_type_name(*receiver_type);
            if (!payload_type.has_value()) {
                return std::nullopt;
            }
            lookup_receiver_type = std::move(*payload_type);
        }

        auto method = find_lowered_method_signature(context, lookup_receiver_type, expression.left->text);
        auto const* signature = method.result == LoweredMethodLookupResult::found && method.method != nullptr
            ? &method.method->signature
            : infer_generic_method_specialization(
                  lookup_receiver_type,
                  expression.left->text,
                  expression,
                  context,
                  state
              );
        if (signature == nullptr || signature->return_type.empty()) {
            return std::nullopt;
        }

        auto return_source_type = !signature->source_return_type_name.empty()
            ? std::optional<std::string> {signature->source_return_type_name}
            : source_type_name_for_llvm_type(signature->return_type, context);
        if (!return_source_type.has_value() ||
            (signature->return_type == "void" && *return_source_type != "Unit")) {
            return std::nullopt;
        }
        return expression.left->kind == syntax::ExpressionKind::null_safe_member_access
            ? std::optional<std::string> {"Maybe<" + *return_source_type + ">"}
            : return_source_type;
    }

    return std::nullopt;
}

auto source_type_name_for_initializer(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state,
    std::string_view lowered_llvm_type
) -> std::optional<std::string> {
    if (auto source_type = source_type_name_for_expression(expression, context, state)) {
        return source_type;
    }

    return source_type_name_for_llvm_type(lowered_llvm_type, context);
}

auto source_type_name_for_value_statement_pointer_block(
    std::vector<syntax::StatementSyntax const*> const& statements,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> std::optional<std::string> {
    if (statements.empty()) {
        return std::nullopt;
    }

    auto local_state = state;
    for (auto index = std::size_t {0}; index + 1 < statements.size(); ++index) {
        auto const* statement = statements[index];
        if (statement == nullptr) {
            return std::nullopt;
        }
        if (statement->kind != syntax::StatementKind::let_binding &&
            statement->kind != syntax::StatementKind::var_binding) {
            return std::nullopt;
        }

        if (!statement->annotated_type.name.empty()) {
            local_state.source_type_names[statement->name] = render_source_type_name(statement->annotated_type);
            continue;
        }

        auto initializer_source_type =
            source_type_name_for_expression(statement->expression, context, local_state);
        if (!initializer_source_type.has_value()) {
            return std::nullopt;
        }
        local_state.source_type_names[statement->name] = std::move(*initializer_source_type);
    }

    auto const* final_statement = statements.back();
    if (final_statement == nullptr) {
        return std::nullopt;
    }
    return source_type_name_for_value_statement(*final_statement, context, local_state);
}

auto source_type_name_for_value_statement(
    syntax::StatementSyntax const& statement,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> std::optional<std::string> {
    if (statement.kind == syntax::StatementKind::expression_statement ||
        statement.kind == syntax::StatementKind::return_statement) {
        return source_type_name_for_expression(statement.expression, context, state);
    }

    if (statement.kind == syntax::StatementKind::if_statement) {
        auto then_source_type =
            source_type_name_for_value_statement_block(statement.nested_statements, context, state);
        auto else_source_type =
            source_type_name_for_value_statement_block(statement.alternate_statements, context, state);
        if (!then_source_type.has_value() || !else_source_type.has_value() ||
            *then_source_type != *else_source_type) {
            return std::nullopt;
        }
        return then_source_type;
    }

    if (statement.kind == syntax::StatementKind::switch_statement) {
        auto result = std::optional<std::string> {};
        for (auto const& switch_case : statement.switch_cases) {
            auto case_source_type =
                source_type_name_for_value_statement_block(switch_case.statements, context, state);
            if (!case_source_type.has_value()) {
                return std::nullopt;
            }
            if (!result.has_value()) {
                result = std::move(case_source_type);
                continue;
            }
            if (*result != *case_source_type) {
                return std::nullopt;
            }
        }
        return result;
    }

    return std::nullopt;
}

auto source_type_name_for_value_statement_block(
    std::vector<syntax::StatementSyntax> const& statements,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> std::optional<std::string> {
    auto statement_pointers = statement_pointers_for(statements);
    return source_type_name_for_value_statement_pointer_block(statement_pointers, context, state);
}

auto source_type_name_for_value_statement_block(
    std::vector<std::unique_ptr<syntax::StatementSyntax>> const& statements,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> std::optional<std::string> {
    auto statement_pointers = statement_pointers_for(statements);
    return source_type_name_for_value_statement_pointer_block(statement_pointers, context, state);
}

}  // namespace orison::lowering
