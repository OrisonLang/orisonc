#pragma once

#include "orison/lowering/type_lowering.hpp"
#include "orison/syntax/module_parser.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace orison::lowering {

struct FunctionLoweringState;
struct LoweringContext;

struct FoldedIntegerConstant {
    std::uint64_t value = 0;
    unsigned bit_width = 0;
    IntegerSignedness signedness = IntegerSignedness::not_integer;

    auto operator==(FoldedIntegerConstant const&) const -> bool = default;
};

auto runtime_index_expression_key(syntax::ExpressionSyntax const& expression) -> std::string;

auto decimal_integer_literal_text(
    syntax::ExpressionSyntax const& expression
) -> std::optional<std::string_view>;

auto folded_integer_index_constant(
    syntax::ExpressionSyntax const& expression,
    FunctionLoweringState const& state,
    LoweringContext const& context
) -> std::optional<FoldedIntegerConstant>;

auto folded_uint64_index_constant(
    syntax::ExpressionSyntax const& expression,
    FunctionLoweringState const& state,
    LoweringContext const& context
) -> std::optional<std::uint64_t>;

auto aggregate_index_owner_suffix(syntax::ExpressionSyntax const& expression) -> std::string;

auto is_runtime_index_expression(syntax::ExpressionSyntax const& expression) -> bool;

auto is_pure_runtime_index_expression(syntax::ExpressionSyntax const& expression) -> bool;

auto contains_runtime_indexed_projection(syntax::ExpressionSyntax const& expression) -> bool;

}  // namespace orison::lowering
