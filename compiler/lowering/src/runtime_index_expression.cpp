#include "orison/lowering/runtime_index_expression.hpp"

#include "orison/lowering/function_lowering_state.hpp"
#include "orison/lowering/lowering_context.hpp"
#include "orison/lowering/source_type_queries.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace orison::lowering {

namespace {

auto parsed_uint64_constant(std::string_view text) -> std::optional<std::uint64_t> {
    auto value = std::uint64_t {0};
    auto const parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || parsed.ec != std::errc {} || parsed.ptr != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

auto integer_bit_width(std::string_view type) -> std::optional<unsigned> {
    if (!type.starts_with("i") || type.size() == 1) {
        return std::nullopt;
    }
    auto width = unsigned {0};
    auto digits = type.substr(1);
    auto const parsed = std::from_chars(digits.data(), digits.data() + digits.size(), width);
    return parsed.ec == std::errc {} && parsed.ptr == digits.data() + digits.size() &&
            width > 0 && width <= 64
        ? std::optional<unsigned> {width}
        : std::nullopt;
}

auto integer_mask(unsigned width) -> std::uint64_t {
    return width == 64
        ? std::numeric_limits<std::uint64_t>::max()
        : (std::uint64_t {1} << width) - 1;
}

auto folded_binding_constant(
    LoweredExpression const& binding,
    std::string_view value
) -> std::optional<FoldedIntegerConstant> {
    auto width = integer_bit_width(binding.type);
    auto parsed = parsed_uint64_constant(value);
    if (!width.has_value() || !parsed.has_value() ||
        binding.signedness == IntegerSignedness::not_integer ||
        *parsed > integer_mask(*width)) {
        return std::nullopt;
    }
    return FoldedIntegerConstant {
        .value = *parsed,
        .bit_width = *width,
        .signedness = binding.signedness,
    };
}

auto folded_integer_literal_as(
    syntax::ExpressionSyntax const& expression,
    FoldedIntegerConstant const& contextual_type
) -> std::optional<FoldedIntegerConstant> {
    if (expression.kind != syntax::ExpressionKind::integer_literal ||
        contextual_type.signedness != IntegerSignedness::unsigned_integer) {
        return std::nullopt;
    }
    auto value = parsed_uint64_constant(expression.text);
    if (!value.has_value() || *value > integer_mask(contextual_type.bit_width)) {
        return std::nullopt;
    }
    return FoldedIntegerConstant {
        .value = *value,
        .bit_width = contextual_type.bit_width,
        .signedness = contextual_type.signedness,
    };
}

auto folded_unsigned_binary(
    std::string_view operation,
    FoldedIntegerConstant const& left,
    FoldedIntegerConstant const& right
) -> std::optional<FoldedIntegerConstant> {
    if (left.bit_width != right.bit_width || left.signedness != right.signedness ||
        left.signedness != IntegerSignedness::unsigned_integer) {
        return std::nullopt;
    }
    auto value = std::uint64_t {0};
    if (operation == "+") value = left.value + right.value;
    else if (operation == "-") value = left.value - right.value;
    else if (operation == "*") value = left.value * right.value;
    else if (operation == "/" && right.value != 0) value = left.value / right.value;
    else if (operation == "%" && right.value != 0) value = left.value % right.value;
    else if (operation == "bit_and") value = left.value & right.value;
    else if (operation == "bit_or") value = left.value | right.value;
    else if (operation == "bit_xor") value = left.value ^ right.value;
    else if (operation == "shift_left" && right.value < left.bit_width) {
        value = left.value << right.value;
    } else if (operation == "shift_right" && right.value < left.bit_width) {
        value = left.value >> right.value;
    } else {
        return std::nullopt;
    }
    return FoldedIntegerConstant {
        .value = value & integer_mask(left.bit_width),
        .bit_width = left.bit_width,
        .signedness = left.signedness,
    };
}

}  // namespace

auto decimal_integer_literal_text(
    syntax::ExpressionSyntax const& expression
) -> std::optional<std::string_view> {
    auto const* index_expression = &expression;
    if (index_expression->kind == syntax::ExpressionKind::cast &&
        index_expression->left != nullptr) {
        index_expression = index_expression->left.get();
    }
    if (index_expression->kind != syntax::ExpressionKind::integer_literal ||
        index_expression->text.empty()) {
        return std::nullopt;
    }

    auto all_decimal_digits = true;
    for (auto const digit : index_expression->text) {
        all_decimal_digits = all_decimal_digits && digit >= '0' && digit <= '9';
    }
    return all_decimal_digits
        ? std::optional<std::string_view> {index_expression->text}
        : std::nullopt;
}

auto folded_integer_index_constant(
    syntax::ExpressionSyntax const& expression,
    FunctionLoweringState const& state,
    LoweringContext const& context
) -> std::optional<FoldedIntegerConstant> {
    using syntax::ExpressionKind;
    if (expression.kind == ExpressionKind::integer_literal) {
        auto value = parsed_uint64_constant(expression.text);
        return value.has_value()
            ? std::optional<FoldedIntegerConstant> {FoldedIntegerConstant {
                .value = *value,
                .bit_width = 64,
                .signedness = IntegerSignedness::unsigned_integer,
            }}
            : std::nullopt;
    }
    if (expression.kind == ExpressionKind::name) {
        auto binding = state.immutable_bindings.find(expression.text);
        auto constant = state.immutable_integer_constant_values.find(expression.text);
        if (binding != state.immutable_bindings.end()) {
            return constant == state.immutable_integer_constant_values.end()
                ? std::nullopt
                : folded_binding_constant(binding->second, constant->second);
        }
        if (state.mutable_bindings.contains(expression.text) ||
            std::ranges::find(state.parameter_names, expression.text) != state.parameter_names.end()) {
            return std::nullopt;
        }
        auto module_constant = context.constants.find(expression.text);
        return module_constant == context.constants.end()
            ? std::nullopt
            : folded_binding_constant(
                module_constant->second.value,
                module_constant->second.value.value
            );
    }
    if (expression.kind == ExpressionKind::cast && expression.left != nullptr) {
        auto target = lowered_type_for_source_type_name(expression.text, context);
        auto target_width = target.has_value() ? integer_bit_width(target->type) : std::nullopt;
        if (!target.has_value() || !target_width.has_value() ||
            target->signedness != IntegerSignedness::unsigned_integer) {
            return std::nullopt;
        }
        if (expression.left->kind == ExpressionKind::integer_literal) {
            auto value = parsed_uint64_constant(expression.left->text);
            if (!value.has_value() || *value > integer_mask(*target_width)) {
                return std::nullopt;
            }
            return FoldedIntegerConstant {
                .value = *value,
                .bit_width = *target_width,
                .signedness = target->signedness,
            };
        }
        auto operand = folded_integer_index_constant(*expression.left, state, context);
        if (!operand.has_value() ||
            operand->signedness != IntegerSignedness::unsigned_integer ||
            operand->bit_width > *target_width) {
            return std::nullopt;
        }
        return FoldedIntegerConstant {
            .value = operand->value,
            .bit_width = *target_width,
            .signedness = target->signedness,
        };
    }
    if (expression.kind == ExpressionKind::unary && expression.left != nullptr) {
        auto operand = folded_integer_index_constant(*expression.left, state, context);
        if (!operand.has_value() || operand->signedness != IntegerSignedness::unsigned_integer) {
            return std::nullopt;
        }
        if (expression.text == "+") return operand;
        if (expression.text == "-") operand->value = (0 - operand->value) & integer_mask(operand->bit_width);
        else if (expression.text == "bit_not") operand->value = ~operand->value & integer_mask(operand->bit_width);
        else return std::nullopt;
        return operand;
    }
    if (expression.kind != ExpressionKind::binary || expression.left == nullptr ||
        expression.right == nullptr) {
        return std::nullopt;
    }

    auto left = std::optional<FoldedIntegerConstant> {};
    auto right = std::optional<FoldedIntegerConstant> {};
    if (expression.left->kind == ExpressionKind::integer_literal &&
        expression.right->kind != ExpressionKind::integer_literal) {
        right = folded_integer_index_constant(*expression.right, state, context);
        if (right.has_value()) {
            left = folded_integer_literal_as(*expression.left, *right);
        }
    } else if (expression.right->kind == ExpressionKind::integer_literal &&
               expression.left->kind != ExpressionKind::integer_literal) {
        left = folded_integer_index_constant(*expression.left, state, context);
        if (left.has_value()) {
            right = folded_integer_literal_as(*expression.right, *left);
        }
    } else {
        left = folded_integer_index_constant(*expression.left, state, context);
        right = folded_integer_index_constant(*expression.right, state, context);
    }
    if (!left.has_value() || !right.has_value()) {
        return std::nullopt;
    }
    return folded_unsigned_binary(expression.text, *left, *right);
}

auto folded_uint64_index_constant(
    syntax::ExpressionSyntax const& expression,
    FunctionLoweringState const& state,
    LoweringContext const& context
) -> std::optional<std::uint64_t> {
    auto constant = folded_integer_index_constant(expression, state, context);
    return constant.has_value() && constant->bit_width == 64 &&
            constant->signedness == IntegerSignedness::unsigned_integer
        ? std::optional<std::uint64_t> {constant->value}
        : std::nullopt;
}

auto is_runtime_index_expression(
    syntax::ExpressionSyntax const& expression
) -> bool {
    return !decimal_integer_literal_text(expression).has_value();
}

auto is_pure_runtime_index_expression(
    syntax::ExpressionSyntax const& expression
) -> bool {
    using syntax::ExpressionKind;
    switch (expression.kind) {
    case ExpressionKind::name:
    case ExpressionKind::integer_literal:
    case ExpressionKind::float_literal:
    case ExpressionKind::string_literal:
    case ExpressionKind::boolean_literal:
        return true;
    case ExpressionKind::unary:
        return expression.text != "await" && expression.left != nullptr &&
            is_pure_runtime_index_expression(*expression.left);
    case ExpressionKind::cast:
        return expression.left != nullptr && is_pure_runtime_index_expression(*expression.left);
    case ExpressionKind::binary:
        return expression.left != nullptr && expression.right != nullptr &&
            is_pure_runtime_index_expression(*expression.left) &&
            is_pure_runtime_index_expression(*expression.right);
    case ExpressionKind::array_literal:
    case ExpressionKind::task:
    case ExpressionKind::thread:
    case ExpressionKind::call:
    case ExpressionKind::member_access:
    case ExpressionKind::null_safe_member_access:
    case ExpressionKind::index_access:
    case ExpressionKind::ternary:
        return false;
    }
    return false;
}

auto aggregate_index_owner_suffix(
    syntax::ExpressionSyntax const& expression
) -> std::string {
    if (auto literal_text = decimal_integer_literal_text(expression)) {
        return ".element" + std::string {*literal_text};
    }
    return "[" + runtime_index_expression_key(expression) + "]";
}

auto contains_runtime_indexed_projection(
    syntax::ExpressionSyntax const& expression
) -> bool {
    if (expression.kind == syntax::ExpressionKind::index_access &&
        !expression.arguments.empty() &&
        is_runtime_index_expression(expression.arguments.front())) {
        return true;
    }
    if (expression.left != nullptr && contains_runtime_indexed_projection(*expression.left)) {
        return true;
    }
    if (expression.right != nullptr && contains_runtime_indexed_projection(*expression.right)) {
        return true;
    }
    if (expression.alternate != nullptr && contains_runtime_indexed_projection(*expression.alternate)) {
        return true;
    }
    return std::ranges::any_of(expression.arguments, contains_runtime_indexed_projection);
}

auto runtime_index_expression_key(
    syntax::ExpressionSyntax const& expression
) -> std::string {
    using syntax::ExpressionKind;
    switch (expression.kind) {
    case ExpressionKind::name:
    case ExpressionKind::integer_literal:
    case ExpressionKind::float_literal:
    case ExpressionKind::string_literal:
    case ExpressionKind::boolean_literal:
        return expression.text;
    case ExpressionKind::array_literal: {
        auto rendered = std::string {"["};
        for (auto index = std::size_t {0}; index < expression.arguments.size(); ++index) {
            if (index != 0) {
                rendered += ", ";
            }
            rendered += runtime_index_expression_key(expression.arguments[index]);
        }
        rendered += "]";
        return rendered;
    }
    case ExpressionKind::unary:
        if (expression.left == nullptr) {
            return expression.text.empty() ? std::string {"<computed>"} : expression.text;
        }
        if (expression.text == "not" || expression.text == "bit_not" || expression.text == "await") {
            return expression.text + " " + runtime_index_expression_key(*expression.left);
        }
        return expression.text + runtime_index_expression_key(*expression.left);
    case ExpressionKind::cast:
        if (expression.left == nullptr) {
            return expression.text.empty() ? std::string {"<computed>"} : expression.text;
        }
        return runtime_index_expression_key(*expression.left) + " as " + expression.text;
    case ExpressionKind::call: {
        if (expression.left == nullptr) {
            return expression.text.empty() ? std::string {"<computed>"} : expression.text;
        }
        auto rendered = runtime_index_expression_key(*expression.left) + "(";
        for (auto index = std::size_t {0}; index < expression.arguments.size(); ++index) {
            if (index != 0) {
                rendered += ", ";
            }
            rendered += runtime_index_expression_key(expression.arguments[index]);
        }
        rendered += ")";
        return rendered;
    }
    case ExpressionKind::member_access:
        if (expression.left == nullptr) {
            return expression.text;
        }
        return runtime_index_expression_key(*expression.left) + "." + expression.text;
    case ExpressionKind::null_safe_member_access:
        if (expression.left == nullptr) {
            return expression.text;
        }
        return runtime_index_expression_key(*expression.left) + "?." + expression.text;
    case ExpressionKind::index_access:
        if (expression.left == nullptr || expression.arguments.empty()) {
            return expression.text.empty() ? std::string {"<computed>"} : expression.text;
        }
        return runtime_index_expression_key(*expression.left) + "[" +
            runtime_index_expression_key(expression.arguments.front()) + "]";
    case ExpressionKind::binary:
        if (expression.left == nullptr || expression.right == nullptr) {
            return expression.text.empty() ? std::string {"<computed>"} : expression.text;
        }
        return "(" + runtime_index_expression_key(*expression.left) + " " + expression.text + " " +
            runtime_index_expression_key(*expression.right) + ")";
    case ExpressionKind::ternary:
        if (expression.left == nullptr || expression.right == nullptr || expression.alternate == nullptr) {
            return expression.text.empty() ? std::string {"<computed>"} : expression.text;
        }
        return "(" + runtime_index_expression_key(*expression.left) + " ? " +
            runtime_index_expression_key(*expression.right) + " : " +
            runtime_index_expression_key(*expression.alternate) + ")";
    case ExpressionKind::task:
    case ExpressionKind::thread:
        return expression.text.empty() ? std::string {"<computed>"} : expression.text;
    }
    return expression.text.empty() ? std::string {"<computed>"} : expression.text;
}

}  // namespace orison::lowering
