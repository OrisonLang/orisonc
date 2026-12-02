#include "orison/lowering/runtime_index_expression.hpp"
#include "orison/lowering/function_lowering_state.hpp"
#include "orison/lowering/lowering_context.hpp"
#include "orison/lowering/lowering_options.hpp"

#include <cassert>
#include <memory>
#include <string>
#include <utility>

namespace {

auto name(std::string text) -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::name;
    expression.text = std::move(text);
    return expression;
}

auto integer_literal(std::string text) -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::integer_literal;
    expression.text = std::move(text);
    return expression;
}

auto unary(std::string op, orison::syntax::ExpressionSyntax inner) -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::unary;
    expression.text = std::move(op);
    expression.left = std::make_unique<orison::syntax::ExpressionSyntax>(std::move(inner));
    return expression;
}

auto binary(
    orison::syntax::ExpressionSyntax left,
    std::string op,
    orison::syntax::ExpressionSyntax right
) -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::binary;
    expression.text = std::move(op);
    expression.left = std::make_unique<orison::syntax::ExpressionSyntax>(std::move(left));
    expression.right = std::make_unique<orison::syntax::ExpressionSyntax>(std::move(right));
    return expression;
}

auto cast(orison::syntax::ExpressionSyntax inner, std::string type_name) -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::cast;
    expression.text = std::move(type_name);
    expression.left = std::make_unique<orison::syntax::ExpressionSyntax>(std::move(inner));
    return expression;
}

auto call(std::string callee, orison::syntax::ExpressionSyntax argument) -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::call;
    expression.left = std::make_unique<orison::syntax::ExpressionSyntax>(name(std::move(callee)));
    expression.arguments.push_back(std::move(argument));
    return expression;
}

auto member(orison::syntax::ExpressionSyntax left, std::string field) -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::member_access;
    expression.text = std::move(field);
    expression.left = std::make_unique<orison::syntax::ExpressionSyntax>(std::move(left));
    return expression;
}

auto null_safe_member(orison::syntax::ExpressionSyntax left, std::string field) -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::null_safe_member_access;
    expression.text = std::move(field);
    expression.left = std::make_unique<orison::syntax::ExpressionSyntax>(std::move(left));
    return expression;
}

auto index(orison::syntax::ExpressionSyntax left, orison::syntax::ExpressionSyntax index_expression)
    -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::index_access;
    expression.left = std::make_unique<orison::syntax::ExpressionSyntax>(std::move(left));
    expression.arguments.push_back(std::move(index_expression));
    return expression;
}

auto ternary(
    orison::syntax::ExpressionSyntax condition,
    orison::syntax::ExpressionSyntax then_expression,
    orison::syntax::ExpressionSyntax else_expression
) -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::ternary;
    expression.left = std::make_unique<orison::syntax::ExpressionSyntax>(std::move(condition));
    expression.right = std::make_unique<orison::syntax::ExpressionSyntax>(std::move(then_expression));
    expression.alternate = std::make_unique<orison::syntax::ExpressionSyntax>(std::move(else_expression));
    return expression;
}

}  // namespace

int main() {
    using orison::lowering::aggregate_index_owner_suffix;
    using orison::lowering::contains_runtime_indexed_projection;
    using orison::lowering::decimal_integer_literal_text;
    using orison::lowering::folded_integer_index_constant;
    using orison::lowering::folded_uint64_index_constant;
    using orison::lowering::is_runtime_index_expression;
    using orison::lowering::is_pure_runtime_index_expression;
    using orison::lowering::LlvmIrEmissionOptions;
    using orison::lowering::runtime_index_expression_key;
    using orison::lowering::runtime_indexed_member_cleanup_rewrite_enabled;

    assert(runtime_index_expression_key(name("index")) == "index");
    assert(runtime_index_expression_key(integer_literal("7")) == "7");
    assert(decimal_integer_literal_text(integer_literal("7")).value_or("") == "7");
    assert(decimal_integer_literal_text(cast(integer_literal("7"), "UInt64")).value_or("") == "7");
    assert(!decimal_integer_literal_text(name("index")).has_value());
    assert(aggregate_index_owner_suffix(integer_literal("7")) == ".element7");
    assert(aggregate_index_owner_suffix(cast(integer_literal("7"), "UInt64")) == ".element7");
    assert(aggregate_index_owner_suffix(name("index")) == "[index]");
    assert(aggregate_index_owner_suffix(binary(name("index"), "+", name("zero"))) == "[(index + zero)]");
    assert(!is_runtime_index_expression(integer_literal("7")));
    assert(is_runtime_index_expression(name("index")));
    assert(is_pure_runtime_index_expression(name("index")));
    assert(is_pure_runtime_index_expression(binary(name("index"), "+", name("zero"))));
    assert(is_pure_runtime_index_expression(cast(name("index"), "UInt64")));
    assert(is_pure_runtime_index_expression(unary("-", name("offset"))));
    assert(!is_pure_runtime_index_expression(unary("await", name("pending"))));
    assert(!is_pure_runtime_index_expression(call("normalize", name("index"))));
    assert(!is_pure_runtime_index_expression(member(name("item"), "value")));
    assert(!is_pure_runtime_index_expression(index(name("items"), name("index"))));
    assert(!is_pure_runtime_index_expression(ternary(name("flag"), name("left"), name("right"))));
    assert(runtime_index_expression_key(binary(name("index"), "+", name("zero"))) == "(index + zero)");
    assert(runtime_index_expression_key(cast(name("index"), "UInt64")) == "index as UInt64");
    assert(runtime_index_expression_key(unary("not", name("flag"))) == "not flag");
    assert(runtime_index_expression_key(unary("-", name("offset"))) == "-offset");
    assert(runtime_index_expression_key(call("normalize", name("index"))) == "normalize(index)");
    assert(runtime_index_expression_key(member(name("item"), "value")) == "item.value");
    assert(runtime_index_expression_key(null_safe_member(name("user"), "profile")) == "user?.profile");
    assert(runtime_index_expression_key(index(name("items"), name("index"))) == "items[index]");
    assert(
        runtime_index_expression_key(
            index(name("items"), binary(name("index"), "+", integer_literal("1")))
        ) == "items[(index + 1)]"
    );
    assert(
        runtime_index_expression_key(ternary(name("flag"), name("left"), name("right"))) ==
        "(flag ? left : right)"
    );
    assert(!contains_runtime_indexed_projection(index(name("items"), integer_literal("0"))));
    assert(contains_runtime_indexed_projection(index(name("items"), name("index"))));
    assert(contains_runtime_indexed_projection(member(index(name("items"), name("index")), "value")));

    auto state = orison::lowering::FunctionLoweringState {};
    state.immutable_bindings["offset"] = orison::lowering::LoweredExpression {
        .type = "i64",
        .value = "%offset",
        .signedness = orison::lowering::IntegerSignedness::unsigned_integer,
    };
    state.immutable_integer_constant_values["offset"] = "1";
    auto context = orison::lowering::LoweringContext {};
    context.constants["BASE"] = orison::lowering::LoweredModuleConstant {
        .source_type_name = "UInt64",
        .value = orison::lowering::LoweredExpression {
            .type = "i64",
            .value = "2",
            .signedness = orison::lowering::IntegerSignedness::unsigned_integer,
        },
    };
    context.constants["NARROW"] = orison::lowering::LoweredModuleConstant {
        .source_type_name = "UInt32",
        .value = orison::lowering::LoweredExpression {
            .type = "i32",
            .value = "7",
            .signedness = orison::lowering::IntegerSignedness::unsigned_integer,
        },
    };
    context.constants["SIGNED"] = orison::lowering::LoweredModuleConstant {
        .source_type_name = "Int32",
        .value = orison::lowering::LoweredExpression {
            .type = "i32",
            .value = "7",
            .signedness = orison::lowering::IntegerSignedness::signed_integer,
        },
    };
    assert(
        folded_uint64_index_constant(binary(name("BASE"), "+", name("offset")), state, context)
            .value_or(0) == 3
    );
    auto narrow = folded_integer_index_constant(name("NARROW"), state, context);
    assert(narrow.has_value());
    assert(narrow->value == 7);
    assert(narrow->bit_width == 32);
    assert(narrow->signedness == orison::lowering::IntegerSignedness::unsigned_integer);
    auto contextual_right = folded_integer_index_constant(
        binary(name("NARROW"), "+", integer_literal("1")),
        state,
        context
    );
    assert(contextual_right.has_value());
    assert(contextual_right->value == 8);
    assert(contextual_right->bit_width == 32);
    auto contextual_left = folded_integer_index_constant(
        binary(integer_literal("1"), "+", name("NARROW")),
        state,
        context
    );
    assert(contextual_left.has_value());
    assert(contextual_left->value == 8);
    assert(contextual_left->bit_width == 32);
    assert(
        !folded_integer_index_constant(
            binary(name("NARROW"), "+", integer_literal("4294967296")),
            state,
            context
        ).has_value()
    );
    assert(
        !folded_integer_index_constant(
            binary(name("SIGNED"), "+", integer_literal("1")),
            state,
            context
        ).has_value()
    );
    assert(
        !folded_integer_index_constant(binary(name("BASE"), "+", name("NARROW")), state, context)
            .has_value()
    );
    auto widened = folded_integer_index_constant(cast(name("NARROW"), "UInt64"), state, context);
    assert(widened.has_value());
    assert(widened->value == 7);
    assert(widened->bit_width == 64);
    assert(widened->signedness == orison::lowering::IntegerSignedness::unsigned_integer);
    assert(folded_uint64_index_constant(cast(name("NARROW"), "UInt64"), state, context) == 7);
    assert(!folded_integer_index_constant(cast(name("BASE"), "UInt32"), state, context).has_value());
    assert(!folded_integer_index_constant(cast(name("SIGNED"), "UInt64"), state, context).has_value());
    state.mutable_bindings["BASE"] = orison::lowering::MutableBinding {
        .type = orison::lowering::LoweredType {
            .type = "i64",
            .signedness = orison::lowering::IntegerSignedness::unsigned_integer,
        },
        .storage = "%BASE.addr",
    };
    assert(!folded_uint64_index_constant(name("BASE"), state, context).has_value());

    auto partial_options = LlvmIrEmissionOptions {};
    partial_options.enable_runtime_indexed_member_cleanup_ir_mutation_request = true;
    partial_options.enable_runtime_indexed_member_cleanup_production_gate_request = true;
    partial_options.enable_runtime_indexed_member_cleanup_apply_authorization_request = true;
    assert(!runtime_indexed_member_cleanup_rewrite_enabled(partial_options));

    partial_options.enable_runtime_indexed_member_cleanup_rewrite_execution_request = true;
    assert(runtime_indexed_member_cleanup_rewrite_enabled(partial_options));
}
