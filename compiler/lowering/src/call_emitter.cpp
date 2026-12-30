#include "orison/lowering/call_emitter.hpp"

#include "orison/lowering/addressable_binding.hpp"
#include "orison/lowering/aggregate_path.hpp"
#include "orison/lowering/c_abi_adapter.hpp"
#include "orison/lowering/cleanup_plan_owner.hpp"
#include "orison/lowering/expression_emitter.hpp"
#include "orison/lowering/llvm_names.hpp"
#include "orison/lowering/lowering_failure_lifecycle.hpp"
#include "orison/lowering/ownership_transfer.hpp"
#include "orison/lowering/runtime_index_expression.hpp"
#include "orison/lowering/source_type_queries.hpp"
#include "orison/lowering/statement_emitter.hpp"

#include <algorithm>
#include <cstddef>
#include <ranges>
#include <span>
#include <sstream>
#include <utility>
#include <vector>

namespace orison::lowering {
namespace {

auto append_call_signature(
    std::ostringstream& output,
    LoweredFunctionSignature const& function
) -> void {
    output << function.return_type;
    if (function.adapter == CAbiAdapterKind::variadic) {
        output << " (";
        for (auto index = std::size_t {0}; index < function.fixed_abi_parameter_count; ++index) {
            if (index > 0) {
                output << ", ";
            }
            output << function.parameter_types[index];
        }
        if (function.fixed_abi_parameter_count > 0) {
            output << ", ";
        }
        output << "...)";
    }
}

auto append_call_arguments(
    std::ostringstream& output,
    std::vector<LoweredExpression> const& arguments
) -> void {
    for (auto index = std::size_t {0}; index < arguments.size(); ++index) {
        if (index > 0) {
            output << ", ";
        }
        output << arguments[index].type << " " << arguments[index].value;
    }
}

auto is_owned_dynamic_array_source_type(std::string_view source_type_name) -> bool {
    auto sequence = dynamic_sequence_source_type(source_type_name);
    return sequence.has_value() && sequence->kind == DynamicSequenceKind::dynamic_array &&
        sequence->owns_storage;
}

auto is_record_source_type(std::string_view source_type_name, LoweringContext const& context) -> bool {
    if (context.records.contains(std::string {source_type_name})) {
        return true;
    }
    return std::ranges::any_of(context.records, [&](auto const& entry) {
        return entry.second.name == source_type_name;
    });
}

auto source_type_has_dynamic_array_cleanup_descendant(
    std::string_view source_type_name,
    LoweringContext const& context
) -> bool {
    if (dynamic_array_element_source_type_name(source_type_name).has_value()) {
        return true;
    }

    auto record = context.records.find(std::string {source_type_name});
    if (record != context.records.end()) {
        return std::ranges::any_of(record->second.fields, [&](LoweredRecordField const& field) {
            return source_type_has_dynamic_array_cleanup_descendant(field.source_type_name, context);
        });
    }

    auto choice = context.choices.find(std::string {source_type_name});
    if (choice != context.choices.end()) {
        return std::ranges::any_of(choice->second.variants, [&](LoweredChoiceVariant const& variant) {
            return std::ranges::any_of(variant.payloads, [&](LoweredChoicePayload const& payload) {
                return source_type_has_dynamic_array_cleanup_descendant(payload.source_type_name, context);
            });
        });
    }

    return false;
}

auto has_local_dynamic_array_cleanup_plan(
    FunctionLoweringSession const& session,
    std::string_view owner_name
) -> bool {
    for (auto const& plan : session.state.dynamic_array_local_cleanup_plans) {
        if (plan.owner_name == owner_name) {
            return true;
        }
    }
    return false;
}

auto has_function_parameter_name(
    FunctionLoweringSession const& session,
    std::string_view name
) -> bool {
    for (auto const& parameter_name : session.state.parameter_names) {
        if (parameter_name == name) {
            return true;
        }
    }
    return false;
}

auto has_dynamic_array_cleanup_owner(
    FunctionLoweringSession const& session,
    std::string_view owner_name
) -> bool {
    return has_local_dynamic_array_cleanup_plan(session, owner_name) ||
        has_function_parameter_name(session, owner_name);
}

auto consumed_owned_dynamic_array_argument_name(
    syntax::ExpressionSyntax const& argument,
    std::optional<std::string_view> expected_source_type,
    FunctionLoweringSession const& session
) -> std::optional<std::string> {
    if (!expected_source_type.has_value() ||
        !is_owned_dynamic_array_source_type(*expected_source_type) ||
        argument.kind != syntax::ExpressionKind::name ||
        !has_dynamic_array_cleanup_owner(session, argument.text)) {
        return std::nullopt;
    }

    auto actual_source_type = session.state.source_type_names.find(argument.text);
    if (actual_source_type == session.state.source_type_names.end() ||
        actual_source_type->second != *expected_source_type ||
        !is_owned_dynamic_array_source_type(actual_source_type->second)) {
        return std::nullopt;
    }

    return argument.text;
}

auto consumed_owned_cleanup_aggregate_argument_name(
    syntax::ExpressionSyntax const& argument,
    std::optional<std::string_view> expected_source_type,
    LoweringEmissionContext const& context,
    FunctionLoweringSession const& session
) -> std::optional<std::string> {
    if (!expected_source_type.has_value() ||
        !is_owned_transfer_source_type(*expected_source_type, context.lowering) ||
        !source_type_has_dynamic_array_cleanup_descendant(*expected_source_type, context.lowering) ||
        argument.kind != syntax::ExpressionKind::name) {
        return std::nullopt;
    }

    auto actual_source_type = session.state.source_type_names.find(argument.text);
    if (actual_source_type == session.state.source_type_names.end() ||
        actual_source_type->second != *expected_source_type) {
        return std::nullopt;
    }

    return argument.text;
}

auto consumed_owned_aggregate_projection_argument_name(
    syntax::ExpressionSyntax const& argument,
    std::optional<std::string_view> expected_source_type,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session
) -> std::optional<std::string> {
    if (!expected_source_type.has_value() ||
        !is_owned_transfer_source_type(*expected_source_type, context.lowering)) {
        return std::nullopt;
    }

    auto plan = describe_named_aggregate_projection_access(
        argument,
        context.lowering,
        session.state,
        AggregateProjectionAccessIntent::explicit_transfer
    );
    if (context.options.collect_aggregate_projection_access_metadata &&
        plan.status != AggregateProjectionAccessStatus::not_named_aggregate_path) {
        session.state.aggregate_projection_access_plans.push_back(plan);
    }
    if (plan.status != AggregateProjectionAccessStatus::allowed ||
        plan.source_type_name != *expected_source_type ||
        plan.binding_name.empty()) {
        return std::nullopt;
    }

    return plan.binding_name;
}

auto consumed_static_indexed_aggregate_projection_argument_name(
    syntax::ExpressionSyntax const& argument,
    std::optional<std::string_view> expected_source_type,
    LoweringEmissionContext const& context,
    FunctionLoweringSession const& session
) -> std::optional<std::string> {
    auto expected_source_type_name = expected_source_type.has_value()
        ? std::string {*expected_source_type}
        : std::string {};
    auto is_choice_source_type = context.lowering.choices.contains(expected_source_type_name) ||
        std::ranges::any_of(
            context.lowering.choices,
            [&](auto const& entry) { return entry.second.source_type_name == expected_source_type_name; }
        );
    if (!expected_source_type.has_value() ||
        !is_owned_transfer_source_type(*expected_source_type, context.lowering) ||
        (!dynamic_array_element_source_type_name(*expected_source_type).has_value() &&
         (!context.lowering.records.contains(expected_source_type_name) || is_choice_source_type))) {
        return std::nullopt;
    }

    auto path = collect_aggregate_path(argument);
    if (path.steps.empty() ||
        path.base_expression == nullptr ||
        path.base_expression->kind != syntax::ExpressionKind::name) {
        return std::nullopt;
    }

    auto source_type = session.state.source_type_names.find(path.base_expression->text);
    if (source_type == session.state.source_type_names.end()) {
        return std::nullopt;
    }

    auto current_source_type = source_type->second;
    auto binding_name = path.base_expression->text;
    for (auto const& step : path.steps) {
        if (step.kind == AggregatePathStepKind::member) {
            auto record = context.lowering.records.find(current_source_type);
            if (record == context.lowering.records.end()) {
                return std::nullopt;
            }
            auto const* field = find_record_field(record->second, step.field_name);
            if (field == nullptr) {
                return std::nullopt;
            }
            binding_name += ".";
            binding_name += field->name;
            current_source_type = field->source_type_name;
            continue;
        }

        if (step.index_expression == nullptr) {
            return std::nullopt;
        }
        auto owner_suffix = aggregate_index_owner_suffix(*step.index_expression);
        auto element_source_type = array_element_source_type_name(current_source_type);
        if (!element_source_type.has_value()) {
            return std::nullopt;
        }
        binding_name += owner_suffix;
        current_source_type = std::move(*element_source_type);
    }

    if (current_source_type != *expected_source_type) {
        return std::nullopt;
    }
    return binding_name;
}

auto is_runtime_indexed_owned_projection_argument(
    syntax::ExpressionSyntax const& argument,
    std::optional<std::string_view> expected_source_type,
    LoweringEmissionContext const& context,
    FunctionLoweringSession const& session
) -> bool {
    if (!expected_source_type.has_value() ||
        !is_owned_transfer_source_type(*expected_source_type, context.lowering) ||
        !source_type_has_dynamic_array_cleanup_descendant(
            *expected_source_type,
            context.lowering
        )) {
        return false;
    }
    auto path = collect_named_aggregate_path(argument);
    if (!path.has_value()) {
        return false;
    }
    auto const has_runtime_index = std::ranges::any_of(
        path->steps,
        [](AggregatePathStep const& step) {
            return step.kind == AggregatePathStepKind::index &&
                step.index_expression != nullptr &&
                !decimal_integer_literal_text(*step.index_expression).has_value();
        }
    );
    auto candidate = runtime_indexed_partial_owner_for_constructor_argument(
        argument,
        *expected_source_type,
        context.lowering,
        session.state
    );
    return has_runtime_index && candidate.has_value() && !candidate->static_length_value.empty();
}

auto lower_call_arguments_impl(
    syntax::ExpressionSyntax const* receiver_expression,
    LoweredExpression const* lowered_receiver_expression,
    std::span<syntax::ExpressionSyntax const> arguments,
    LoweredFunctionSignature const& function,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output
) -> std::optional<std::vector<LoweredExpression>> {
    auto const has_receiver = receiver_expression != nullptr || lowered_receiver_expression != nullptr;
    auto const expected_argument_count = arguments.size() + (has_receiver ? 1 : 0);
    if (function.parameter_types.size() != expected_argument_count) {
        return std::nullopt;
    }

    auto lowered_arguments = std::vector<LoweredExpression> {};
    lowered_arguments.reserve(expected_argument_count);
    auto expected_source_type_for_parameter = [&](std::size_t index) -> std::optional<std::string_view> {
        if (index >= function.parameter_source_type_names.size() ||
            function.parameter_source_type_names[index].empty()) {
            return std::nullopt;
        }
        return function.parameter_source_type_names[index];
    };

    auto parameter_index = std::size_t {0};
    if (receiver_expression != nullptr) {
        auto lowered_receiver = std::optional<LoweredExpression> {};
        auto expected_receiver_source_type = expected_source_type_for_parameter(0);
        if (function.parameter_types.front() == "ptr" &&
            expected_receiver_source_type.has_value()) {
            auto resolved_expected_receiver_source_type =
                resolved_source_type_alias_name(*expected_receiver_source_type, context.lowering);
            auto sequence = resolved_expected_receiver_source_type.has_value()
                ? dynamic_sequence_source_type(*resolved_expected_receiver_source_type)
                : std::optional<DynamicSequenceSourceType> {};
            auto const is_addressable_receiver =
                (sequence.has_value() && sequence->kind == DynamicSequenceKind::dynamic_array) ||
                (resolved_expected_receiver_source_type.has_value() &&
                 is_record_source_type(*resolved_expected_receiver_source_type, context.lowering));
            if (is_addressable_receiver && receiver_expression->kind == syntax::ExpressionKind::name) {
                auto storage = aggregate_storage_for_name(receiver_expression->text, session.state);
                auto receiver_source_type = session.state.source_type_names.find(receiver_expression->text);
                auto resolved_receiver_source_type = receiver_source_type != session.state.source_type_names.end()
                    ? resolved_source_type_alias_name(receiver_source_type->second, context.lowering)
                    : std::optional<std::string> {};
                if (receiver_source_type != session.state.source_type_names.end() &&
                    resolved_receiver_source_type.has_value() &&
                    resolved_expected_receiver_source_type.has_value() &&
                    *resolved_receiver_source_type == *resolved_expected_receiver_source_type &&
                    storage.has_value()) {
                    lowered_receiver = LoweredExpression {
                        .type = "ptr",
                        .value = std::move(*storage),
                        .signedness = IntegerSignedness::not_integer,
                    };
                }
            } else if (receiver_expression->kind != syntax::ExpressionKind::name) {
                lowered_receiver = lower_addressable_aggregate_receiver_pointer(
                    *receiver_expression,
                    *expected_receiver_source_type,
                    context,
                    session,
                    output
                );
                if (!lowered_receiver.has_value() && is_addressable_receiver) {
                    return std::nullopt;
                }
            }
        }
        if (!lowered_receiver.has_value()) {
            lowered_receiver = lower_expression(
                *receiver_expression,
                function.parameter_types.front(),
                function.parameter_signedness.front(),
                context,
                session,
                output,
                expected_receiver_source_type
            );
        }
        if (!lowered_receiver.has_value()) {
            return std::nullopt;
        }
        lowered_arguments.push_back(std::move(*lowered_receiver));
        parameter_index = 1;
    } else if (lowered_receiver_expression != nullptr) {
        if (function.parameter_types.empty()) {
            return std::nullopt;
        }
        if (function.parameter_types.front() == "ptr" &&
            lowered_receiver_expression->type.starts_with("%record.")) {
            auto storage = spill_aggregate_value_to_temporary_storage(
                *lowered_receiver_expression,
                session,
                output
            );
            if (!storage.has_value()) {
                return std::nullopt;
            }
            lowered_arguments.push_back(LoweredExpression {
                .type = "ptr",
                .value = std::move(*storage),
                .signedness = IntegerSignedness::not_integer,
            });
        } else {
            if (lowered_receiver_expression->type != function.parameter_types.front()) {
                return std::nullopt;
            }
            lowered_arguments.push_back(*lowered_receiver_expression);
        }
        parameter_index = 1;
    }

    for (auto index = std::size_t {0}; index < arguments.size(); ++index) {
        auto const actual_parameter_index = index + parameter_index;
        auto const expected_source_type = expected_source_type_for_parameter(actual_parameter_index);
        auto static_indexed_consumed_name = consumed_static_indexed_aggregate_projection_argument_name(
            arguments[index],
            expected_source_type,
            context,
            session
        );
        if (static_indexed_consumed_name.has_value() &&
            is_owned_binding_consumed(session.state.ownership_transfers, *static_indexed_consumed_name)) {
            record_expression_lowering_failure(
                session.failures,
                ExpressionLoweringFailureReason::unsupported_expression,
                "use after move: " + *static_indexed_consumed_name
            );
            return std::nullopt;
        }
        auto const runtime_indexed_owned_projection =
            is_runtime_indexed_owned_projection_argument(
                arguments[index],
                expected_source_type,
                context,
                session
            );
        auto ownership_transfers_before_argument = session.state.ownership_transfers;
        auto argument = runtime_indexed_owned_projection
            ? lower_runtime_indexed_owned_projection_transfer(
                arguments[index],
                *expected_source_type,
                function.parameter_types[actual_parameter_index],
                function.parameter_signedness[actual_parameter_index],
                context,
                session,
                output
            )
            : lower_expression(
                arguments[index],
                function.parameter_types[actual_parameter_index],
                function.parameter_signedness[actual_parameter_index],
                context,
                session,
                output,
                expected_source_type
            );
        if (!argument.has_value()) {
            return std::nullopt;
        }
        if (runtime_indexed_owned_projection) {
            // The fixed-array slot is already zeroed; concrete leaf plans own remaining cleanup.
            auto consumed_owned_bindings =
                std::move(session.state.ownership_transfers.consumed_owned_bindings);
            session.state.ownership_transfers = std::move(ownership_transfers_before_argument);
            session.state.ownership_transfers.consumed_owned_bindings =
                std::move(consumed_owned_bindings);
        }

        auto promotion = actual_parameter_index >= function.fixed_abi_parameter_count
            ? c_abi_promotion_for(argument->type)
            : CAbiPromotion::none;
        if (function.adapter == CAbiAdapterKind::variadic &&
            promotion == CAbiPromotion::integer_to_i32) {
            auto temporary_name = next_llvm_temporary_name(session.state.next_temporary_index);
            auto instruction =
                argument->signedness == IntegerSignedness::signed_integer ? "sext" : "zext";
            output << "  " << temporary_name << " = " << instruction << " " << argument->type
                   << " " << argument->value << " to i32\n";
            argument = LoweredExpression {
                .type = "i32",
                .value = std::move(temporary_name),
                .signedness = argument->signedness,
            };
        }
        if (function.adapter == CAbiAdapterKind::variadic &&
            promotion == CAbiPromotion::float_to_double) {
            auto temporary_name = next_llvm_temporary_name(session.state.next_temporary_index);
            output << "  " << temporary_name << " = fpext float " << argument->value
                   << " to double\n";
            argument = LoweredExpression {
                .type = "double",
                .value = std::move(temporary_name),
                .signedness = IntegerSignedness::not_integer,
            };
        }
        // Transfer before lowering the next argument, not after assembling the call.
        if (expected_source_type && fixed_array_parameter_owns_record_storage(*expected_source_type, context)) {
            release_moved_owned_cleanup_expression(arguments[index], context.lowering, session.state);
        }
        if (auto consumed_name = consumed_owned_dynamic_array_argument_name(
                arguments[index],
                expected_source_type,
                session
            )) {
            mark_owned_binding_consumed(session.state.ownership_transfers, std::move(*consumed_name));
        }
        if (auto consumed_name = consumed_owned_cleanup_aggregate_argument_name(
                arguments[index],
                expected_source_type,
                context,
                session
            )) {
            mark_owned_binding_consumed(session.state.ownership_transfers, std::move(*consumed_name));
        }
        if (auto consumed_name = consumed_owned_aggregate_projection_argument_name(
                arguments[index],
                expected_source_type,
                context,
                session
            )) {
            mark_owned_binding_consumed(session.state.ownership_transfers, std::move(*consumed_name));
        }
        if (static_indexed_consumed_name.has_value()) {
            mark_owned_binding_consumed(session.state.ownership_transfers, std::move(*static_indexed_consumed_name));
        }
        lowered_arguments.push_back(std::move(*argument));
    }

    return lowered_arguments;
}

}  // namespace

auto lower_call_arguments(
    syntax::ExpressionSyntax const& expression,
    LoweredFunctionSignature const& function,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output
) -> std::optional<std::vector<LoweredExpression>> {
    return lower_call_arguments_impl(
        nullptr,
        nullptr,
        std::span<syntax::ExpressionSyntax const>(expression.arguments.data(), expression.arguments.size()),
        function,
        context,
        session,
        output
    );
}

auto lower_member_call_arguments(
    syntax::ExpressionSyntax const& receiver_expression,
    std::span<syntax::ExpressionSyntax const> arguments,
    LoweredFunctionSignature const& function,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output
) -> std::optional<std::vector<LoweredExpression>> {
    return lower_call_arguments_impl(
        &receiver_expression,
        nullptr,
        arguments,
        function,
        context,
        session,
        output
    );
}

auto lower_member_call_arguments(
    LoweredExpression receiver,
    std::span<syntax::ExpressionSyntax const> arguments,
    LoweredFunctionSignature const& function,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output
) -> std::optional<std::vector<LoweredExpression>> {
    return lower_call_arguments_impl(
        nullptr,
        &receiver,
        arguments,
        function,
        context,
        session,
        output
    );
}

auto emit_value_call(
    std::string temporary_name,
    LoweredFunctionSignature const& function,
    std::vector<LoweredExpression> const& arguments,
    std::ostringstream& output,
    bool guaranteed_tail_call,
    std::string_view tail_result_pointer
) -> LoweredExpression {
    auto const temporary_value = temporary_name;
    if (function.returns_via_sret) {
        auto result_pointer = guaranteed_tail_call
            ? std::string(tail_result_pointer)
            : temporary_name + ".addr";
        if (!guaranteed_tail_call) {
            output << "  " << result_pointer << " = alloca " << function.return_type << "\n";
        }
        output << "  ";
        if (guaranteed_tail_call) {
            output << "musttail ";
        }
        output << "call void @" << function.symbol_name << "(ptr sret(" << function.return_type
               << ") " << result_pointer;
        for (auto const& argument : arguments) {
            output << ", " << argument.type << " " << argument.value;
        }
        output << ")\n";
        if (!guaranteed_tail_call) {
            output << "  " << temporary_name << " = load " << function.return_type << ", ptr "
                   << result_pointer << "\n";
        }
        return LoweredExpression {
            .type = function.return_type,
            .value = guaranteed_tail_call ? std::string {} : temporary_value,
            .signedness = function.return_signedness,
        };
    }

    output << "  " << temporary_name << " = ";
    if (guaranteed_tail_call) {
        output << "musttail ";
    }
    output << "call ";
    append_call_signature(output, function);
    output << " @" << function.symbol_name << "(";
    append_call_arguments(output, arguments);
    output << ")\n";
    return LoweredExpression {
        .type = function.return_type,
        .value = temporary_value,
        .signedness = function.return_signedness,
    };
}

auto emit_void_call(
    LoweredFunctionSignature const& function,
    std::vector<LoweredExpression> const& arguments,
    std::ostringstream& output
) -> void {
    output << "  call ";
    append_call_signature(output, function);
    output << " @" << function.symbol_name << "(";
    append_call_arguments(output, arguments);
    output << ")\n";
}

}  // namespace orison::lowering
