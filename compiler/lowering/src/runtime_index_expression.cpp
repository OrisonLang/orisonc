#include "orison/lowering/runtime_index_expression.hpp"

#include "orison/lowering/function_lowering_state.hpp"
#include "orison/lowering/lowering_context.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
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

auto folded_uint64_index_constant(
    syntax::ExpressionSyntax const& expression,
    FunctionLoweringState const& state,
    LoweringContext const& context
) -> std::optional<std::uint64_t> {
    using syntax::ExpressionKind;
    if (expression.kind == ExpressionKind::integer_literal) {
        return parsed_uint64_constant(expression.text);
    }
    if (expression.kind == ExpressionKind::name) {
        auto binding = state.immutable_bindings.find(expression.text);
        auto constant = state.immutable_integer_constant_values.find(expression.text);
        if (binding != state.immutable_bindings.end()) {
            return binding->second.type != "i64" ||
                    binding->second.signedness != IntegerSignedness::unsigned_integer ||
                    constant == state.immutable_integer_constant_values.end()
                ? std::nullopt
                : parsed_uint64_constant(constant->second);
        }
        if (state.mutable_bindings.contains(expression.text) ||
            std::ranges::find(state.parameter_names, expression.text) != state.parameter_names.end()) {
            return std::nullopt;
        }
        auto module_constant = context.constants.find(expression.text);
        return module_constant == context.constants.end() ||
                module_constant->second.value.type != "i64" ||
                module_constant->second.value.signedness != IntegerSignedness::unsigned_integer
            ? std::nullopt
            : parsed_uint64_constant(module_constant->second.value.value);
    }
    if (expression.kind == ExpressionKind::cast && expression.left != nullptr &&
        expression.text == "UInt64") {
        return folded_uint64_index_constant(*expression.left, state, context);
    }
    if (expression.kind == ExpressionKind::unary && expression.left != nullptr) {
        auto operand = folded_uint64_index_constant(*expression.left, state, context);
        if (!operand.has_value()) {
            return std::nullopt;
        }
        if (expression.text == "+") return operand;
        if (expression.text == "-") return std::uint64_t {0} - *operand;
        if (expression.text == "bit_not") return ~*operand;
        return std::nullopt;
    }
    if (expression.kind != ExpressionKind::binary || expression.left == nullptr ||
        expression.right == nullptr) {
        return std::nullopt;
    }

    auto left = folded_uint64_index_constant(*expression.left, state, context);
    auto right = folded_uint64_index_constant(*expression.right, state, context);
    if (!left.has_value() || !right.has_value()) {
        return std::nullopt;
    }
    if (expression.text == "+") return *left + *right;
    if (expression.text == "-") return *left - *right;
    if (expression.text == "*") return *left * *right;
    if (expression.text == "/") {
        return *right == 0 ? std::nullopt : std::optional<std::uint64_t> {*left / *right};
    }
    if (expression.text == "%") {
        return *right == 0 ? std::nullopt : std::optional<std::uint64_t> {*left % *right};
    }
    if (expression.text == "bit_and") return *left & *right;
    if (expression.text == "bit_or") return *left | *right;
    if (expression.text == "bit_xor") return *left ^ *right;
    if (expression.text == "shift_left") {
        return *right < 64 ? std::optional {*left << *right} : std::nullopt;
    }
    if (expression.text == "shift_right") {
        return *right < 64 ? std::optional {*left >> *right} : std::nullopt;
    }
    return std::nullopt;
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
