#include "orison/lowering/source_type_queries.hpp"
#include "orison/lowering/lowering_options.hpp"

#include <cassert>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

enum class OwnerReadScalarShape {
    binary,
    cast,
    unary,
};

auto name(std::string text) -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::name;
    expression.text = std::move(text);
    return expression;
}

auto member(orison::syntax::ExpressionSyntax left, std::string text) -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::member_access;
    expression.text = std::move(text);
    expression.left = std::make_unique<orison::syntax::ExpressionSyntax>(std::move(left));
    return expression;
}

auto null_safe_member(orison::syntax::ExpressionSyntax left, std::string text) -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::null_safe_member_access;
    expression.text = std::move(text);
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

auto index(orison::syntax::ExpressionSyntax left) -> orison::syntax::ExpressionSyntax {
    auto zero = orison::syntax::ExpressionSyntax {};
    zero.kind = orison::syntax::ExpressionKind::integer_literal;
    zero.text = "0";
    return index(std::move(left), std::move(zero));
}

auto call(std::string function_name) -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::call;
    expression.left = std::make_unique<orison::syntax::ExpressionSyntax>(name(std::move(function_name)));
    return expression;
}

auto call(std::string function_name, orison::syntax::ExpressionSyntax argument)
    -> orison::syntax::ExpressionSyntax {
    auto expression = call(std::move(function_name));
    expression.arguments.push_back(std::move(argument));
    return expression;
}

auto call(
    std::string function_name,
    orison::syntax::ExpressionSyntax first_argument,
    orison::syntax::ExpressionSyntax second_argument
) -> orison::syntax::ExpressionSyntax {
    auto expression = call(std::move(function_name));
    expression.arguments.push_back(std::move(first_argument));
    expression.arguments.push_back(std::move(second_argument));
    return expression;
}

auto cast(orison::syntax::ExpressionSyntax operand, std::string type_name) -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::cast;
    expression.text = std::move(type_name);
    expression.left = std::make_unique<orison::syntax::ExpressionSyntax>(std::move(operand));
    return expression;
}

auto unary(std::string operator_text, orison::syntax::ExpressionSyntax operand) -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::unary;
    expression.text = std::move(operator_text);
    expression.left = std::make_unique<orison::syntax::ExpressionSyntax>(std::move(operand));
    return expression;
}

auto binary(
    orison::syntax::ExpressionSyntax left,
    std::string operator_text,
    orison::syntax::ExpressionSyntax right
) -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::binary;
    expression.text = std::move(operator_text);
    expression.left = std::make_unique<orison::syntax::ExpressionSyntax>(std::move(left));
    expression.right = std::make_unique<orison::syntax::ExpressionSyntax>(std::move(right));
    return expression;
}

auto integer_literal(std::string text) -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::integer_literal;
    expression.text = std::move(text);
    return expression;
}

auto boolean_literal(bool value) -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::boolean_literal;
    expression.text = value ? "true" : "false";
    return expression;
}

auto owner_read_scalar_expression(OwnerReadScalarShape shape) -> orison::syntax::ExpressionSyntax {
    auto owner_read = index(name("items"), integer_literal("0"));
    switch (shape) {
        case OwnerReadScalarShape::binary:
            return binary(std::move(owner_read), "+", integer_literal("1"));
        case OwnerReadScalarShape::cast:
            return cast(std::move(owner_read), "Int64");
        case OwnerReadScalarShape::unary:
            return unary("-", std::move(owner_read));
    }

    return integer_literal("0");
}

auto record_constructor(std::string record_name) -> orison::syntax::ExpressionSyntax {
    auto expression = call(std::move(record_name));
    expression.arguments.push_back(cast(integer_literal("1"), "UInt32"));
    return expression;
}

auto array_literal(std::vector<orison::syntax::ExpressionSyntax> elements)
    -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::array_literal;
    expression.arguments = std::move(elements);
    return expression;
}

auto array_literal(
    orison::syntax::ExpressionSyntax first,
    orison::syntax::ExpressionSyntax second
) -> orison::syntax::ExpressionSyntax {
    auto elements = std::vector<orison::syntax::ExpressionSyntax> {};
    elements.push_back(std::move(first));
    elements.push_back(std::move(second));
    return array_literal(std::move(elements));
}

auto expression_statement(orison::syntax::ExpressionSyntax expression) -> orison::syntax::StatementSyntax {
    auto statement = orison::syntax::StatementSyntax {};
    statement.kind = orison::syntax::StatementKind::expression_statement;
    statement.expression = std::move(expression);
    return statement;
}

auto harmless_int64_marker_statement() -> orison::syntax::StatementSyntax {
    auto statement = orison::syntax::StatementSyntax {};
    statement.kind = orison::syntax::StatementKind::var_binding;
    statement.name = "marker";
    statement.annotated_type = orison::syntax::TypeSyntax {.name = "Int64"};
    statement.expression = integer_literal("1");
    return statement;
}

auto dynamic_array_uint32_parameter(std::string parameter_name = "items") -> orison::syntax::ParameterSyntax {
    return orison::syntax::ParameterSyntax {
        .name = std::move(parameter_name),
        .type = orison::syntax::TypeSyntax {.name = "DynamicArray<UInt32>"},
    };
}

auto payload_box_parameter(std::string parameter_name = "box") -> orison::syntax::ParameterSyntax {
    return orison::syntax::ParameterSyntax {
        .name = std::move(parameter_name),
        .type = orison::syntax::TypeSyntax {.name = "PayloadBox"},
    };
}

auto outer_payload_box_parameter(std::string parameter_name = "box") -> orison::syntax::ParameterSyntax {
    return orison::syntax::ParameterSyntax {
        .name = std::move(parameter_name),
        .type = orison::syntax::TypeSyntax {.name = "OuterPayloadBox"},
    };
}

auto holder_parameter(std::string parameter_name = "holder") -> orison::syntax::ParameterSyntax {
    return orison::syntax::ParameterSyntax {
        .name = std::move(parameter_name),
        .type = orison::syntax::TypeSyntax {.name = "Holder"},
    };
}

auto packet_parameter(std::string parameter_name = "packet") -> orison::syntax::ParameterSyntax {
    return orison::syntax::ParameterSyntax {
        .name = std::move(parameter_name),
        .type = orison::syntax::TypeSyntax {.name = "Packet"},
    };
}

auto register_payload_box_forwarding_signature(
    orison::lowering::LoweringContext& context,
    std::string function_name,
    std::size_t parameter_count = 1
) -> void {
    auto symbol_name = function_name;
    auto parameter_types = std::vector<std::string> {};
    auto parameter_source_type_names = std::vector<std::string> {};
    auto parameter_signedness = std::vector<orison::lowering::IntegerSignedness> {};
    parameter_types.reserve(parameter_count);
    parameter_source_type_names.reserve(parameter_count);
    parameter_signedness.reserve(parameter_count);
    for (auto index = std::size_t {0}; index < parameter_count; ++index) {
        parameter_types.push_back("%record.PayloadBox");
        parameter_source_type_names.push_back("PayloadBox");
        parameter_signedness.push_back(orison::lowering::IntegerSignedness::not_integer);
    }
    context.functions.emplace(std::move(function_name), orison::lowering::LoweredFunctionSignature {
        .return_type = "%record.PayloadBox",
        .source_return_type_name = "PayloadBox",
        .return_signedness = orison::lowering::IntegerSignedness::not_integer,
        .parameter_types = std::move(parameter_types),
        .parameter_source_type_names = std::move(parameter_source_type_names),
        .parameter_signedness = std::move(parameter_signedness),
        .symbol_name = std::move(symbol_name),
    });
}

auto register_outer_payload_box_forwarding_signature(
    orison::lowering::LoweringContext& context,
    std::string function_name,
    std::size_t parameter_count = 1
) -> void {
    auto symbol_name = function_name;
    auto parameter_types = std::vector<std::string> {};
    auto parameter_source_type_names = std::vector<std::string> {};
    auto parameter_signedness = std::vector<orison::lowering::IntegerSignedness> {};
    parameter_types.reserve(parameter_count);
    parameter_source_type_names.reserve(parameter_count);
    parameter_signedness.reserve(parameter_count);
    for (auto index = std::size_t {0}; index < parameter_count; ++index) {
        parameter_types.push_back("%record.OuterPayloadBox");
        parameter_source_type_names.push_back("OuterPayloadBox");
        parameter_signedness.push_back(orison::lowering::IntegerSignedness::not_integer);
    }
    context.functions.emplace(std::move(function_name), orison::lowering::LoweredFunctionSignature {
        .return_type = "%record.OuterPayloadBox",
        .source_return_type_name = "OuterPayloadBox",
        .return_signedness = orison::lowering::IntegerSignedness::not_integer,
        .parameter_types = std::move(parameter_types),
        .parameter_source_type_names = std::move(parameter_source_type_names),
        .parameter_signedness = std::move(parameter_signedness),
        .symbol_name = std::move(symbol_name),
    });
}

auto register_holder_forwarding_signature(
    orison::lowering::LoweringContext& context,
    std::string function_name,
    std::size_t parameter_count = 1
) -> void {
    auto symbol_name = function_name;
    auto parameter_types = std::vector<std::string> {};
    auto parameter_source_type_names = std::vector<std::string> {};
    auto parameter_signedness = std::vector<orison::lowering::IntegerSignedness> {};
    parameter_types.reserve(parameter_count);
    parameter_source_type_names.reserve(parameter_count);
    parameter_signedness.reserve(parameter_count);
    for (auto index = std::size_t {0}; index < parameter_count; ++index) {
        parameter_types.push_back("%record.Holder");
        parameter_source_type_names.push_back("Holder");
        parameter_signedness.push_back(orison::lowering::IntegerSignedness::not_integer);
    }
    context.functions.emplace(std::move(function_name), orison::lowering::LoweredFunctionSignature {
        .return_type = "%record.Holder",
        .source_return_type_name = "Holder",
        .return_signedness = orison::lowering::IntegerSignedness::not_integer,
        .parameter_types = std::move(parameter_types),
        .parameter_source_type_names = std::move(parameter_source_type_names),
        .parameter_signedness = std::move(parameter_signedness),
        .symbol_name = std::move(symbol_name),
    });
}

auto register_packet_forwarding_signature(
    orison::lowering::LoweringContext& context,
    std::string function_name,
    std::size_t parameter_count = 1
) -> void {
    auto symbol_name = function_name;
    auto parameter_types = std::vector<std::string> {};
    auto parameter_source_type_names = std::vector<std::string> {};
    auto parameter_signedness = std::vector<orison::lowering::IntegerSignedness> {};
    parameter_types.reserve(parameter_count);
    parameter_source_type_names.reserve(parameter_count);
    parameter_signedness.reserve(parameter_count);
    for (auto index = std::size_t {0}; index < parameter_count; ++index) {
        parameter_types.push_back("%choice.Packet");
        parameter_source_type_names.push_back("Packet");
        parameter_signedness.push_back(orison::lowering::IntegerSignedness::not_integer);
    }
    context.functions.emplace(std::move(function_name), orison::lowering::LoweredFunctionSignature {
        .return_type = "%choice.Packet",
        .source_return_type_name = "Packet",
        .return_signedness = orison::lowering::IntegerSignedness::not_integer,
        .parameter_types = std::move(parameter_types),
        .parameter_source_type_names = std::move(parameter_source_type_names),
        .parameter_signedness = std::move(parameter_signedness),
        .symbol_name = std::move(symbol_name),
    });
}

auto register_dynamic_array_forwarding_signature(
    orison::lowering::LoweringContext& context,
    std::string function_name,
    std::size_t parameter_count = 1
) -> void {
    auto symbol_name = function_name;
    auto parameter_types = std::vector<std::string> {};
    auto parameter_source_type_names = std::vector<std::string> {};
    auto parameter_signedness = std::vector<orison::lowering::IntegerSignedness> {};
    parameter_types.reserve(parameter_count);
    parameter_source_type_names.reserve(parameter_count);
    parameter_signedness.reserve(parameter_count);
    for (auto index = std::size_t {0}; index < parameter_count; ++index) {
        parameter_types.push_back(std::string {orison::lowering::dynamic_array_descriptor_llvm_type()});
        parameter_source_type_names.push_back("DynamicArray<UInt32>");
        parameter_signedness.push_back(orison::lowering::IntegerSignedness::not_integer);
    }
    context.functions.emplace(std::move(function_name), orison::lowering::LoweredFunctionSignature {
        .return_type = std::string {orison::lowering::dynamic_array_descriptor_llvm_type()},
        .source_return_type_name = "DynamicArray<UInt32>",
        .return_signedness = orison::lowering::IntegerSignedness::not_integer,
        .parameter_types = std::move(parameter_types),
        .parameter_source_type_names = std::move(parameter_source_type_names),
        .parameter_signedness = std::move(parameter_signedness),
        .symbol_name = std::move(symbol_name),
    });
}

auto register_payload_box_dynamic_array_projection_signature(
    orison::lowering::LoweringContext& context,
    std::string function_name
) -> void {
    auto symbol_name = function_name;
    context.functions.emplace(std::move(function_name), orison::lowering::LoweredFunctionSignature {
        .return_type = std::string {orison::lowering::dynamic_array_descriptor_llvm_type()},
        .source_return_type_name = "DynamicArray<UInt32>",
        .return_signedness = orison::lowering::IntegerSignedness::not_integer,
        .parameter_types = {"%record.PayloadBox"},
        .parameter_source_type_names = {"PayloadBox"},
        .parameter_signedness = {orison::lowering::IntegerSignedness::not_integer},
        .symbol_name = std::move(symbol_name),
    });
}

auto direct_dynamic_array_forwarding_function(std::string function_name) -> orison::syntax::FunctionSyntax {
    auto function = orison::syntax::FunctionSyntax {};
    function.name = std::move(function_name);
    function.parameters.push_back(dynamic_array_uint32_parameter());
    function.body_statements.push_back(expression_statement(name("items")));
    return function;
}

auto call_dynamic_array_forwarding_function(
    std::string function_name,
    std::string target_function_name
) -> orison::syntax::FunctionSyntax {
    auto function = orison::syntax::FunctionSyntax {};
    function.name = std::move(function_name);
    function.parameters.push_back(dynamic_array_uint32_parameter());
    function.body_statements.push_back(expression_statement(call(std::move(target_function_name), name("items"))));
    return function;
}

auto direct_payload_box_forwarding_function(std::string function_name) -> orison::syntax::FunctionSyntax {
    auto function = orison::syntax::FunctionSyntax {};
    function.name = std::move(function_name);
    function.parameters.push_back(payload_box_parameter());
    function.body_statements.push_back(expression_statement(name("box")));
    return function;
}

auto direct_payload_box_forwarding_function_with_harmless_local(std::string function_name)
    -> orison::syntax::FunctionSyntax {
    auto function = orison::syntax::FunctionSyntax {};
    function.name = std::move(function_name);
    function.parameters.push_back(payload_box_parameter());
    function.body_statements.push_back(harmless_int64_marker_statement());
    function.body_statements.push_back(expression_statement(name("box")));
    return function;
}

auto direct_outer_payload_box_forwarding_function(std::string function_name) -> orison::syntax::FunctionSyntax {
    auto function = orison::syntax::FunctionSyntax {};
    function.name = std::move(function_name);
    function.parameters.push_back(outer_payload_box_parameter());
    function.body_statements.push_back(expression_statement(name("box")));
    return function;
}

auto direct_outer_payload_box_forwarding_function_with_harmless_local(std::string function_name)
    -> orison::syntax::FunctionSyntax {
    auto function = orison::syntax::FunctionSyntax {};
    function.name = std::move(function_name);
    function.parameters.push_back(outer_payload_box_parameter());
    function.body_statements.push_back(harmless_int64_marker_statement());
    function.body_statements.push_back(expression_statement(name("box")));
    return function;
}

auto direct_holder_forwarding_function(std::string function_name) -> orison::syntax::FunctionSyntax {
    auto function = orison::syntax::FunctionSyntax {};
    function.name = std::move(function_name);
    function.parameters.push_back(holder_parameter());
    function.body_statements.push_back(expression_statement(name("holder")));
    return function;
}

auto direct_holder_forwarding_function_with_harmless_local(std::string function_name)
    -> orison::syntax::FunctionSyntax {
    auto function = orison::syntax::FunctionSyntax {};
    function.name = std::move(function_name);
    function.parameters.push_back(holder_parameter());
    function.body_statements.push_back(harmless_int64_marker_statement());
    function.body_statements.push_back(expression_statement(name("holder")));
    return function;
}

auto direct_packet_forwarding_function(std::string function_name) -> orison::syntax::FunctionSyntax {
    auto function = orison::syntax::FunctionSyntax {};
    function.name = std::move(function_name);
    function.parameters.push_back(packet_parameter());
    function.body_statements.push_back(expression_statement(name("packet")));
    return function;
}

auto direct_packet_forwarding_function_with_harmless_local(std::string function_name)
    -> orison::syntax::FunctionSyntax {
    auto function = orison::syntax::FunctionSyntax {};
    function.name = std::move(function_name);
    function.parameters.push_back(packet_parameter());
    function.body_statements.push_back(harmless_int64_marker_statement());
    function.body_statements.push_back(expression_statement(name("packet")));
    return function;
}

auto let_statement(std::string name, orison::syntax::ExpressionSyntax expression)
    -> orison::syntax::StatementSyntax {
    auto statement = orison::syntax::StatementSyntax {};
    statement.kind = orison::syntax::StatementKind::let_binding;
    statement.name = std::move(name);
    statement.expression = std::move(expression);
    return statement;
}

auto dynamic_array_var_statement(std::string name, orison::syntax::ExpressionSyntax expression)
    -> orison::syntax::StatementSyntax {
    auto statement = orison::syntax::StatementSyntax {};
    statement.kind = orison::syntax::StatementKind::var_binding;
    statement.name = std::move(name);
    statement.annotated_type = orison::syntax::TypeSyntax {.name = "DynamicArray<UInt32>"};
    statement.expression = std::move(expression);
    return statement;
}

auto dynamic_array_let_statement(std::string name, orison::syntax::ExpressionSyntax expression)
    -> orison::syntax::StatementSyntax {
    auto statement = orison::syntax::StatementSyntax {};
    statement.kind = orison::syntax::StatementKind::let_binding;
    statement.name = std::move(name);
    statement.annotated_type = orison::syntax::TypeSyntax {.name = "DynamicArray<UInt32>"};
    statement.expression = std::move(expression);
    return statement;
}

auto int64_var_statement(std::string name, orison::syntax::ExpressionSyntax expression)
    -> orison::syntax::StatementSyntax {
    auto statement = orison::syntax::StatementSyntax {};
    statement.kind = orison::syntax::StatementKind::var_binding;
    statement.name = std::move(name);
    statement.annotated_type = orison::syntax::TypeSyntax {.name = "Int64"};
    statement.expression = std::move(expression);
    return statement;
}

auto assignment_statement(orison::syntax::ExpressionSyntax target, orison::syntax::ExpressionSyntax expression)
    -> orison::syntax::StatementSyntax {
    auto statement = orison::syntax::StatementSyntax {};
    statement.kind = orison::syntax::StatementKind::assignment_statement;
    statement.assignment_target = std::move(target);
    statement.expression = std::move(expression);
    statement.assignment_operator = "=";
    return statement;
}

auto two_statement_block(
    orison::syntax::StatementSyntax first,
    orison::syntax::StatementSyntax second
) -> std::vector<orison::syntax::StatementSyntax> {
    auto statements = std::vector<orison::syntax::StatementSyntax> {};
    statements.push_back(std::move(first));
    statements.push_back(std::move(second));
    return statements;
}

auto three_statement_block(
    orison::syntax::StatementSyntax first,
    orison::syntax::StatementSyntax second,
    orison::syntax::StatementSyntax third
) -> std::vector<orison::syntax::StatementSyntax> {
    auto statements = std::vector<orison::syntax::StatementSyntax> {};
    statements.push_back(std::move(first));
    statements.push_back(std::move(second));
    statements.push_back(std::move(third));
    return statements;
}

auto four_statement_block(
    orison::syntax::StatementSyntax first,
    orison::syntax::StatementSyntax second,
    orison::syntax::StatementSyntax third,
    orison::syntax::StatementSyntax fourth
) -> std::vector<orison::syntax::StatementSyntax> {
    auto statements = std::vector<orison::syntax::StatementSyntax> {};
    statements.push_back(std::move(first));
    statements.push_back(std::move(second));
    statements.push_back(std::move(third));
    statements.push_back(std::move(fourth));
    return statements;
}

auto one_statement_block(orison::syntax::StatementSyntax statement)
    -> std::vector<orison::syntax::StatementSyntax> {
    auto statements = std::vector<orison::syntax::StatementSyntax> {};
    statements.push_back(std::move(statement));
    return statements;
}

auto if_statement(
    std::vector<orison::syntax::StatementSyntax> then_statements,
    std::vector<orison::syntax::StatementSyntax> else_statements
) -> orison::syntax::StatementSyntax {
    auto statement = orison::syntax::StatementSyntax {};
    statement.kind = orison::syntax::StatementKind::if_statement;
    statement.expression = name("flag");
    statement.nested_statements = std::move(then_statements);
    statement.alternate_statements = std::move(else_statements);
    return statement;
}

auto switch_statement(
    std::vector<orison::syntax::StatementSyntax> first_case,
    std::vector<orison::syntax::StatementSyntax> second_case
) -> orison::syntax::StatementSyntax {
    auto first_case_pointers = std::vector<std::unique_ptr<orison::syntax::StatementSyntax>> {};
    first_case_pointers.reserve(first_case.size());
    for (auto& case_statement : first_case) {
        first_case_pointers.push_back(
            std::make_unique<orison::syntax::StatementSyntax>(std::move(case_statement))
        );
    }

    auto second_case_pointers = std::vector<std::unique_ptr<orison::syntax::StatementSyntax>> {};
    second_case_pointers.reserve(second_case.size());
    for (auto& case_statement : second_case) {
        second_case_pointers.push_back(
            std::make_unique<orison::syntax::StatementSyntax>(std::move(case_statement))
        );
    }

    auto statement = orison::syntax::StatementSyntax {};
    statement.kind = orison::syntax::StatementKind::switch_statement;
    statement.expression = name("selector");
    statement.switch_cases.push_back(orison::syntax::SwitchCaseSyntax {
        .is_default = false,
        .pattern = integer_literal("0"),
        .statements = std::move(first_case_pointers),
    });
    statement.switch_cases.push_back(orison::syntax::SwitchCaseSyntax {
        .is_default = true,
        .pattern = {},
        .statements = std::move(second_case_pointers),
    });
    return statement;
}

auto method_call(orison::syntax::ExpressionSyntax receiver, std::string method_name)
    -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::call;
    expression.left = std::make_unique<orison::syntax::ExpressionSyntax>();
    expression.left->kind = orison::syntax::ExpressionKind::member_access;
    expression.left->text = std::move(method_name);
    expression.left->left = std::make_unique<orison::syntax::ExpressionSyntax>(std::move(receiver));
    return expression;
}

auto null_safe_method_call(
    orison::syntax::ExpressionSyntax receiver,
    std::string method_name,
    orison::syntax::ExpressionSyntax argument
) -> orison::syntax::ExpressionSyntax {
    auto expression = orison::syntax::ExpressionSyntax {};
    expression.kind = orison::syntax::ExpressionKind::call;
    expression.left = std::make_unique<orison::syntax::ExpressionSyntax>();
    expression.left->kind = orison::syntax::ExpressionKind::null_safe_member_access;
    expression.left->text = std::move(method_name);
    expression.left->left = std::make_unique<orison::syntax::ExpressionSyntax>(std::move(receiver));
    expression.arguments.push_back(std::move(argument));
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

auto holders_element_zero_items() -> orison::syntax::ExpressionSyntax {
    return member(index(name("holders")), "items");
}

auto holders_cast_element_zero_items() -> orison::syntax::ExpressionSyntax {
    return member(index(name("holders"), cast(integer_literal("0"), "UInt64")), "items");
}

auto grid_element_one_zero_items() -> orison::syntax::ExpressionSyntax {
    return member(index(index(name("grid"), integer_literal("1")), integer_literal("0")), "items");
}

auto grid_cast_element_one_zero_items() -> orison::syntax::ExpressionSyntax {
    return member(
        index(
            index(name("grid"), cast(integer_literal("1"), "UInt64")),
            cast(integer_literal("0"), "UInt64")
        ),
        "items"
    );
}

}  // namespace

int main() {
    auto computed_cleanup_insertion_options = orison::lowering::LlvmIrEmissionOptions {};
    assert(orison::lowering::computed_dynamic_array_cleanup_call_insertion_capability(
        computed_cleanup_insertion_options
    ).enabled);
    computed_cleanup_insertion_options.enable_computed_dynamic_array_local_cleanup_call_insertion = false;
    assert(!orison::lowering::computed_dynamic_array_cleanup_call_insertion_capability(
        computed_cleanup_insertion_options
    ).enabled);
    computed_cleanup_insertion_options.fixture_authorize_computed_dynamic_array_cleanup_calls = true;
    assert(!orison::lowering::computed_dynamic_array_cleanup_call_insertion_capability(
        computed_cleanup_insertion_options
    ).enabled);
    computed_cleanup_insertion_options.fixture_insert_computed_dynamic_array_cleanup_calls = true;
    auto const computed_cleanup_insertion_capability =
        orison::lowering::computed_dynamic_array_cleanup_call_insertion_capability(
            computed_cleanup_insertion_options
        );
    assert(computed_cleanup_insertion_capability.cleanup_call_authorization_enabled);
    assert(computed_cleanup_insertion_capability.cleanup_call_insertion_enabled);
    assert(computed_cleanup_insertion_capability.enabled);

    auto context = orison::lowering::LoweringContext {};
    context.type_aliases.emplace("Counts", "Array<UInt32, 2>");
    context.type_aliases.emplace("PublicCounts", "Counts");
    context.type_aliases.emplace("CycleLeft", "CycleRight");
    context.type_aliases.emplace("CycleRight", "CycleLeft");
    assert(
        orison::lowering::resolved_source_type_alias_name("PublicCounts", context) ==
        "Array<UInt32, 2>"
    );
    assert(!orison::lowering::resolved_source_type_alias_name("CycleLeft", context).has_value());
    context.records.emplace("Bucket", orison::lowering::LoweredRecordLayout {
        .name = "Bucket",
        .llvm_type_name = "%record.Bucket",
        .fields = {
            orison::lowering::LoweredRecordField {
                .name = "values",
                .source_type_name = "Array<UInt32, 3>",
                .llvm_type = "[3 x i32]",
                .index = 0,
            },
        },
    });
    context.records.emplace("Wrapper", orison::lowering::LoweredRecordLayout {
        .name = "Wrapper",
        .llvm_type_name = "%record.Wrapper",
        .fields = {
            orison::lowering::LoweredRecordField {
                .name = "bucket",
                .source_type_name = "Bucket",
                .llvm_type = "%record.Bucket",
                .index = 0,
            },
        },
    });
    context.records.emplace("IndexedBucket", orison::lowering::LoweredRecordLayout {
        .name = "IndexedBucket",
        .llvm_type_name = "%record.IndexedBucket",
        .fields = {
            orison::lowering::LoweredRecordField {
                .name = "items",
                .source_type_name = "DynamicArray<UInt32>",
                .llvm_type = std::string {orison::lowering::dynamic_array_descriptor_llvm_type()},
                .index = 0,
            },
        },
    });
    context.records.emplace("Holder", orison::lowering::LoweredRecordLayout {
        .name = "Holder",
        .llvm_type_name = "%record.Holder",
        .fields = {
            orison::lowering::LoweredRecordField {
                .name = "buckets",
                .source_type_name = "Array<IndexedBucket, 2>",
                .llvm_type = "[2 x %record.IndexedBucket]",
                .index = 0,
            },
        },
    });
    assert(orison::lowering::is_trivially_finalizable_source_type("UInt32", context));
    assert(orison::lowering::is_trivially_finalizable_source_type("Bucket", context));
    assert(orison::lowering::is_trivially_finalizable_source_type("Wrapper", context));
    assert(orison::lowering::is_trivially_finalizable_source_type("Maybe<Unit>", context));
    assert(orison::lowering::is_trivially_finalizable_source_type("Maybe<Wrapper>", context));
    assert(!orison::lowering::is_trivially_finalizable_source_type("Maybe<Holder>", context));
    assert(!orison::lowering::is_trivially_finalizable_source_type("Maybe<Unknown>", context));
    assert(!orison::lowering::is_trivially_finalizable_source_type("IndexedBucket", context));
    auto byte_buffer = context.records.at("IndexedBucket");
    byte_buffer.name = "ByteBuffer";
    byte_buffer.llvm_type_name = "%record.ByteBuffer";
    context.records.emplace("ByteBuffer", byte_buffer);
    assert(!orison::lowering::is_trivially_finalizable_source_type("ByteBuffer", context));
    assert(!orison::lowering::is_trivially_finalizable_source_type("Holder", context));
    assert(!orison::lowering::is_trivially_finalizable_source_type("Unknown", context));
    context.records.emplace("IndexConfig", orison::lowering::LoweredRecordLayout {
        .name = "IndexConfig",
        .llvm_type_name = "%record.IndexConfig",
        .fields = {
            orison::lowering::LoweredRecordField {
                .name = "selected",
                .source_type_name = "UInt64",
                .llvm_type = "i64",
                .index = 0,
            },
            orison::lowering::LoweredRecordField {
                .name = "narrow",
                .source_type_name = "UInt32",
                .llvm_type = "i32",
                .index = 1,
            },
            orison::lowering::LoweredRecordField {
                .name = "enabled",
                .source_type_name = "Bool",
                .llvm_type = "i1",
                .index = 2,
            },
        },
    });
    context.records.emplace("IndexValue", orison::lowering::LoweredRecordLayout {
        .name = "IndexValue",
        .llvm_type_name = "%record.IndexValue",
        .fields = {
            orison::lowering::LoweredRecordField {
                .name = "selected",
                .source_type_name = "UInt64",
                .llvm_type = "i64",
                .index = 0,
            },
        },
    });
    context.records.emplace("IndexEnvelope", orison::lowering::LoweredRecordLayout {
        .name = "IndexEnvelope",
        .llvm_type_name = "%record.IndexEnvelope",
        .fields = {
            orison::lowering::LoweredRecordField {
                .name = "inner",
                .source_type_name = "IndexValue",
                .llvm_type = "%record.IndexValue",
                .index = 0,
            },
        },
    });
    context.generic_record_parameters.emplace(
        "GenericIndexValue",
        std::vector<std::string> {"T"}
    );
    context.records.emplace("GenericIndexValue<UInt64>", orison::lowering::LoweredRecordLayout {
        .name = "GenericIndexValue<UInt64>",
        .llvm_type_name = "%record.GenericIndexValue_UInt64_",
        .fields = {
            orison::lowering::LoweredRecordField {
                .name = "selected",
                .source_type_name = "UInt64",
                .llvm_type = "i64",
                .index = 0,
            },
        },
    });
    context.generic_record_parameters.emplace(
        "GenericIndexEnvelope",
        std::vector<std::string> {"T"}
    );
    context.records.emplace(
        "GenericIndexEnvelope<UInt64>",
        orison::lowering::LoweredRecordLayout {
            .name = "GenericIndexEnvelope<UInt64>",
            .llvm_type_name = "%record.GenericIndexEnvelope_UInt64_",
            .fields = {
                orison::lowering::LoweredRecordField {
                    .name = "inner",
                    .source_type_name = "GenericIndexValue<UInt64>",
                    .llvm_type = "%record.GenericIndexValue_UInt64_",
                    .index = 0,
                },
            },
        }
    );
    context.records.emplace("IndexSettings", orison::lowering::LoweredRecordLayout {
        .name = "IndexSettings",
        .llvm_type_name = "%record.IndexSettings",
        .fields = {
            orison::lowering::LoweredRecordField {
                .name = "indexes",
                .source_type_name = "IndexConfig",
                .llvm_type = "%record.IndexConfig",
                .index = 0,
            },
            orison::lowering::LoweredRecordField {
                .name = "groups",
                .source_type_name = "Array<IndexConfig, 2>",
                .llvm_type = "[2 x %record.IndexConfig]",
                .index = 1,
            },
            orison::lowering::LoweredRecordField {
                .name = "indices",
                .source_type_name = "Array<UInt32, 2>",
                .llvm_type = "[2 x i32]",
                .index = 2,
            },
            orison::lowering::LoweredRecordField {
                .name = "flags",
                .source_type_name = "Array<Bool, 2>",
                .llvm_type = "[2 x i1]",
                .index = 3,
            },
            orison::lowering::LoweredRecordField {
                .name = "matrix",
                .source_type_name = "Array<Array<UInt32, 2>, 2>",
                .llvm_type = "[2 x [2 x i32]]",
                .index = 4,
            },
        },
    });
    context.functions.emplace("make_bucket", orison::lowering::LoweredFunctionSignature {
        .return_type = "%record.Bucket",
        .return_signedness = orison::lowering::IntegerSignedness::not_integer,
        .symbol_name = "make_bucket",
    });
    register_payload_box_forwarding_signature(context, "forward_payload_box");
    register_payload_box_forwarding_signature(context, "forward_payload_box_extra");
    register_payload_box_forwarding_signature(context, "forward_payload_box_with_harmless_local");
    register_payload_box_forwarding_signature(context, "forward_payload_box_mismatch", 2);
    register_outer_payload_box_forwarding_signature(context, "forward_outer_payload_box");
    register_outer_payload_box_forwarding_signature(context, "forward_outer_payload_box_extra");
    register_outer_payload_box_forwarding_signature(context, "forward_outer_payload_box_with_harmless_local");
    register_outer_payload_box_forwarding_signature(context, "forward_outer_payload_box_mismatch", 2);
    register_holder_forwarding_signature(context, "forward_holder");
    register_holder_forwarding_signature(context, "forward_holder_extra");
    register_holder_forwarding_signature(context, "forward_holder_with_harmless_local");
    register_holder_forwarding_signature(context, "forward_holder_mismatch", 2);
    register_packet_forwarding_signature(context, "forward_packet");
    register_packet_forwarding_signature(context, "forward_packet_extra");
    register_packet_forwarding_signature(context, "forward_packet_with_harmless_local");
    register_packet_forwarding_signature(context, "forward_packet_mismatch", 2);
    register_dynamic_array_forwarding_signature(context, "forward_items");
    register_dynamic_array_forwarding_signature(context, "forward_again");
    register_dynamic_array_forwarding_signature(context, "forward_ternary_argument");
    register_dynamic_array_forwarding_signature(context, "forward_missing_argument");
    register_dynamic_array_forwarding_signature(context, "forward_literal_argument");
    register_dynamic_array_forwarding_signature(context, "forward_unknown_owner_argument");
    register_payload_box_dynamic_array_projection_signature(context, "forward_projected_argument");
    register_dynamic_array_forwarding_signature(context, "forward_unknown_callee");
    register_dynamic_array_forwarding_signature(context, "forward_alias");
    register_dynamic_array_forwarding_signature(context, "forward_alias_let");
    register_dynamic_array_forwarding_signature(context, "forward_final_if");
    register_dynamic_array_forwarding_signature(context, "forward_final_switch");
    register_dynamic_array_forwarding_signature(context, "forward_final_if_alias");
    register_dynamic_array_forwarding_signature(context, "forward_final_switch_alias");
    register_dynamic_array_forwarding_signature(context, "forward_final_if_alias_with_extra");
    register_dynamic_array_forwarding_signature(context, "forward_final_switch_alias_with_extra");
    register_dynamic_array_forwarding_signature(context, "forward_final_if_alias_with_harmless_local");
    register_dynamic_array_forwarding_signature(context, "forward_final_switch_alias_with_harmless_local");
    register_dynamic_array_forwarding_signature(context, "forward_final_if_alias_with_multi_harmless_locals");
    register_dynamic_array_forwarding_signature(context, "forward_final_switch_alias_with_multi_harmless_locals");
    register_dynamic_array_forwarding_signature(context, "forward_alias_with_owner_in_ternary_alternate");
    register_dynamic_array_forwarding_signature(context, "forward_final_if_alias_with_owner_in_ternary_alternate");
    register_dynamic_array_forwarding_signature(context, "forward_final_switch_alias_with_owner_in_ternary_alternate");
    for (auto shape_name : {"binary", "cast", "unary"}) {
        register_dynamic_array_forwarding_signature(
            context,
            std::string {"forward_alias_with_owner_in_"} + shape_name + "_local"
        );
        register_dynamic_array_forwarding_signature(
            context,
            std::string {"forward_final_if_alias_with_owner_in_"} + shape_name + "_local"
        );
        register_dynamic_array_forwarding_signature(
            context,
            std::string {"forward_final_switch_alias_with_owner_in_"} + shape_name + "_local"
        );
    }
    register_dynamic_array_forwarding_signature(context, "forward_final_if_alias_reassigned");
    register_dynamic_array_forwarding_signature(context, "forward_final_switch_alias_reassigned");
    register_dynamic_array_forwarding_signature(context, "forward_final_if_switch_alias_reassigned");
    register_dynamic_array_forwarding_signature(context, "forward_final_switch_if_alias_reassigned");
    register_dynamic_array_forwarding_signature(context, "forward_final_if_switch");
    register_dynamic_array_forwarding_signature(context, "forward_final_if_switch_alias");
    register_dynamic_array_forwarding_signature(context, "forward_final_if_switch_alias_with_owner_in_ternary_alternate");
    register_dynamic_array_forwarding_signature(context, "forward_final_if_mismatch", 2);
    register_dynamic_array_forwarding_signature(context, "forward_final_switch_mismatch", 2);
    register_dynamic_array_forwarding_signature(context, "forward_final_if_switch_mismatch", 2);
    register_dynamic_array_forwarding_signature(context, "forward_final_switch_if");
    register_dynamic_array_forwarding_signature(context, "forward_final_switch_if_alias");
    register_dynamic_array_forwarding_signature(context, "forward_final_switch_if_alias_with_owner_in_ternary_alternate");
    register_dynamic_array_forwarding_signature(context, "forward_final_switch_if_mismatch", 2);
    register_dynamic_array_forwarding_signature(context, "forward_alias_with_harmless_local");
    register_dynamic_array_forwarding_signature(context, "forward_alias_with_multi_harmless_locals");
    register_dynamic_array_forwarding_signature(context, "forward_alias_with_extra");
    register_dynamic_array_forwarding_signature(context, "forward_alias_reassigned");
    register_dynamic_array_forwarding_signature(context, "forward_cycle_left");
    register_dynamic_array_forwarding_signature(context, "forward_cycle_right");
    for (auto prefix : {"forward_limit", "forward_over"}) {
        auto const chain_length = std::string_view {prefix} == "forward_limit" ? 16 : 17;
        for (auto index = 1; index <= chain_length; ++index) {
            register_dynamic_array_forwarding_signature(context, std::string {prefix} + std::to_string(index));
        }
    }
    context.methods.push_back(orison::lowering::LoweredMethodSignature {
        .receiver_type_name = "Bucket",
        .method_name = "view",
        .signature = orison::lowering::LoweredFunctionSignature {
            .return_type = "[3 x i32]",
            .return_signedness = orison::lowering::IntegerSignedness::not_integer,
            .parameter_types = {"%record.Bucket"},
            .parameter_signedness = {orison::lowering::IntegerSignedness::not_integer},
            .symbol_name = "method.Bucket.view",
        },
    });
    context.records.emplace("Box<UInt32>", orison::lowering::LoweredRecordLayout {
        .name = "Box<UInt32>",
        .llvm_type_name = "%record.Box_UInt32_",
        .fields = {
            orison::lowering::LoweredRecordField {
                .name = "value",
                .source_type_name = "UInt32",
                .llvm_type = "i32",
                .index = 0,
            },
        },
    });
    context.records.emplace("PayloadBox", orison::lowering::LoweredRecordLayout {
        .name = "PayloadBox",
        .llvm_type_name = "%record.PayloadBox",
        .fields = {
            orison::lowering::LoweredRecordField {
                .name = "values",
                .source_type_name = "DynamicArray<UInt32>",
                .llvm_type = std::string {orison::lowering::dynamic_array_descriptor_llvm_type()},
                .index = 0,
            },
        },
    });
    context.records.emplace("OuterPayloadBox", orison::lowering::LoweredRecordLayout {
        .name = "OuterPayloadBox",
        .llvm_type_name = "%record.OuterPayloadBox",
        .fields = {
            orison::lowering::LoweredRecordField {
                .name = "inner",
                .source_type_name = "PayloadBox",
                .llvm_type = "%record.PayloadBox",
                .index = 0,
            },
        },
    });
    context.choices.emplace("Packet", orison::lowering::LoweredChoiceLayout {
        .name = "Packet",
        .source_type_name = "Packet",
        .llvm_type_name = "%choice.Packet",
        .variants = {
            orison::lowering::LoweredChoiceVariant {
                .name = "Primary",
                .lowered_payload_type = std::string {orison::lowering::dynamic_array_descriptor_llvm_type()},
                .tag = 0,
                .payloads = {
                    orison::lowering::LoweredChoicePayload {
                        .name = "values",
                        .source_type_name = "DynamicArray<UInt32>",
                        .llvm_type = std::string {orison::lowering::dynamic_array_descriptor_llvm_type()},
                        .index = 0,
                    },
                },
            },
        },
    });
    context.choices.emplace("Result", orison::lowering::LoweredChoiceLayout {
        .name = "Result",
        .source_type_name = "Result",
        .llvm_type_name = "{ i32, i32 }",
        .variants = {
            orison::lowering::LoweredChoiceVariant {
                .name = "Failure",
                .lowered_payload_type = "i32",
                .tag = 0,
                .payloads = {
                    orison::lowering::LoweredChoicePayload {
                        .name = "code",
                        .source_type_name = "UInt32",
                        .llvm_type = "i32",
                        .index = 0,
                    },
                },
            },
            orison::lowering::LoweredChoiceVariant {
                .name = "Success",
                .lowered_payload_type = "i32",
                .tag = 1,
                .payloads = {
                    orison::lowering::LoweredChoicePayload {
                        .name = "value",
                        .source_type_name = "UInt32",
                        .llvm_type = "i32",
                        .index = 0,
                    },
                },
            },
        },
    });
    assert(orison::lowering::is_trivially_finalizable_source_type("Result", context));
    assert(!orison::lowering::is_trivially_finalizable_source_type("Packet", context));
    context.methods.push_back(orison::lowering::LoweredMethodSignature {
        .receiver_type_name = "Box<UInt32>",
        .method_name = "bump",
        .signature = orison::lowering::LoweredFunctionSignature {
            .return_type = "%record.Box_UInt32_",
            .source_return_type_name = "Box<UInt32>",
            .return_signedness = orison::lowering::IntegerSignedness::not_integer,
            .parameter_types = {"%record.Box_UInt32_", "i32"},
            .parameter_source_type_names = {"shared.Box<UInt32>", "UInt32"},
            .parameter_signedness = {
                orison::lowering::IntegerSignedness::not_integer,
                orison::lowering::IntegerSignedness::unsigned_integer,
            },
            .symbol_name = "method.Box_UInt32_.bump",
        },
    });
    context.methods.push_back(orison::lowering::LoweredMethodSignature {
        .receiver_type_name = "Box<UInt32>",
        .method_name = "pair",
        .signature = orison::lowering::LoweredFunctionSignature {
            .return_type = "[2 x %record.Box_UInt32_]",
            .source_return_type_name = "Array<Box<UInt32>, 2>",
            .return_signedness = orison::lowering::IntegerSignedness::not_integer,
            .parameter_types = {"%record.Box_UInt32_", "i32"},
            .parameter_source_type_names = {"shared.Box<UInt32>", "UInt32"},
            .parameter_signedness = {
                orison::lowering::IntegerSignedness::not_integer,
                orison::lowering::IntegerSignedness::unsigned_integer,
            },
            .symbol_name = "method.Box_UInt32_.pair",
        },
    });
    context.methods.push_back(orison::lowering::LoweredMethodSignature {
        .receiver_type_name = "Box<UInt32>",
        .method_name = "reset",
        .signature = orison::lowering::LoweredFunctionSignature {
            .return_type = "void",
            .source_return_type_name = "Unit",
            .return_signedness = orison::lowering::IntegerSignedness::not_integer,
            .parameter_types = {"%record.Box_UInt32_", "i32"},
            .parameter_source_type_names = {"shared.Box<UInt32>", "UInt32"},
            .parameter_signedness = {
                orison::lowering::IntegerSignedness::not_integer,
                orison::lowering::IntegerSignedness::unsigned_integer,
            },
            .symbol_name = "method.Box_UInt32_.reset",
        },
    });

    auto state = orison::lowering::FunctionLoweringState {};
    state.source_type_names["wrapper"] = "Wrapper";
    state.source_type_names["buckets"] = "Array<Bucket, 2>";
    state.source_type_names["bucket_array_pointer"] = "Pointer<Array<Bucket, 2>>";
    state.source_type_names["wrapper_pointer"] = "Pointer<Wrapper>";
    state.source_type_names["left_values"] = "Array<UInt32, 3>";
    state.source_type_names["right_values"] = "Array<UInt32, 3>";
    state.source_type_names["aliased_values"] = "PublicCounts";
    state.source_type_names["box"] = "Maybe<Box<UInt32>>";
    state.source_type_names["holders"] = "Array<IndexedBucket, 2>";
    state.source_type_names["grid"] = "Array<Array<IndexedBucket, 2>, 2>";
    state.source_type_names["holder"] = "Holder";
    state.source_type_names["other_holder"] = "Holder";
    state.source_type_names["dynamic_index"] = "UInt64";
    state.source_type_names["index_offset"] = "UInt64";
    state.source_type_names["second_dynamic_index"] = "UInt64";
    state.source_type_names["third_dynamic_index"] = "UInt64";
    state.source_type_names["fourth_dynamic_index"] = "UInt64";
    state.source_type_names["narrow_index"] = "UInt32";
    state.source_type_names["signed_index"] = "Int64";
    state.source_type_names["flag"] = "Bool";
    state.source_type_names["fallback"] = "Bool";
    state.source_type_names["index_config"] = "IndexConfig";
    state.source_type_names["index_settings"] = "IndexSettings";
    state.source_type_names["index_configs"] = "Array<IndexConfig, 2>";
    state.source_type_names["indices"] = "Array<UInt32, 2>";
    state.source_type_names["index_flags"] = "Array<Bool, 2>";

    auto distinct_holder_selection = [](
        orison::syntax::ExpressionSyntax left_index_expression,
        orison::syntax::ExpressionSyntax right_index_expression
    ) {
        return ternary(
            name("flag"),
            member(index(member(name("holder"), "buckets"), std::move(left_index_expression)), "items"),
            member(index(member(name("other_holder"), "buckets"), std::move(right_index_expression)), "items")
        );
    };
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            binary(name("dynamic_index"), "+", name("index_offset")),
            binary(name("dynamic_index"), "+", name("index_offset"))
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            cast(
                                index(
                                    member(name("index_settings"), "indices"),
                                    name("dynamic_index")
                                ),
                                "UInt64"
                            )
                        ),
                        "enabled"
                    ),
                    "or",
                    binary(
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                cast(
                                    index(
                                        member(name("index_settings"), "indices"),
                                        name("second_dynamic_index")
                                    ),
                                    "UInt64"
                                )
                            ),
                            "enabled"
                        ),
                        "and",
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                cast(
                                    index(
                                        member(name("index_settings"), "indices"),
                                        name("third_dynamic_index")
                                    ),
                                    "UInt64"
                                )
                            ),
                            "enabled"
                        )
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            cast(
                                index(
                                    member(name("index_settings"), "indices"),
                                    name("dynamic_index")
                                ),
                                "UInt64"
                            )
                        ),
                        "enabled"
                    ),
                    "or",
                    binary(
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                cast(
                                    index(
                                        member(name("index_settings"), "indices"),
                                        name("second_dynamic_index")
                                    ),
                                    "UInt64"
                                )
                            ),
                            "enabled"
                        ),
                        "and",
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                cast(
                                    index(
                                        member(name("index_settings"), "indices"),
                                        name("third_dynamic_index")
                                    ),
                                    "UInt64"
                                )
                            ),
                            "enabled"
                        )
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            cast(
                                index(
                                    member(name("index_settings"), "indices"),
                                    name("dynamic_index")
                                ),
                                "UInt64"
                            )
                        ),
                        "enabled"
                    ),
                    "and",
                    binary(
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                cast(
                                    index(
                                        member(name("index_settings"), "indices"),
                                        name("second_dynamic_index")
                                    ),
                                    "UInt64"
                                )
                            ),
                            "enabled"
                        ),
                        "or",
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                cast(
                                    index(
                                        member(name("index_settings"), "indices"),
                                        name("third_dynamic_index")
                                    ),
                                    "UInt64"
                                )
                            ),
                            "enabled"
                        )
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            cast(
                                index(
                                    member(name("index_settings"), "indices"),
                                    name("dynamic_index")
                                ),
                                "UInt64"
                            )
                        ),
                        "enabled"
                    ),
                    "and",
                    binary(
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                cast(
                                    index(
                                        member(name("index_settings"), "indices"),
                                        name("second_dynamic_index")
                                    ),
                                    "UInt64"
                                )
                            ),
                            "enabled"
                        ),
                        "or",
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                cast(
                                    index(
                                        member(name("index_settings"), "indices"),
                                        name("third_dynamic_index")
                                    ),
                                    "UInt64"
                                )
                            ),
                            "enabled"
                        )
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    binary(
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                cast(
                                    index(
                                        member(name("index_settings"), "indices"),
                                        name("dynamic_index")
                                    ),
                                    "UInt64"
                                )
                            ),
                            "enabled"
                        ),
                        "and",
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                cast(
                                    index(
                                        member(name("index_settings"), "indices"),
                                        name("second_dynamic_index")
                                    ),
                                    "UInt64"
                                )
                            ),
                            "enabled"
                        )
                    ),
                    "or",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            cast(
                                index(
                                    member(name("index_settings"), "indices"),
                                    name("third_dynamic_index")
                                ),
                                "UInt64"
                            )
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    binary(
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                cast(
                                    index(
                                        member(name("index_settings"), "indices"),
                                        name("dynamic_index")
                                    ),
                                    "UInt64"
                                )
                            ),
                            "enabled"
                        ),
                        "and",
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                cast(
                                    index(
                                        member(name("index_settings"), "indices"),
                                        name("second_dynamic_index")
                                    ),
                                    "UInt64"
                                )
                            ),
                            "enabled"
                        )
                    ),
                    "or",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            cast(
                                index(
                                    member(name("index_settings"), "indices"),
                                    name("third_dynamic_index")
                                ),
                                "UInt64"
                            )
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    binary(
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                cast(
                                    index(
                                        member(name("index_settings"), "indices"),
                                        name("dynamic_index")
                                    ),
                                    "UInt64"
                                )
                            ),
                            "enabled"
                        ),
                        "or",
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                cast(
                                    index(
                                        member(name("index_settings"), "indices"),
                                        name("second_dynamic_index")
                                    ),
                                    "UInt64"
                                )
                            ),
                            "enabled"
                        )
                    ),
                    "and",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            cast(
                                index(
                                    member(name("index_settings"), "indices"),
                                    name("third_dynamic_index")
                                ),
                                "UInt64"
                            )
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    binary(
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                cast(
                                    index(
                                        member(name("index_settings"), "indices"),
                                        name("dynamic_index")
                                    ),
                                    "UInt64"
                                )
                            ),
                            "enabled"
                        ),
                        "or",
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                cast(
                                    index(
                                        member(name("index_settings"), "indices"),
                                        name("second_dynamic_index")
                                    ),
                                    "UInt64"
                                )
                            ),
                            "enabled"
                        )
                    ),
                    "and",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            cast(
                                index(
                                    member(name("index_settings"), "indices"),
                                    name("third_dynamic_index")
                                ),
                                "UInt64"
                            )
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    binary(
                        member(index(member(name("index_settings"), "groups"), cast(index(member(name("index_settings"), "indices"), name("dynamic_index")), "UInt64")), "enabled"),
                        "and",
                        member(index(member(name("index_settings"), "groups"), cast(index(member(name("index_settings"), "indices"), name("second_dynamic_index")), "UInt64")), "enabled")
                    ),
                    "or",
                    binary(
                        member(index(member(name("index_settings"), "groups"), cast(index(member(name("index_settings"), "indices"), name("third_dynamic_index")), "UInt64")), "enabled"),
                        "and",
                        member(index(member(name("index_settings"), "groups"), cast(index(member(name("index_settings"), "indices"), name("fourth_dynamic_index")), "UInt64")), "enabled")
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    binary(
                        member(index(member(name("index_settings"), "groups"), cast(index(member(name("index_settings"), "indices"), name("dynamic_index")), "UInt64")), "enabled"),
                        "and",
                        member(index(member(name("index_settings"), "groups"), cast(index(member(name("index_settings"), "indices"), name("second_dynamic_index")), "UInt64")), "enabled")
                    ),
                    "or",
                    binary(
                        member(index(member(name("index_settings"), "groups"), cast(index(member(name("index_settings"), "indices"), name("third_dynamic_index")), "UInt64")), "enabled"),
                        "and",
                        member(index(member(name("index_settings"), "groups"), cast(index(member(name("index_settings"), "indices"), name("fourth_dynamic_index")), "UInt64")), "enabled")
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    binary(
                        member(index(member(name("index_settings"), "groups"), cast(index(member(name("index_settings"), "indices"), name("dynamic_index")), "UInt64")), "enabled"),
                        "or",
                        member(index(member(name("index_settings"), "groups"), cast(index(member(name("index_settings"), "indices"), name("second_dynamic_index")), "UInt64")), "enabled")
                    ),
                    "and",
                    binary(
                        member(index(member(name("index_settings"), "groups"), cast(index(member(name("index_settings"), "indices"), name("third_dynamic_index")), "UInt64")), "enabled"),
                        "or",
                        member(index(member(name("index_settings"), "groups"), cast(index(member(name("index_settings"), "indices"), name("fourth_dynamic_index")), "UInt64")), "enabled")
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    binary(
                        member(index(member(name("index_settings"), "groups"), cast(index(member(name("index_settings"), "indices"), name("dynamic_index")), "UInt64")), "enabled"),
                        "or",
                        member(index(member(name("index_settings"), "groups"), cast(index(member(name("index_settings"), "indices"), name("second_dynamic_index")), "UInt64")), "enabled")
                    ),
                    "and",
                    binary(
                        member(index(member(name("index_settings"), "groups"), cast(index(member(name("index_settings"), "indices"), name("third_dynamic_index")), "UInt64")), "enabled"),
                        "or",
                        member(index(member(name("index_settings"), "groups"), cast(index(member(name("index_settings"), "indices"), name("fourth_dynamic_index")), "UInt64")), "enabled")
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            cast(index(member(name("index_settings"), "indices"), name("dynamic_index")), "UInt64")
                        ),
                        "enabled"
                    ),
                    "or",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            cast(index(member(name("index_settings"), "indices"), name("index_offset")), "UInt64")
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            cast(index(member(name("index_settings"), "indices"), name("dynamic_index")), "UInt64")
                        ),
                        "enabled"
                    ),
                    "or",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            cast(index(member(name("index_settings"), "indices"), name("index_offset")), "UInt64")
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            cast(
                                index(
                                    member(name("index_settings"), "indices"),
                                    name("dynamic_index")
                                ),
                                "UInt64"
                            )
                        ),
                        "enabled"
                    ),
                    "and",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            cast(
                                index(
                                    member(name("index_settings"), "indices"),
                                    name("index_offset")
                                ),
                                "UInt64"
                            )
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            cast(
                                index(
                                    member(name("index_settings"), "indices"),
                                    name("dynamic_index")
                                ),
                                "UInt64"
                            )
                        ),
                        "enabled"
                    ),
                    "and",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            cast(
                                index(
                                    member(name("index_settings"), "indices"),
                                    name("index_offset")
                                ),
                                "UInt64"
                            )
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    name("flag"),
                    "or",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            cast(
                                index(
                                    member(name("index_settings"), "indices"),
                                    name("dynamic_index")
                                ),
                                "UInt64"
                            )
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    name("flag"),
                    "or",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            cast(
                                index(
                                    member(name("index_settings"), "indices"),
                                    name("dynamic_index")
                                ),
                                "UInt64"
                            )
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    name("flag"),
                    "and",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            cast(
                                index(
                                    member(name("index_settings"), "indices"),
                                    name("dynamic_index")
                                ),
                                "UInt64"
                            )
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    name("flag"),
                    "and",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            cast(
                                index(
                                    member(name("index_settings"), "indices"),
                                    name("dynamic_index")
                                ),
                                "UInt64"
                            )
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(name("flag"), name("flag")),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            binary(name("dynamic_index"), "<", name("index_offset")),
            binary(name("dynamic_index"), "<", name("index_offset"))
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            member(
                member(
                    call(
                        "GenericIndexEnvelope",
                        call("GenericIndexValue", name("dynamic_index"))
                    ),
                    "inner"
                ),
                "selected"
            ),
            member(
                member(
                    call(
                        "GenericIndexEnvelope",
                        call("GenericIndexValue", name("dynamic_index"))
                    ),
                    "inner"
                ),
                "selected"
            )
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            member(
                member(
                    call(
                        "GenericIndexEnvelope",
                        call(
                            "GenericIndexValue",
                            call("select_index", name("dynamic_index"))
                        )
                    ),
                    "inner"
                ),
                "selected"
            ),
            member(
                member(
                    call(
                        "GenericIndexEnvelope",
                        call(
                            "GenericIndexValue",
                            call("select_index", name("dynamic_index"))
                        )
                    ),
                    "inner"
                ),
                "selected"
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(name("flag"), name("dynamic_index"), name("index_offset")),
            ternary(name("flag"), name("dynamic_index"), name("index_offset"))
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                index(name("index_flags"), name("dynamic_index")),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                index(name("index_flags"), name("dynamic_index")),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                member(
                    index(
                        member(name("index_settings"), "groups"),
                        name("dynamic_index")
                    ),
                    "enabled"
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                member(
                    index(
                        member(name("index_settings"), "groups"),
                        name("dynamic_index")
                    ),
                    "enabled"
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                unary(
                    "not",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("dynamic_index")
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                unary(
                    "not",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("dynamic_index")
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    name("flag"),
                    "and",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("dynamic_index")
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    name("flag"),
                    "and",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("dynamic_index")
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    binary(
                        member(index(member(name("index_settings"), "groups"), name("dynamic_index")), "enabled"),
                        "or",
                        member(index(member(name("index_settings"), "groups"), name("second_dynamic_index")), "enabled")
                    ),
                    "and",
                    binary(
                        member(index(member(name("index_settings"), "groups"), name("third_dynamic_index")), "enabled"),
                        "or",
                        member(index(member(name("index_settings"), "groups"), name("fourth_dynamic_index")), "enabled")
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    binary(
                        member(index(member(name("index_settings"), "groups"), name("dynamic_index")), "enabled"),
                        "or",
                        member(index(member(name("index_settings"), "groups"), name("second_dynamic_index")), "enabled")
                    ),
                    "and",
                    binary(
                        member(index(member(name("index_settings"), "groups"), name("third_dynamic_index")), "enabled"),
                        "or",
                        member(index(member(name("index_settings"), "groups"), name("fourth_dynamic_index")), "enabled")
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    binary(
                        member(index(member(name("index_settings"), "groups"), name("dynamic_index")), "enabled"),
                        "and",
                        member(index(member(name("index_settings"), "groups"), name("second_dynamic_index")), "enabled")
                    ),
                    "or",
                    binary(
                        member(index(member(name("index_settings"), "groups"), name("third_dynamic_index")), "enabled"),
                        "and",
                        member(index(member(name("index_settings"), "groups"), name("fourth_dynamic_index")), "enabled")
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    binary(
                        member(index(member(name("index_settings"), "groups"), name("dynamic_index")), "enabled"),
                        "and",
                        member(index(member(name("index_settings"), "groups"), name("second_dynamic_index")), "enabled")
                    ),
                    "or",
                    binary(
                        member(index(member(name("index_settings"), "groups"), name("third_dynamic_index")), "enabled"),
                        "and",
                        member(index(member(name("index_settings"), "groups"), name("fourth_dynamic_index")), "enabled")
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    binary(
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                name("dynamic_index")
                            ),
                            "enabled"
                        ),
                        "or",
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                name("second_dynamic_index")
                            ),
                            "enabled"
                        )
                    ),
                    "and",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("third_dynamic_index")
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    binary(
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                name("dynamic_index")
                            ),
                            "enabled"
                        ),
                        "or",
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                name("second_dynamic_index")
                            ),
                            "enabled"
                        )
                    ),
                    "and",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("third_dynamic_index")
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("dynamic_index")
                        ),
                        "enabled"
                    ),
                    "or",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("second_dynamic_index")
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("dynamic_index")
                        ),
                        "enabled"
                    ),
                    "or",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("second_dynamic_index")
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("dynamic_index")
                        ),
                        "enabled"
                    ),
                    "or",
                    binary(
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                name("second_dynamic_index")
                            ),
                            "enabled"
                        ),
                        "and",
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                name("third_dynamic_index")
                            ),
                            "enabled"
                        )
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("dynamic_index")
                        ),
                        "enabled"
                    ),
                    "or",
                    binary(
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                name("second_dynamic_index")
                            ),
                            "enabled"
                        ),
                        "and",
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                name("third_dynamic_index")
                            ),
                            "enabled"
                        )
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    binary(
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                name("dynamic_index")
                            ),
                            "enabled"
                        ),
                        "and",
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                name("second_dynamic_index")
                            ),
                            "enabled"
                        )
                    ),
                    "or",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("third_dynamic_index")
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    binary(
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                name("dynamic_index")
                            ),
                            "enabled"
                        ),
                        "and",
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                name("second_dynamic_index")
                            ),
                            "enabled"
                        )
                    ),
                    "or",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("third_dynamic_index")
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("dynamic_index")
                        ),
                        "enabled"
                    ),
                    "and",
                    binary(
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                name("second_dynamic_index")
                            ),
                            "enabled"
                        ),
                        "or",
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                name("third_dynamic_index")
                            ),
                            "enabled"
                        )
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("dynamic_index")
                        ),
                        "enabled"
                    ),
                    "and",
                    binary(
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                name("second_dynamic_index")
                            ),
                            "enabled"
                        ),
                        "or",
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                name("third_dynamic_index")
                            ),
                            "enabled"
                        )
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("dynamic_index")
                        ),
                        "enabled"
                    ),
                    "and",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("second_dynamic_index")
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("dynamic_index")
                        ),
                        "enabled"
                    ),
                    "and",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("second_dynamic_index")
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    binary(name("flag"), "or", name("fallback")),
                    "and",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("dynamic_index")
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    binary(name("flag"), "or", name("fallback")),
                    "and",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("dynamic_index")
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    binary(name("flag"), "and", name("fallback")),
                    "or",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("dynamic_index")
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    binary(name("flag"), "and", name("fallback")),
                    "or",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("dynamic_index")
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    name("flag"),
                    "and",
                    binary(
                        name("fallback"),
                        "or",
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                name("dynamic_index")
                            ),
                            "enabled"
                        )
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    name("flag"),
                    "and",
                    binary(
                        name("fallback"),
                        "or",
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                name("dynamic_index")
                            ),
                            "enabled"
                        )
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    name("flag"),
                    "or",
                    binary(
                        name("fallback"),
                        "and",
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                name("dynamic_index")
                            ),
                            "enabled"
                        )
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    name("flag"),
                    "or",
                    binary(
                        name("fallback"),
                        "and",
                        member(
                            index(
                                member(name("index_settings"), "groups"),
                                name("dynamic_index")
                            ),
                            "enabled"
                        )
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(
                    name("flag"),
                    "or",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("dynamic_index")
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(
                    name("flag"),
                    "or",
                    member(
                        index(
                            member(name("index_settings"), "groups"),
                            name("dynamic_index")
                        ),
                        "enabled"
                    )
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                member(
                    index(
                        member(name("index_settings"), "groups"),
                        cast(
                            index(
                                member(name("index_settings"), "indices"),
                                name("dynamic_index")
                            ),
                            "UInt64"
                        )
                    ),
                    "enabled"
                ),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                member(
                    index(
                        member(name("index_settings"), "groups"),
                        cast(
                            index(
                                member(name("index_settings"), "indices"),
                                name("dynamic_index")
                            ),
                            "UInt64"
                        )
                    ),
                    "enabled"
                ),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(name("dynamic_index"), name("dynamic_index"), name("index_offset")),
            ternary(name("dynamic_index"), name("dynamic_index"), name("index_offset"))
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(name("flag"), name("dynamic_index"), name("flag")),
            ternary(name("flag"), name("dynamic_index"), name("flag"))
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            binary(name("dynamic_index"), "+", integer_literal("1")),
            binary(name("dynamic_index"), "+", integer_literal("1"))
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            member(name("index_config"), "selected"),
            member(name("index_config"), "selected")
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            member(member(name("index_settings"), "indexes"), "selected"),
            member(member(name("index_settings"), "indexes"), "selected")
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            cast(member(member(name("index_settings"), "indexes"), "narrow"), "UInt64"),
            cast(member(member(name("index_settings"), "indexes"), "narrow"), "UInt64")
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            cast(member(name("index_config"), "enabled"), "UInt64"),
            cast(member(name("index_config"), "enabled"), "UInt64")
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            cast(name("flag"), "UInt64"),
            cast(name("flag"), "UInt64")
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            member(name("index_config"), "enabled"),
            member(name("index_config"), "enabled")
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            member(call("make_index_config"), "selected"),
            member(call("make_index_config"), "selected")
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            member(call("IndexValue", name("dynamic_index")), "selected"),
            member(call("IndexValue", name("dynamic_index")), "selected")
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            member(call("IndexValue", call("select_index", name("dynamic_index"))), "selected"),
            member(call("IndexValue", call("select_index", name("dynamic_index"))), "selected")
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            member(
                member(call("IndexEnvelope", call("IndexValue", name("dynamic_index"))), "inner"),
                "selected"
            ),
            member(
                member(call("IndexEnvelope", call("IndexValue", name("dynamic_index"))), "inner"),
                "selected"
            )
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            member(
                member(
                    call(
                        "IndexEnvelope",
                        call("IndexValue", call("select_index", name("dynamic_index")))
                    ),
                    "inner"
                ),
                "selected"
            ),
            member(
                member(
                    call(
                        "IndexEnvelope",
                        call("IndexValue", call("select_index", name("dynamic_index")))
                    ),
                    "inner"
                ),
                "selected"
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            member(index(name("index_configs")), "selected"),
            member(index(name("index_configs")), "selected")
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            member(index(member(name("index_settings"), "groups")), "selected"),
            member(index(member(name("index_settings"), "groups")), "selected")
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(index(name("indices")), index(name("indices"))),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            index(member(name("index_settings"), "indices")),
            index(member(name("index_settings"), "indices"))
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            index(name("indices"), name("dynamic_index")),
            index(name("indices"), name("dynamic_index"))
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(index(name("index_flags")), index(name("index_flags"))),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            member(index(name("index_configs"), name("dynamic_index")), "selected"),
            member(index(name("index_configs"), name("dynamic_index")), "selected")
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            member(
                index(member(name("index_settings"), "groups"), name("dynamic_index")),
                "selected"
            ),
            member(
                index(member(name("index_settings"), "groups"), name("dynamic_index")),
                "selected"
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            index(member(name("index_settings"), "indices"), name("dynamic_index")),
            index(member(name("index_settings"), "indices"), name("dynamic_index"))
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            index(
                index(member(name("index_settings"), "matrix"), name("dynamic_index")),
                name("index_offset")
            ),
            index(
                index(member(name("index_settings"), "matrix"), name("dynamic_index")),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            index(
                index(
                    member(name("index_settings"), "matrix"),
                    cast(
                        index(member(name("index_settings"), "indices"), name("dynamic_index")),
                        "UInt64"
                    )
                ),
                name("index_offset")
            ),
            index(
                index(
                    member(name("index_settings"), "matrix"),
                    cast(
                        index(member(name("index_settings"), "indices"), name("dynamic_index")),
                        "UInt64"
                    )
                ),
                name("index_offset")
            )
        ),
        context,
        state
    ));
    assert(orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            member(
                index(
                    member(name("index_settings"), "groups"),
                    cast(
                        index(member(name("index_settings"), "indices"), name("dynamic_index")),
                        "UInt64"
                    )
                ),
                "selected"
            ),
            member(
                index(
                    member(name("index_settings"), "groups"),
                    cast(
                        index(member(name("index_settings"), "indices"), name("dynamic_index")),
                        "UInt64"
                    )
                ),
                "selected"
            )
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            index(index(member(name("index_settings"), "matrix"), call("select_row")), name("index_offset")),
            index(index(member(name("index_settings"), "matrix"), call("select_row")), name("index_offset"))
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            index(index(member(name("index_settings"), "matrix"), name("dynamic_index")), name("flag")),
            index(index(member(name("index_settings"), "matrix"), name("dynamic_index")), name("flag"))
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            index(name("indices"), call("select_index")),
            index(name("indices"), call("select_index"))
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            index(name("indices"), name("flag")),
            index(name("indices"), name("flag"))
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            member(index(name("index_configs"), cast(integer_literal("0"), "Bool")), "selected"),
            member(index(name("index_configs"), cast(integer_literal("0"), "Bool")), "selected")
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            member(index(name("index_configs")), "enabled"),
            member(index(name("index_configs")), "enabled")
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            binary(member(name("index_config"), "selected"), "+", member(name("index_config"), "narrow")),
            binary(member(name("index_config"), "selected"), "+", member(name("index_config"), "narrow"))
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            binary(name("dynamic_index"), "+", name("narrow_index")),
            binary(name("dynamic_index"), "+", name("narrow_index"))
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(name("flag"), name("dynamic_index"), name("signed_index")),
            ternary(name("flag"), name("dynamic_index"), name("signed_index"))
        ),
        context,
        state
    ));
    assert(!orison::lowering::runtime_indexed_distinct_owner_selection_supported(
        distinct_holder_selection(
            ternary(
                binary(name("dynamic_index"), "<", name("narrow_index")),
                name("dynamic_index"),
                name("index_offset")
            ),
            ternary(
                binary(name("dynamic_index"), "<", name("narrow_index")),
                name("dynamic_index"),
                name("index_offset")
            )
        ),
        context,
        state
    ));

    assert(orison::lowering::split_top_level_generic_arguments("Bucket, Array<UInt32, 3>").size() == 2);
    assert(orison::lowering::array_element_source_type_name("Array<Bucket, 2>") == "Bucket");
    assert(orison::lowering::dynamic_array_element_source_type_name("DynamicArray<Array<UInt32, 3>>") == "Array<UInt32, 3>");
    assert(!orison::lowering::dynamic_array_element_source_type_name("Array<UInt32, 3>").has_value());
    assert(orison::lowering::view_element_source_type_name("View<UInt32>") == "UInt32");
    assert(orison::lowering::view_element_source_type_name("shared.View<Array<UInt32, 3>>") == "Array<UInt32, 3>");
    assert(orison::lowering::view_element_source_type_name("exclusive.View<Bucket>") == "Bucket");
    assert(orison::lowering::pointer_pointee_source_type_name("Pointer<UInt32>") == "UInt32");
    assert(orison::lowering::maybe_payload_source_type_name("Maybe<Array<UInt32, 3>>") == "Array<UInt32, 3>");
    assert(!orison::lowering::maybe_payload_source_type_name("Array<UInt32, 3>").has_value());

    auto dynamic_array_sequence = orison::lowering::dynamic_sequence_source_type("DynamicArray<UInt32>");
    assert(dynamic_array_sequence.has_value());
    assert(dynamic_array_sequence->kind == orison::lowering::DynamicSequenceKind::dynamic_array);
    assert(dynamic_array_sequence->element_source_type_name == "UInt32");
    assert(dynamic_array_sequence->owns_storage);
    assert(dynamic_array_sequence->permits_element_mutation);
    assert(orison::lowering::dynamic_array_descriptor_llvm_type() == "{ ptr, i64, i64 }");
    auto dynamic_array_invariants = orison::lowering::dynamic_array_lowering_invariants();
    assert(dynamic_array_invariants.descriptor_llvm_type == orison::lowering::dynamic_array_descriptor_llvm_type());
    assert(dynamic_array_invariants.unique_owner_required);
    assert(dynamic_array_invariants.allocator_required);
    assert(dynamic_array_invariants.length_capacity_invariant_required);
    assert(dynamic_array_invariants.element_owned_cleanup_walk_required);
    assert(!dynamic_array_invariants.lowered_signatures_enabled);

    auto shared_view_sequence = orison::lowering::dynamic_sequence_source_type("shared.View<Byte>");
    assert(shared_view_sequence.has_value());
    assert(shared_view_sequence->kind == orison::lowering::DynamicSequenceKind::shared_view);
    assert(shared_view_sequence->element_source_type_name == "Byte");
    assert(!shared_view_sequence->owns_storage);
    assert(!shared_view_sequence->permits_element_mutation);

    auto plain_view_sequence = orison::lowering::dynamic_sequence_source_type("View<Byte>");
    assert(plain_view_sequence.has_value());
    assert(plain_view_sequence->kind == orison::lowering::DynamicSequenceKind::view);
    assert(plain_view_sequence->element_source_type_name == "Byte");
    assert(!plain_view_sequence->owns_storage);
    assert(!plain_view_sequence->permits_element_mutation);

    auto exclusive_view_sequence = orison::lowering::dynamic_sequence_source_type("exclusive.View<Bucket>");
    assert(exclusive_view_sequence.has_value());
    assert(exclusive_view_sequence->kind == orison::lowering::DynamicSequenceKind::exclusive_view);
    assert(exclusive_view_sequence->element_source_type_name == "Bucket");
    assert(!exclusive_view_sequence->owns_storage);
    assert(exclusive_view_sequence->permits_element_mutation);
    assert(!orison::lowering::dynamic_sequence_source_type("Array<UInt32, 3>").has_value());

    state.source_type_names["items"] = "DynamicArray<UInt32>";
    state.source_type_names["left"] = "DynamicArray<UInt32>";
    state.source_type_names["right"] = "DynamicArray<UInt32>";
    state.source_type_names["predicted_items"] = "DynamicArray<UInt32>";
    state.source_type_names["computed_left"] = "DynamicArray<UInt32>";
    state.source_type_names["computed_right"] = "DynamicArray<UInt32>";
    state.source_type_names["returned"] = "PayloadBox";
    state.source_type_names["other_returned"] = "PayloadBox";
    state.source_type_names["returned_outer"] = "OuterPayloadBox";
    state.source_type_names["other_returned_outer"] = "OuterPayloadBox";
    state.source_type_names["packet"] = "Packet";
    state.source_type_names["other_packet"] = "Packet";
    state.addressable_bindings["items"] = orison::lowering::AddressableBinding {
        .type = orison::lowering::LoweredType {
            .type = std::string {orison::lowering::dynamic_array_descriptor_llvm_type()},
            .signedness = orison::lowering::IntegerSignedness::not_integer,
        },
        .storage = "%items.addr",
    };
    state.addressable_bindings["predicted_items"] = orison::lowering::AddressableBinding {
        .type = orison::lowering::LoweredType {
            .type = std::string {orison::lowering::dynamic_array_descriptor_llvm_type()},
            .signedness = orison::lowering::IntegerSignedness::not_integer,
        },
        .storage = "%predicted_items.addr",
    };
    state.addressable_bindings["returned"] = orison::lowering::AddressableBinding {
        .type = orison::lowering::LoweredType {
            .type = "%record.PayloadBox",
            .signedness = orison::lowering::IntegerSignedness::not_integer,
        },
        .storage = "%returned.addr",
    };
    state.addressable_bindings["returned_outer"] = orison::lowering::AddressableBinding {
        .type = orison::lowering::LoweredType {
            .type = "%record.OuterPayloadBox",
            .signedness = orison::lowering::IntegerSignedness::not_integer,
        },
        .storage = "%returned_outer.addr",
    };
    state.addressable_bindings["packet"] = orison::lowering::AddressableBinding {
        .type = orison::lowering::LoweredType {
            .type = "%choice.Packet",
            .signedness = orison::lowering::IntegerSignedness::not_integer,
        },
        .storage = "%packet.addr",
    };
    state.dynamic_array_local_cleanup_plans.push_back(orison::lowering::DynamicArrayDescriptorCleanupPlan {
        .owner_name = "items",
        .source_type_name = "DynamicArray<UInt32>",
        .element_source_type_name = "UInt32",
        .element_llvm_type = "i32",
        .descriptor_storage_name = "%items.addr",
        .descriptor_storage_status =
            orison::lowering::DynamicArrayDescriptorStorageStatus::lowered_local_descriptor,
        .element_size_bytes = 4,
    });
    state.dynamic_array_local_cleanup_plans.push_back(orison::lowering::DynamicArrayDescriptorCleanupPlan {
        .owner_name = "left",
        .source_type_name = "DynamicArray<UInt32>",
        .element_source_type_name = "UInt32",
        .element_llvm_type = "i32",
        .descriptor_storage_name = "%left.addr",
        .descriptor_storage_status =
            orison::lowering::DynamicArrayDescriptorStorageStatus::lowered_local_descriptor,
        .element_size_bytes = 4,
    });
    state.dynamic_array_local_cleanup_plans.push_back(orison::lowering::DynamicArrayDescriptorCleanupPlan {
        .owner_name = "right",
        .source_type_name = "DynamicArray<UInt32>",
        .element_source_type_name = "UInt32",
        .element_llvm_type = "i32",
        .descriptor_storage_name = "%right.addr",
        .descriptor_storage_status =
            orison::lowering::DynamicArrayDescriptorStorageStatus::lowered_local_descriptor,
        .element_size_bytes = 4,
    });
    state.dynamic_array_local_cleanup_plans.push_back(orison::lowering::DynamicArrayDescriptorCleanupPlan {
        .owner_name = "predicted_items",
        .source_type_name = "DynamicArray<UInt32>",
        .element_source_type_name = "UInt32",
        .element_llvm_type = "i32",
        .descriptor_storage_name = "%predicted_items.addr",
        .descriptor_storage_status =
            orison::lowering::DynamicArrayDescriptorStorageStatus::predicted_owner_local,
        .element_size_bytes = 4,
    });
    state.dynamic_array_local_cleanup_plans.push_back(orison::lowering::DynamicArrayDescriptorCleanupPlan {
        .owner_name = "returned.values",
        .source_type_name = "DynamicArray<UInt32>",
        .element_source_type_name = "UInt32",
        .element_llvm_type = "i32",
        .descriptor_storage_name = "%returned.values.addr0",
        .descriptor_storage_status =
            orison::lowering::DynamicArrayDescriptorStorageStatus::lowered_local_descriptor,
        .element_size_bytes = 4,
    });
    state.dynamic_array_local_cleanup_plans.push_back(orison::lowering::DynamicArrayDescriptorCleanupPlan {
        .owner_name = "other_returned.values",
        .source_type_name = "DynamicArray<UInt32>",
        .element_source_type_name = "UInt32",
        .element_llvm_type = "i32",
        .descriptor_storage_name = "%other_returned.values.addr0",
        .descriptor_storage_status =
            orison::lowering::DynamicArrayDescriptorStorageStatus::lowered_local_descriptor,
        .element_size_bytes = 4,
    });
    state.dynamic_array_local_cleanup_plans.push_back(orison::lowering::DynamicArrayDescriptorCleanupPlan {
        .owner_name = "returned_outer.inner.values",
        .source_type_name = "DynamicArray<UInt32>",
        .element_source_type_name = "UInt32",
        .element_llvm_type = "i32",
        .descriptor_storage_name = "%returned_outer.inner.values.addr0",
        .descriptor_storage_status =
            orison::lowering::DynamicArrayDescriptorStorageStatus::lowered_local_descriptor,
        .element_size_bytes = 4,
    });
    state.dynamic_array_local_cleanup_plans.push_back(orison::lowering::DynamicArrayDescriptorCleanupPlan {
        .owner_name = "other_returned_outer.inner.values",
        .source_type_name = "DynamicArray<UInt32>",
        .element_source_type_name = "UInt32",
        .element_llvm_type = "i32",
        .descriptor_storage_name = "%other_returned_outer.inner.values.addr0",
        .descriptor_storage_status =
            orison::lowering::DynamicArrayDescriptorStorageStatus::lowered_local_descriptor,
        .element_size_bytes = 4,
    });
    state.dynamic_array_local_cleanup_plans.push_back(orison::lowering::DynamicArrayDescriptorCleanupPlan {
        .owner_name = "packet.Primary.values",
        .source_type_name = "DynamicArray<UInt32>",
        .element_source_type_name = "UInt32",
        .element_llvm_type = "i32",
        .descriptor_storage_name = "%packet.Primary.values.addr0",
        .descriptor_storage_status =
            orison::lowering::DynamicArrayDescriptorStorageStatus::lowered_local_descriptor,
        .element_size_bytes = 4,
    });
    state.dynamic_array_local_cleanup_plans.push_back(orison::lowering::DynamicArrayDescriptorCleanupPlan {
        .owner_name = "other_packet.Primary.values",
        .source_type_name = "DynamicArray<UInt32>",
        .element_source_type_name = "UInt32",
        .element_llvm_type = "i32",
        .descriptor_storage_name = "%other_packet.Primary.values.addr0",
        .descriptor_storage_status =
            orison::lowering::DynamicArrayDescriptorStorageStatus::lowered_local_descriptor,
        .element_size_bytes = 4,
    });
    state.dynamic_array_local_cleanup_plans.push_back(orison::lowering::DynamicArrayDescriptorCleanupPlan {
        .owner_name = "holders.element0.items",
        .source_type_name = "DynamicArray<UInt32>",
        .element_source_type_name = "UInt32",
        .element_llvm_type = "i32",
        .descriptor_storage_name = "%holders.element0.items.addr0",
        .descriptor_storage_status =
            orison::lowering::DynamicArrayDescriptorStorageStatus::lowered_local_descriptor,
        .element_size_bytes = 4,
    });
    state.dynamic_array_local_cleanup_plans.push_back(orison::lowering::DynamicArrayDescriptorCleanupPlan {
        .owner_name = "grid.element1.element0.items",
        .source_type_name = "DynamicArray<UInt32>",
        .element_source_type_name = "UInt32",
        .element_llvm_type = "i32",
        .descriptor_storage_name = "%grid.element1.element0.items.addr0",
        .descriptor_storage_status =
            orison::lowering::DynamicArrayDescriptorStorageStatus::lowered_local_descriptor,
        .element_size_bytes = 4,
    });
    state.dynamic_array_local_cleanup_plans.push_back(orison::lowering::DynamicArrayDescriptorCleanupPlan {
        .owner_name = "holder.buckets.element0.items",
        .source_type_name = "DynamicArray<UInt32>",
        .element_source_type_name = "UInt32",
        .element_llvm_type = "i32",
        .descriptor_storage_name = "%holder.buckets.element0.items.addr0",
        .descriptor_storage_status =
            orison::lowering::DynamicArrayDescriptorStorageStatus::lowered_local_descriptor,
        .element_size_bytes = 4,
    });
    state.dynamic_array_local_cleanup_plans.push_back(orison::lowering::DynamicArrayDescriptorCleanupPlan {
        .owner_name = "other_holder.buckets.element0.items",
        .source_type_name = "DynamicArray<UInt32>",
        .element_source_type_name = "UInt32",
        .element_llvm_type = "i32",
        .descriptor_storage_name = "%other_holder.buckets.element0.items.addr0",
        .descriptor_storage_status =
            orison::lowering::DynamicArrayDescriptorStorageStatus::lowered_local_descriptor,
        .element_size_bytes = 4,
    });

    auto forward_items_function = direct_dynamic_array_forwarding_function("forward_items");
    context.source_functions["forward_items"] = &forward_items_function;

    auto forward_payload_box_function = direct_payload_box_forwarding_function("forward_payload_box");
    context.source_functions["forward_payload_box"] = &forward_payload_box_function;

    auto forward_payload_box_with_harmless_local_function =
        direct_payload_box_forwarding_function_with_harmless_local("forward_payload_box_with_harmless_local");
    context.source_functions["forward_payload_box_with_harmless_local"] =
        &forward_payload_box_with_harmless_local_function;

    auto forward_outer_payload_box_function =
        direct_outer_payload_box_forwarding_function("forward_outer_payload_box");
    context.source_functions["forward_outer_payload_box"] = &forward_outer_payload_box_function;

    auto forward_outer_payload_box_with_harmless_local_function =
        direct_outer_payload_box_forwarding_function_with_harmless_local(
            "forward_outer_payload_box_with_harmless_local"
        );
    context.source_functions["forward_outer_payload_box_with_harmless_local"] =
        &forward_outer_payload_box_with_harmless_local_function;

    auto forward_holder_function = direct_holder_forwarding_function("forward_holder");
    context.source_functions["forward_holder"] = &forward_holder_function;

    auto forward_holder_with_harmless_local_function =
        direct_holder_forwarding_function_with_harmless_local("forward_holder_with_harmless_local");
    context.source_functions["forward_holder_with_harmless_local"] =
        &forward_holder_with_harmless_local_function;

    auto forward_packet_function = direct_packet_forwarding_function("forward_packet");
    context.source_functions["forward_packet"] = &forward_packet_function;

    auto forward_packet_with_harmless_local_function =
        direct_packet_forwarding_function_with_harmless_local("forward_packet_with_harmless_local");
    context.source_functions["forward_packet_with_harmless_local"] =
        &forward_packet_with_harmless_local_function;

    auto forward_payload_box_extra_function = orison::syntax::FunctionSyntax {};
    forward_payload_box_extra_function.name = "forward_payload_box_extra";
    forward_payload_box_extra_function.parameters.push_back(payload_box_parameter());
    forward_payload_box_extra_function.body_statements.push_back(expression_statement(name("box")));
    forward_payload_box_extra_function.body_statements.push_back(expression_statement(name("box")));
    context.source_functions["forward_payload_box_extra"] = &forward_payload_box_extra_function;

    auto forward_payload_box_mismatch_function = orison::syntax::FunctionSyntax {};
    forward_payload_box_mismatch_function.name = "forward_payload_box_mismatch";
    forward_payload_box_mismatch_function.parameters.push_back(payload_box_parameter("left_box"));
    forward_payload_box_mismatch_function.parameters.push_back(payload_box_parameter("right_box"));
    forward_payload_box_mismatch_function.body_statements.push_back(if_statement(
        one_statement_block(expression_statement(name("left_box"))),
        one_statement_block(expression_statement(name("right_box")))
    ));
    context.source_functions["forward_payload_box_mismatch"] = &forward_payload_box_mismatch_function;

    auto forward_outer_payload_box_extra_function = orison::syntax::FunctionSyntax {};
    forward_outer_payload_box_extra_function.name = "forward_outer_payload_box_extra";
    forward_outer_payload_box_extra_function.parameters.push_back(outer_payload_box_parameter());
    forward_outer_payload_box_extra_function.body_statements.push_back(expression_statement(name("box")));
    forward_outer_payload_box_extra_function.body_statements.push_back(expression_statement(name("box")));
    context.source_functions["forward_outer_payload_box_extra"] = &forward_outer_payload_box_extra_function;

    auto forward_outer_payload_box_mismatch_function = orison::syntax::FunctionSyntax {};
    forward_outer_payload_box_mismatch_function.name = "forward_outer_payload_box_mismatch";
    forward_outer_payload_box_mismatch_function.parameters.push_back(outer_payload_box_parameter("left_box"));
    forward_outer_payload_box_mismatch_function.parameters.push_back(outer_payload_box_parameter("right_box"));
    forward_outer_payload_box_mismatch_function.body_statements.push_back(if_statement(
        one_statement_block(expression_statement(name("left_box"))),
        one_statement_block(expression_statement(name("right_box")))
    ));
    context.source_functions["forward_outer_payload_box_mismatch"] =
        &forward_outer_payload_box_mismatch_function;

    auto forward_holder_extra_function = orison::syntax::FunctionSyntax {};
    forward_holder_extra_function.name = "forward_holder_extra";
    forward_holder_extra_function.parameters.push_back(holder_parameter());
    forward_holder_extra_function.body_statements.push_back(expression_statement(name("holder")));
    forward_holder_extra_function.body_statements.push_back(expression_statement(name("holder")));
    context.source_functions["forward_holder_extra"] = &forward_holder_extra_function;

    auto forward_holder_mismatch_function = orison::syntax::FunctionSyntax {};
    forward_holder_mismatch_function.name = "forward_holder_mismatch";
    forward_holder_mismatch_function.parameters.push_back(holder_parameter("left_holder"));
    forward_holder_mismatch_function.parameters.push_back(holder_parameter("right_holder"));
    forward_holder_mismatch_function.body_statements.push_back(if_statement(
        one_statement_block(expression_statement(name("left_holder"))),
        one_statement_block(expression_statement(name("right_holder")))
    ));
    context.source_functions["forward_holder_mismatch"] = &forward_holder_mismatch_function;

    auto forward_packet_extra_function = orison::syntax::FunctionSyntax {};
    forward_packet_extra_function.name = "forward_packet_extra";
    forward_packet_extra_function.parameters.push_back(packet_parameter());
    forward_packet_extra_function.body_statements.push_back(expression_statement(name("packet")));
    forward_packet_extra_function.body_statements.push_back(expression_statement(name("packet")));
    context.source_functions["forward_packet_extra"] = &forward_packet_extra_function;

    auto forward_packet_mismatch_function = orison::syntax::FunctionSyntax {};
    forward_packet_mismatch_function.name = "forward_packet_mismatch";
    forward_packet_mismatch_function.parameters.push_back(packet_parameter("left_packet"));
    forward_packet_mismatch_function.parameters.push_back(packet_parameter("right_packet"));
    forward_packet_mismatch_function.body_statements.push_back(if_statement(
        one_statement_block(expression_statement(name("left_packet"))),
        one_statement_block(expression_statement(name("right_packet")))
    ));
    context.source_functions["forward_packet_mismatch"] = &forward_packet_mismatch_function;

    auto forward_again_function = call_dynamic_array_forwarding_function("forward_again", "forward_items");
    context.source_functions["forward_again"] = &forward_again_function;

    auto forward_ternary_argument_function = orison::syntax::FunctionSyntax {};
    forward_ternary_argument_function.name = "forward_ternary_argument";
    forward_ternary_argument_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_ternary_argument_function.body_statements.push_back(expression_statement(call(
        "forward_items",
        ternary(name("flag"), name("items"), name("items"))
    )));
    context.source_functions["forward_ternary_argument"] = &forward_ternary_argument_function;

    auto forward_missing_argument_function = orison::syntax::FunctionSyntax {};
    forward_missing_argument_function.name = "forward_missing_argument";
    forward_missing_argument_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_missing_argument_function.body_statements.push_back(expression_statement(call("forward_items")));
    context.source_functions["forward_missing_argument"] = &forward_missing_argument_function;

    auto forward_literal_argument_function = orison::syntax::FunctionSyntax {};
    forward_literal_argument_function.name = "forward_literal_argument";
    forward_literal_argument_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_literal_argument_function.body_statements.push_back(
        expression_statement(call("forward_items", integer_literal("1")))
    );
    context.source_functions["forward_literal_argument"] = &forward_literal_argument_function;

    auto forward_unknown_owner_argument_function = orison::syntax::FunctionSyntax {};
    forward_unknown_owner_argument_function.name = "forward_unknown_owner_argument";
    forward_unknown_owner_argument_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_unknown_owner_argument_function.body_statements.push_back(
        expression_statement(call("forward_items", name("other")))
    );
    context.source_functions["forward_unknown_owner_argument"] = &forward_unknown_owner_argument_function;

    auto forward_projected_argument_function = orison::syntax::FunctionSyntax {};
    forward_projected_argument_function.name = "forward_projected_argument";
    forward_projected_argument_function.parameters.push_back(payload_box_parameter());
    forward_projected_argument_function.body_statements.push_back(
        expression_statement(call("forward_items", member(name("box"), "values")))
    );
    context.source_functions["forward_projected_argument"] = &forward_projected_argument_function;

    auto forward_unknown_callee_function = orison::syntax::FunctionSyntax {};
    forward_unknown_callee_function.name = "forward_unknown_callee";
    forward_unknown_callee_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_unknown_callee_function.body_statements.push_back(
        expression_statement(call("not_a_forwarding_helper", name("items")))
    );
    context.source_functions["forward_unknown_callee"] = &forward_unknown_callee_function;

    auto forward_alias_function = orison::syntax::FunctionSyntax {};
    forward_alias_function.name = "forward_alias";
    forward_alias_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_alias_function.body_statements.push_back(dynamic_array_var_statement("alias", name("items")));
    forward_alias_function.body_statements.push_back(expression_statement(name("alias")));
    context.source_functions["forward_alias"] = &forward_alias_function;

    auto forward_alias_let_function = orison::syntax::FunctionSyntax {};
    forward_alias_let_function.name = "forward_alias_let";
    forward_alias_let_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_alias_let_function.body_statements.push_back(dynamic_array_let_statement("alias", name("items")));
    forward_alias_let_function.body_statements.push_back(expression_statement(name("alias")));
    context.source_functions["forward_alias_let"] = &forward_alias_let_function;

    auto forward_final_if_function = orison::syntax::FunctionSyntax {};
    forward_final_if_function.name = "forward_final_if";
    forward_final_if_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_final_if_function.body_statements.push_back(if_statement(
        one_statement_block(expression_statement(name("items"))),
        one_statement_block(expression_statement(call("forward_items", name("items"))))
    ));
    context.source_functions["forward_final_if"] = &forward_final_if_function;

    auto forward_final_switch_function = orison::syntax::FunctionSyntax {};
    forward_final_switch_function.name = "forward_final_switch";
    forward_final_switch_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_final_switch_function.body_statements.push_back(switch_statement(
        one_statement_block(expression_statement(name("items"))),
        one_statement_block(expression_statement(call("forward_items", name("items"))))
    ));
    context.source_functions["forward_final_switch"] = &forward_final_switch_function;

    auto forward_final_if_alias_function = orison::syntax::FunctionSyntax {};
    forward_final_if_alias_function.name = "forward_final_if_alias";
    forward_final_if_alias_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_final_if_alias_function.body_statements.push_back(if_statement(
        two_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            expression_statement(name("alias"))
        ),
        two_statement_block(
            dynamic_array_var_statement("alias", name("items")),
            expression_statement(name("alias"))
        )
    ));
    context.source_functions["forward_final_if_alias"] = &forward_final_if_alias_function;

    auto forward_final_switch_alias_function = orison::syntax::FunctionSyntax {};
    forward_final_switch_alias_function.name = "forward_final_switch_alias";
    forward_final_switch_alias_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_final_switch_alias_function.body_statements.push_back(switch_statement(
        two_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            expression_statement(name("alias"))
        ),
        two_statement_block(
            dynamic_array_var_statement("alias", name("items")),
            expression_statement(name("alias"))
        )
    ));
    context.source_functions["forward_final_switch_alias"] = &forward_final_switch_alias_function;

    auto forward_final_if_alias_with_extra_function = orison::syntax::FunctionSyntax {};
    forward_final_if_alias_with_extra_function.name = "forward_final_if_alias_with_extra";
    forward_final_if_alias_with_extra_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_final_if_alias_with_extra_function.body_statements.push_back(if_statement(
        three_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            expression_statement(name("items")),
            expression_statement(name("alias"))
        ),
        two_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            expression_statement(name("alias"))
        )
    ));
    context.source_functions["forward_final_if_alias_with_extra"] = &forward_final_if_alias_with_extra_function;

    auto forward_final_switch_alias_with_extra_function = orison::syntax::FunctionSyntax {};
    forward_final_switch_alias_with_extra_function.name = "forward_final_switch_alias_with_extra";
    forward_final_switch_alias_with_extra_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_final_switch_alias_with_extra_function.body_statements.push_back(switch_statement(
        three_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            expression_statement(name("items")),
            expression_statement(name("alias"))
        ),
        two_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            expression_statement(name("alias"))
        )
    ));
    context.source_functions["forward_final_switch_alias_with_extra"] =
        &forward_final_switch_alias_with_extra_function;

    auto forward_final_if_alias_with_harmless_local_function = orison::syntax::FunctionSyntax {};
    forward_final_if_alias_with_harmless_local_function.name = "forward_final_if_alias_with_harmless_local";
    forward_final_if_alias_with_harmless_local_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_final_if_alias_with_harmless_local_function.body_statements.push_back(if_statement(
        three_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            int64_var_statement("marker", integer_literal("1")),
            expression_statement(name("alias"))
        ),
        two_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            expression_statement(name("alias"))
        )
    ));
    context.source_functions["forward_final_if_alias_with_harmless_local"] =
        &forward_final_if_alias_with_harmless_local_function;

    auto forward_final_switch_alias_with_harmless_local_function = orison::syntax::FunctionSyntax {};
    forward_final_switch_alias_with_harmless_local_function.name = "forward_final_switch_alias_with_harmless_local";
    forward_final_switch_alias_with_harmless_local_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_final_switch_alias_with_harmless_local_function.body_statements.push_back(switch_statement(
        three_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            int64_var_statement("marker", integer_literal("1")),
            expression_statement(name("alias"))
        ),
        two_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            expression_statement(name("alias"))
        )
    ));
    context.source_functions["forward_final_switch_alias_with_harmless_local"] =
        &forward_final_switch_alias_with_harmless_local_function;

    auto forward_final_if_alias_with_multi_harmless_locals_function = orison::syntax::FunctionSyntax {};
    forward_final_if_alias_with_multi_harmless_locals_function.name =
        "forward_final_if_alias_with_multi_harmless_locals";
    forward_final_if_alias_with_multi_harmless_locals_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_final_if_alias_with_multi_harmless_locals_function.body_statements.push_back(if_statement(
        four_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            int64_var_statement("first", integer_literal("1")),
            int64_var_statement("second", integer_literal("2")),
            expression_statement(name("alias"))
        ),
        three_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            int64_var_statement("fallback", integer_literal("3")),
            expression_statement(name("alias"))
        )
    ));
    context.source_functions["forward_final_if_alias_with_multi_harmless_locals"] =
        &forward_final_if_alias_with_multi_harmless_locals_function;

    auto forward_final_switch_alias_with_multi_harmless_locals_function = orison::syntax::FunctionSyntax {};
    forward_final_switch_alias_with_multi_harmless_locals_function.name =
        "forward_final_switch_alias_with_multi_harmless_locals";
    forward_final_switch_alias_with_multi_harmless_locals_function.parameters.push_back(
        dynamic_array_uint32_parameter()
    );
    forward_final_switch_alias_with_multi_harmless_locals_function.body_statements.push_back(switch_statement(
        four_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            int64_var_statement("first", integer_literal("1")),
            int64_var_statement("second", integer_literal("2")),
            expression_statement(name("alias"))
        ),
        three_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            int64_var_statement("fallback", integer_literal("3")),
            expression_statement(name("alias"))
        )
    ));
    context.source_functions["forward_final_switch_alias_with_multi_harmless_locals"] =
        &forward_final_switch_alias_with_multi_harmless_locals_function;

    auto forward_final_if_alias_with_owner_in_ternary_alternate_function = orison::syntax::FunctionSyntax {};
    forward_final_if_alias_with_owner_in_ternary_alternate_function.name =
        "forward_final_if_alias_with_owner_in_ternary_alternate";
    forward_final_if_alias_with_owner_in_ternary_alternate_function.parameters.push_back(
        dynamic_array_uint32_parameter()
    );
    forward_final_if_alias_with_owner_in_ternary_alternate_function.body_statements.push_back(if_statement(
        three_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            int64_var_statement(
                "marker",
                ternary(name("flag"), integer_literal("1"), index(name("items"), integer_literal("0")))
            ),
            expression_statement(name("alias"))
        ),
        two_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            expression_statement(name("alias"))
        )
    ));
    context.source_functions["forward_final_if_alias_with_owner_in_ternary_alternate"] =
        &forward_final_if_alias_with_owner_in_ternary_alternate_function;

    auto forward_final_switch_alias_with_owner_in_ternary_alternate_function = orison::syntax::FunctionSyntax {};
    forward_final_switch_alias_with_owner_in_ternary_alternate_function.name =
        "forward_final_switch_alias_with_owner_in_ternary_alternate";
    forward_final_switch_alias_with_owner_in_ternary_alternate_function.parameters.push_back(
        dynamic_array_uint32_parameter()
    );
    forward_final_switch_alias_with_owner_in_ternary_alternate_function.body_statements.push_back(switch_statement(
        three_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            int64_var_statement(
                "marker",
                ternary(name("flag"), integer_literal("1"), index(name("items"), integer_literal("0")))
            ),
            expression_statement(name("alias"))
        ),
        two_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            expression_statement(name("alias"))
        )
    ));
    context.source_functions["forward_final_switch_alias_with_owner_in_ternary_alternate"] =
        &forward_final_switch_alias_with_owner_in_ternary_alternate_function;

    auto owner_read_scalar_functions = std::vector<orison::syntax::FunctionSyntax> {};
    owner_read_scalar_functions.reserve(9);
    auto add_owner_read_scalar_functions = [&](std::string shape_name, OwnerReadScalarShape shape) {
        {
            auto function = orison::syntax::FunctionSyntax {};
            function.name = "forward_alias_with_owner_in_" + shape_name + "_local";
            function.parameters.push_back(dynamic_array_uint32_parameter());
            function.body_statements.push_back(dynamic_array_var_statement("alias", name("items")));
            function.body_statements.push_back(int64_var_statement("marker", owner_read_scalar_expression(shape)));
            function.body_statements.push_back(expression_statement(name("alias")));
            owner_read_scalar_functions.push_back(std::move(function));
            context.source_functions[owner_read_scalar_functions.back().name] = &owner_read_scalar_functions.back();
        }
        {
            auto function = orison::syntax::FunctionSyntax {};
            function.name = "forward_final_if_alias_with_owner_in_" + shape_name + "_local";
            function.parameters.push_back(dynamic_array_uint32_parameter());
            function.body_statements.push_back(if_statement(
                three_statement_block(
                    dynamic_array_let_statement("alias", name("items")),
                    int64_var_statement("marker", owner_read_scalar_expression(shape)),
                    expression_statement(name("alias"))
                ),
                two_statement_block(
                    dynamic_array_let_statement("alias", name("items")),
                    expression_statement(name("alias"))
                )
            ));
            owner_read_scalar_functions.push_back(std::move(function));
            context.source_functions[owner_read_scalar_functions.back().name] = &owner_read_scalar_functions.back();
        }
        {
            auto function = orison::syntax::FunctionSyntax {};
            function.name = "forward_final_switch_alias_with_owner_in_" + shape_name + "_local";
            function.parameters.push_back(dynamic_array_uint32_parameter());
            function.body_statements.push_back(switch_statement(
                three_statement_block(
                    dynamic_array_let_statement("alias", name("items")),
                    int64_var_statement("marker", owner_read_scalar_expression(shape)),
                    expression_statement(name("alias"))
                ),
                two_statement_block(
                    dynamic_array_let_statement("alias", name("items")),
                    expression_statement(name("alias"))
                )
            ));
            owner_read_scalar_functions.push_back(std::move(function));
            context.source_functions[owner_read_scalar_functions.back().name] = &owner_read_scalar_functions.back();
        }
    };
    add_owner_read_scalar_functions("binary", OwnerReadScalarShape::binary);
    add_owner_read_scalar_functions("cast", OwnerReadScalarShape::cast);
    add_owner_read_scalar_functions("unary", OwnerReadScalarShape::unary);

    auto forward_final_if_alias_reassigned_function = orison::syntax::FunctionSyntax {};
    forward_final_if_alias_reassigned_function.name = "forward_final_if_alias_reassigned";
    forward_final_if_alias_reassigned_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_final_if_alias_reassigned_function.body_statements.push_back(if_statement(
        three_statement_block(
            dynamic_array_var_statement("alias", name("items")),
            assignment_statement(name("alias"), name("items")),
            expression_statement(name("alias"))
        ),
        two_statement_block(
            dynamic_array_var_statement("alias", name("items")),
            expression_statement(name("alias"))
        )
    ));
    context.source_functions["forward_final_if_alias_reassigned"] = &forward_final_if_alias_reassigned_function;

    auto forward_final_switch_alias_reassigned_function = orison::syntax::FunctionSyntax {};
    forward_final_switch_alias_reassigned_function.name = "forward_final_switch_alias_reassigned";
    forward_final_switch_alias_reassigned_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_final_switch_alias_reassigned_function.body_statements.push_back(switch_statement(
        three_statement_block(
            dynamic_array_var_statement("alias", name("items")),
            assignment_statement(name("alias"), name("items")),
            expression_statement(name("alias"))
        ),
        two_statement_block(
            dynamic_array_var_statement("alias", name("items")),
            expression_statement(name("alias"))
        )
    ));
    context.source_functions["forward_final_switch_alias_reassigned"] =
        &forward_final_switch_alias_reassigned_function;

    auto forward_final_if_switch_alias_reassigned_function = orison::syntax::FunctionSyntax {};
    forward_final_if_switch_alias_reassigned_function.name = "forward_final_if_switch_alias_reassigned";
    forward_final_if_switch_alias_reassigned_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_final_if_switch_alias_reassigned_function.body_statements.push_back(if_statement(
        three_statement_block(
            dynamic_array_var_statement("alias", name("items")),
            assignment_statement(name("alias"), name("items")),
            expression_statement(name("alias"))
        ),
        one_statement_block(switch_statement(
            two_statement_block(
                dynamic_array_var_statement("alias", name("items")),
                expression_statement(name("alias"))
            ),
            two_statement_block(
                dynamic_array_var_statement("alias", name("items")),
                expression_statement(name("alias"))
            )
        ))
    ));
    context.source_functions["forward_final_if_switch_alias_reassigned"] =
        &forward_final_if_switch_alias_reassigned_function;

    auto forward_final_if_switch_function = orison::syntax::FunctionSyntax {};
    forward_final_if_switch_function.name = "forward_final_if_switch";
    forward_final_if_switch_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_final_if_switch_function.body_statements.push_back(if_statement(
        one_statement_block(expression_statement(name("items"))),
        one_statement_block(switch_statement(
            one_statement_block(expression_statement(call("forward_items", name("items")))),
            one_statement_block(expression_statement(name("items")))
        ))
    ));
    context.source_functions["forward_final_if_switch"] = &forward_final_if_switch_function;

    auto forward_final_if_switch_alias_function = orison::syntax::FunctionSyntax {};
    forward_final_if_switch_alias_function.name = "forward_final_if_switch_alias";
    forward_final_if_switch_alias_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_final_if_switch_alias_function.body_statements.push_back(if_statement(
        two_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            expression_statement(name("alias"))
        ),
        one_statement_block(switch_statement(
            two_statement_block(
                dynamic_array_let_statement("alias", name("items")),
                expression_statement(name("alias"))
            ),
            two_statement_block(
                dynamic_array_var_statement("alias", name("items")),
                expression_statement(name("alias"))
            )
        ))
    ));
    context.source_functions["forward_final_if_switch_alias"] = &forward_final_if_switch_alias_function;

    auto forward_final_if_switch_alias_with_owner_in_ternary_alternate_function =
        orison::syntax::FunctionSyntax {};
    forward_final_if_switch_alias_with_owner_in_ternary_alternate_function.name =
        "forward_final_if_switch_alias_with_owner_in_ternary_alternate";
    forward_final_if_switch_alias_with_owner_in_ternary_alternate_function.parameters.push_back(
        dynamic_array_uint32_parameter()
    );
    forward_final_if_switch_alias_with_owner_in_ternary_alternate_function.body_statements.push_back(if_statement(
        three_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            int64_var_statement(
                "marker",
                ternary(name("flag"), integer_literal("1"), index(name("items"), integer_literal("0")))
            ),
            expression_statement(name("alias"))
        ),
        one_statement_block(switch_statement(
            two_statement_block(
                dynamic_array_let_statement("alias", name("items")),
                expression_statement(name("alias"))
            ),
            two_statement_block(
                dynamic_array_var_statement("alias", name("items")),
                expression_statement(name("alias"))
            )
        ))
    ));
    context.source_functions["forward_final_if_switch_alias_with_owner_in_ternary_alternate"] =
        &forward_final_if_switch_alias_with_owner_in_ternary_alternate_function;

    auto forward_final_if_mismatch_function = orison::syntax::FunctionSyntax {};
    forward_final_if_mismatch_function.name = "forward_final_if_mismatch";
    forward_final_if_mismatch_function.parameters.push_back(dynamic_array_uint32_parameter("left"));
    forward_final_if_mismatch_function.parameters.push_back(dynamic_array_uint32_parameter("right"));
    forward_final_if_mismatch_function.body_statements.push_back(if_statement(
        one_statement_block(expression_statement(name("left"))),
        one_statement_block(expression_statement(call("forward_items", name("right"))))
    ));
    context.source_functions["forward_final_if_mismatch"] = &forward_final_if_mismatch_function;

    auto forward_final_switch_mismatch_function = orison::syntax::FunctionSyntax {};
    forward_final_switch_mismatch_function.name = "forward_final_switch_mismatch";
    forward_final_switch_mismatch_function.parameters.push_back(dynamic_array_uint32_parameter("left"));
    forward_final_switch_mismatch_function.parameters.push_back(dynamic_array_uint32_parameter("right"));
    forward_final_switch_mismatch_function.body_statements.push_back(switch_statement(
        one_statement_block(expression_statement(name("left"))),
        one_statement_block(expression_statement(call("forward_items", name("right"))))
    ));
    context.source_functions["forward_final_switch_mismatch"] = &forward_final_switch_mismatch_function;

    auto forward_final_if_switch_mismatch_function = orison::syntax::FunctionSyntax {};
    forward_final_if_switch_mismatch_function.name = "forward_final_if_switch_mismatch";
    forward_final_if_switch_mismatch_function.parameters.push_back(dynamic_array_uint32_parameter("left"));
    forward_final_if_switch_mismatch_function.parameters.push_back(dynamic_array_uint32_parameter("right"));
    forward_final_if_switch_mismatch_function.body_statements.push_back(if_statement(
        one_statement_block(expression_statement(name("left"))),
        one_statement_block(switch_statement(
            one_statement_block(expression_statement(call("forward_items", name("right")))),
            one_statement_block(expression_statement(name("left")))
        ))
    ));
    context.source_functions["forward_final_if_switch_mismatch"] = &forward_final_if_switch_mismatch_function;

    auto forward_final_switch_if_function = orison::syntax::FunctionSyntax {};
    forward_final_switch_if_function.name = "forward_final_switch_if";
    forward_final_switch_if_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_final_switch_if_function.body_statements.push_back(switch_statement(
        one_statement_block(expression_statement(name("items"))),
        one_statement_block(if_statement(
            one_statement_block(expression_statement(call("forward_items", name("items")))),
            one_statement_block(expression_statement(name("items")))
        ))
    ));
    context.source_functions["forward_final_switch_if"] = &forward_final_switch_if_function;

    auto forward_final_switch_if_alias_function = orison::syntax::FunctionSyntax {};
    forward_final_switch_if_alias_function.name = "forward_final_switch_if_alias";
    forward_final_switch_if_alias_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_final_switch_if_alias_function.body_statements.push_back(switch_statement(
        two_statement_block(
            dynamic_array_let_statement("alias", name("items")),
            expression_statement(name("alias"))
        ),
        one_statement_block(if_statement(
            two_statement_block(
                dynamic_array_let_statement("alias", name("items")),
                expression_statement(name("alias"))
            ),
            two_statement_block(
                dynamic_array_var_statement("alias", name("items")),
                expression_statement(name("alias"))
            )
        ))
    ));
    context.source_functions["forward_final_switch_if_alias"] = &forward_final_switch_if_alias_function;

    auto forward_final_switch_if_alias_with_owner_in_ternary_alternate_function =
        orison::syntax::FunctionSyntax {};
    forward_final_switch_if_alias_with_owner_in_ternary_alternate_function.name =
        "forward_final_switch_if_alias_with_owner_in_ternary_alternate";
    forward_final_switch_if_alias_with_owner_in_ternary_alternate_function.parameters.push_back(
        dynamic_array_uint32_parameter()
    );
    forward_final_switch_if_alias_with_owner_in_ternary_alternate_function.body_statements.push_back(
        switch_statement(
            three_statement_block(
                dynamic_array_let_statement("alias", name("items")),
                int64_var_statement(
                    "marker",
                    ternary(name("flag"), integer_literal("1"), index(name("items"), integer_literal("0")))
                ),
                expression_statement(name("alias"))
            ),
            one_statement_block(if_statement(
                two_statement_block(
                    dynamic_array_let_statement("alias", name("items")),
                    expression_statement(name("alias"))
                ),
                two_statement_block(
                    dynamic_array_var_statement("alias", name("items")),
                    expression_statement(name("alias"))
                )
            ))
        )
    );
    context.source_functions["forward_final_switch_if_alias_with_owner_in_ternary_alternate"] =
        &forward_final_switch_if_alias_with_owner_in_ternary_alternate_function;

    auto forward_final_switch_if_alias_reassigned_function = orison::syntax::FunctionSyntax {};
    forward_final_switch_if_alias_reassigned_function.name = "forward_final_switch_if_alias_reassigned";
    forward_final_switch_if_alias_reassigned_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_final_switch_if_alias_reassigned_function.body_statements.push_back(switch_statement(
        three_statement_block(
            dynamic_array_var_statement("alias", name("items")),
            assignment_statement(name("alias"), name("items")),
            expression_statement(name("alias"))
        ),
        one_statement_block(if_statement(
            two_statement_block(
                dynamic_array_var_statement("alias", name("items")),
                expression_statement(name("alias"))
            ),
            two_statement_block(
                dynamic_array_var_statement("alias", name("items")),
                expression_statement(name("alias"))
            )
        ))
    ));
    context.source_functions["forward_final_switch_if_alias_reassigned"] =
        &forward_final_switch_if_alias_reassigned_function;

    auto forward_final_switch_if_mismatch_function = orison::syntax::FunctionSyntax {};
    forward_final_switch_if_mismatch_function.name = "forward_final_switch_if_mismatch";
    forward_final_switch_if_mismatch_function.parameters.push_back(dynamic_array_uint32_parameter("left"));
    forward_final_switch_if_mismatch_function.parameters.push_back(dynamic_array_uint32_parameter("right"));
    forward_final_switch_if_mismatch_function.body_statements.push_back(switch_statement(
        one_statement_block(expression_statement(name("left"))),
        one_statement_block(if_statement(
            one_statement_block(expression_statement(call("forward_items", name("right")))),
            one_statement_block(expression_statement(name("left")))
        ))
    ));
    context.source_functions["forward_final_switch_if_mismatch"] = &forward_final_switch_if_mismatch_function;

    auto forward_alias_with_extra_function = orison::syntax::FunctionSyntax {};
    forward_alias_with_extra_function.name = "forward_alias_with_extra";
    forward_alias_with_extra_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_alias_with_extra_function.body_statements.push_back(dynamic_array_let_statement("alias", name("items")));
    forward_alias_with_extra_function.body_statements.push_back(expression_statement(name("items")));
    forward_alias_with_extra_function.body_statements.push_back(expression_statement(name("alias")));
    context.source_functions["forward_alias_with_extra"] = &forward_alias_with_extra_function;

    auto forward_alias_with_harmless_local_function = orison::syntax::FunctionSyntax {};
    forward_alias_with_harmless_local_function.name = "forward_alias_with_harmless_local";
    forward_alias_with_harmless_local_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_alias_with_harmless_local_function.body_statements.push_back(dynamic_array_var_statement("alias", name("items")));
    forward_alias_with_harmless_local_function.body_statements.push_back(int64_var_statement("marker", integer_literal("1")));
    forward_alias_with_harmless_local_function.body_statements.push_back(expression_statement(name("alias")));
    context.source_functions["forward_alias_with_harmless_local"] =
        &forward_alias_with_harmless_local_function;

    auto forward_alias_with_multi_harmless_locals_function = orison::syntax::FunctionSyntax {};
    forward_alias_with_multi_harmless_locals_function.name = "forward_alias_with_multi_harmless_locals";
    forward_alias_with_multi_harmless_locals_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_alias_with_multi_harmless_locals_function.body_statements.push_back(
        dynamic_array_var_statement("alias", name("items"))
    );
    forward_alias_with_multi_harmless_locals_function.body_statements.push_back(
        int64_var_statement("first", integer_literal("1"))
    );
    forward_alias_with_multi_harmless_locals_function.body_statements.push_back(
        int64_var_statement("second", integer_literal("2"))
    );
    forward_alias_with_multi_harmless_locals_function.body_statements.push_back(expression_statement(name("alias")));
    context.source_functions["forward_alias_with_multi_harmless_locals"] =
        &forward_alias_with_multi_harmless_locals_function;

    auto forward_alias_with_owner_in_ternary_alternate_function = orison::syntax::FunctionSyntax {};
    forward_alias_with_owner_in_ternary_alternate_function.name =
        "forward_alias_with_owner_in_ternary_alternate";
    forward_alias_with_owner_in_ternary_alternate_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_alias_with_owner_in_ternary_alternate_function.body_statements.push_back(
        dynamic_array_var_statement("alias", name("items"))
    );
    forward_alias_with_owner_in_ternary_alternate_function.body_statements.push_back(int64_var_statement(
        "marker",
        ternary(name("flag"), integer_literal("1"), index(name("items"), integer_literal("0")))
    ));
    forward_alias_with_owner_in_ternary_alternate_function.body_statements.push_back(
        expression_statement(name("alias"))
    );
    context.source_functions["forward_alias_with_owner_in_ternary_alternate"] =
        &forward_alias_with_owner_in_ternary_alternate_function;

    auto forward_alias_reassigned_function = orison::syntax::FunctionSyntax {};
    forward_alias_reassigned_function.name = "forward_alias_reassigned";
    forward_alias_reassigned_function.parameters.push_back(dynamic_array_uint32_parameter());
    forward_alias_reassigned_function.body_statements.push_back(dynamic_array_var_statement("alias", name("items")));
    forward_alias_reassigned_function.body_statements.push_back(assignment_statement(name("alias"), name("items")));
    forward_alias_reassigned_function.body_statements.push_back(expression_statement(name("alias")));
    context.source_functions["forward_alias_reassigned"] = &forward_alias_reassigned_function;

    auto forward_cycle_left_function =
        call_dynamic_array_forwarding_function("forward_cycle_left", "forward_cycle_right");
    context.source_functions["forward_cycle_left"] = &forward_cycle_left_function;

    auto forward_cycle_right_function =
        call_dynamic_array_forwarding_function("forward_cycle_right", "forward_cycle_left");
    context.source_functions["forward_cycle_right"] = &forward_cycle_right_function;

    auto depth_functions = std::vector<orison::syntax::FunctionSyntax> {};
    depth_functions.reserve(33);
    for (auto prefix : {"forward_limit", "forward_over"}) {
        auto const chain_length = std::string_view {prefix} == "forward_limit" ? 16 : 17;
        for (auto index = 1; index <= chain_length; ++index) {
            auto function_name = std::string {prefix} + std::to_string(index);
            auto function = index == chain_length
                ? direct_dynamic_array_forwarding_function(function_name)
                : call_dynamic_array_forwarding_function(
                    function_name,
                    std::string {prefix} + std::to_string(index + 1)
                );
            depth_functions.push_back(std::move(function));
            context.source_functions[depth_functions.back().name] = &depth_functions.back();
        }
    }

    auto named_dynamic_array_plan =
        orison::lowering::plan_dynamic_array_iterable_descriptor(name("items"), context, state);
    assert(
        named_dynamic_array_plan.kind ==
        orison::lowering::DynamicArrayIterableDescriptorPlanKind::named_descriptor_owner
    );
    assert(named_dynamic_array_plan.source_type_name == "DynamicArray<UInt32>");
    assert(named_dynamic_array_plan.element_source_type_name == "UInt32");
    assert(named_dynamic_array_plan.owner_name == "items");
    assert(named_dynamic_array_plan.descriptor_storage == "%items.addr");
    assert(named_dynamic_array_plan.can_lower_now);
    assert(named_dynamic_array_plan.cleanup_owner_proven);
    assert(
        named_dynamic_array_plan.cleanup_owner_proof_status ==
        orison::lowering::DynamicArrayIterableCleanupOwnerProofStatus::proven_lowered_local_descriptor
    );
    assert(
        orison::lowering::dynamic_array_iterable_descriptor_plan_report(named_dynamic_array_plan)
            .find("cleanup owner proven from lowered local descriptor") != std::string::npos
    );

    auto predicted_dynamic_array_plan =
        orison::lowering::plan_dynamic_array_iterable_descriptor(name("predicted_items"), context, state);
    assert(
        predicted_dynamic_array_plan.kind ==
        orison::lowering::DynamicArrayIterableDescriptorPlanKind::named_descriptor_owner
    );
    assert(predicted_dynamic_array_plan.can_lower_now);
    assert(!predicted_dynamic_array_plan.cleanup_owner_proven);
    assert(
        predicted_dynamic_array_plan.cleanup_owner_proof_status ==
        orison::lowering::DynamicArrayIterableCleanupOwnerProofStatus::predicted_owner_local
    );
    assert(
        orison::lowering::dynamic_array_iterable_descriptor_plan_report(predicted_dynamic_array_plan)
            .find("cleanup owner predicted from semantic descriptor origin") != std::string::npos
    );

    auto indexed_dynamic_array_expression = holders_element_zero_items();
    auto indexed_dynamic_array_plan =
        orison::lowering::plan_dynamic_array_iterable_descriptor(indexed_dynamic_array_expression, context, state);
    assert(
        indexed_dynamic_array_plan.kind ==
        orison::lowering::DynamicArrayIterableDescriptorPlanKind::named_descriptor_owner
    );
    assert(indexed_dynamic_array_plan.source_type_name == "DynamicArray<UInt32>");
    assert(indexed_dynamic_array_plan.element_source_type_name == "UInt32");
    assert(indexed_dynamic_array_plan.owner_name == "holders.element0.items");
    assert(indexed_dynamic_array_plan.descriptor_storage == "%holders.element0.items.addr0");
    assert(indexed_dynamic_array_plan.can_lower_now);
    assert(indexed_dynamic_array_plan.cleanup_owner_proven);

    auto cast_indexed_dynamic_array_plan = orison::lowering::plan_dynamic_array_iterable_descriptor(
        holders_cast_element_zero_items(),
        context,
        state
    );
    assert(cast_indexed_dynamic_array_plan.owner_name == "holders.element0.items");
    assert(cast_indexed_dynamic_array_plan.can_lower_now);
    assert(cast_indexed_dynamic_array_plan.cleanup_owner_proven);

    auto indexed_computed_handoff_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                holders_element_zero_items(),
                holders_element_zero_items()
            ),
            context,
            state
        );
    assert(
        indexed_computed_handoff_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(indexed_computed_handoff_plan.source_owner_name == "holders.element0.items");
    assert(indexed_computed_handoff_plan.handoff_owner_name == "holders.element0.items");
    assert(indexed_computed_handoff_plan.descriptor_storage_name == "%holders.element0.items.addr0");
    assert(indexed_computed_handoff_plan.descriptor_storage_available);
    assert(indexed_computed_handoff_plan.cleanup_owner_proven);

    auto indexed_nested_computed_handoff_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                holders_element_zero_items(),
                ternary(
                    name("fallback"),
                    holders_cast_element_zero_items(),
                    holders_element_zero_items()
                )
            ),
            context,
            state
        );
    assert(
        indexed_nested_computed_handoff_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(indexed_nested_computed_handoff_plan.source_owner_name == "holders.element0.items");
    assert(indexed_nested_computed_handoff_plan.handoff_owner_name == "holders.element0.items");
    assert(indexed_nested_computed_handoff_plan.descriptor_storage_name == "%holders.element0.items.addr0");
    assert(indexed_nested_computed_handoff_plan.descriptor_storage_available);
    assert(indexed_nested_computed_handoff_plan.cleanup_owner_proven);

    auto nested_indexed_dynamic_array_plan = orison::lowering::plan_dynamic_array_iterable_descriptor(
        grid_element_one_zero_items(),
        context,
        state
    );
    assert(
        nested_indexed_dynamic_array_plan.kind ==
        orison::lowering::DynamicArrayIterableDescriptorPlanKind::named_descriptor_owner
    );
    assert(nested_indexed_dynamic_array_plan.source_type_name == "DynamicArray<UInt32>");
    assert(nested_indexed_dynamic_array_plan.element_source_type_name == "UInt32");
    assert(nested_indexed_dynamic_array_plan.owner_name == "grid.element1.element0.items");
    assert(nested_indexed_dynamic_array_plan.descriptor_storage == "%grid.element1.element0.items.addr0");
    assert(nested_indexed_dynamic_array_plan.can_lower_now);
    assert(nested_indexed_dynamic_array_plan.cleanup_owner_proven);

    auto nested_cast_indexed_dynamic_array_plan = orison::lowering::plan_dynamic_array_iterable_descriptor(
        grid_cast_element_one_zero_items(),
        context,
        state
    );
    assert(nested_cast_indexed_dynamic_array_plan.owner_name == "grid.element1.element0.items");
    assert(nested_cast_indexed_dynamic_array_plan.descriptor_storage == "%grid.element1.element0.items.addr0");
    assert(nested_cast_indexed_dynamic_array_plan.can_lower_now);
    assert(nested_cast_indexed_dynamic_array_plan.cleanup_owner_proven);

    auto forwarded_parameter_computed_handoff_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                name("items"),
                call("forward_items", name("items"))
            ),
            context,
            state
        );
    assert(
        forwarded_parameter_computed_handoff_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(forwarded_parameter_computed_handoff_plan.source_owner_name == "items");
    assert(forwarded_parameter_computed_handoff_plan.handoff_owner_name == "items");
    assert(forwarded_parameter_computed_handoff_plan.descriptor_storage_name == "%items.addr");
    assert(forwarded_parameter_computed_handoff_plan.descriptor_storage_available);
    assert(forwarded_parameter_computed_handoff_plan.cleanup_owner_proven);

    auto multi_hop_forwarded_parameter_computed_handoff_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_again", name("items")),
                call("forward_again", name("items"))
            ),
            context,
            state
        );
    assert(
        multi_hop_forwarded_parameter_computed_handoff_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(multi_hop_forwarded_parameter_computed_handoff_plan.source_owner_name == "items");
    assert(multi_hop_forwarded_parameter_computed_handoff_plan.handoff_owner_name == "items");
    assert(multi_hop_forwarded_parameter_computed_handoff_plan.descriptor_storage_name == "%items.addr");
    assert(multi_hop_forwarded_parameter_computed_handoff_plan.descriptor_storage_available);
    assert(multi_hop_forwarded_parameter_computed_handoff_plan.cleanup_owner_proven);

    auto ternary_argument_forwarded_parameter_computed_handoff_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_ternary_argument", name("items")),
                call("forward_ternary_argument", name("items"))
            ),
            context,
            state
        );
    assert(
        ternary_argument_forwarded_parameter_computed_handoff_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(ternary_argument_forwarded_parameter_computed_handoff_plan.source_owner_name == "items");
    assert(ternary_argument_forwarded_parameter_computed_handoff_plan.descriptor_storage_name == "%items.addr");
    assert(ternary_argument_forwarded_parameter_computed_handoff_plan.cleanup_owner_proven);

    auto depth_limit_forwarded_parameter_computed_handoff_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_limit1", name("items")),
                call("forward_limit1", name("items"))
            ),
            context,
            state
        );
    assert(
        depth_limit_forwarded_parameter_computed_handoff_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(depth_limit_forwarded_parameter_computed_handoff_plan.source_owner_name == "items");
    assert(depth_limit_forwarded_parameter_computed_handoff_plan.handoff_owner_name == "items");
    assert(depth_limit_forwarded_parameter_computed_handoff_plan.descriptor_storage_name == "%items.addr");
    assert(depth_limit_forwarded_parameter_computed_handoff_plan.descriptor_storage_available);
    assert(depth_limit_forwarded_parameter_computed_handoff_plan.cleanup_owner_proven);

    auto forwarded_parameter_owner_mismatch_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                name("left"),
                call("forward_items", name("right"))
            ),
            context,
            state
        );
    assert(
        forwarded_parameter_owner_mismatch_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::ownership_join_blocked
    );
    assert(forwarded_parameter_owner_mismatch_plan.ownership_plan.branch_owner_names.size() == 2);
    assert(forwarded_parameter_owner_mismatch_plan.ownership_plan.branch_owner_names[0] == "left");
    assert(forwarded_parameter_owner_mismatch_plan.ownership_plan.branch_owner_names[1] == "right");
    assert(!forwarded_parameter_owner_mismatch_plan.descriptor_storage_available);
    assert(!forwarded_parameter_owner_mismatch_plan.cleanup_owner_proven);
    assert(!forwarded_parameter_owner_mismatch_plan.lowering_enabled);

    auto multi_hop_forwarded_parameter_owner_mismatch_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_again", name("left")),
                call("forward_again", name("right"))
            ),
            context,
            state
        );
    assert(
        multi_hop_forwarded_parameter_owner_mismatch_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::ownership_join_blocked
    );
    assert(multi_hop_forwarded_parameter_owner_mismatch_plan.ownership_plan.branch_owner_names.size() == 2);
    assert(multi_hop_forwarded_parameter_owner_mismatch_plan.ownership_plan.branch_owner_names[0] == "left");
    assert(multi_hop_forwarded_parameter_owner_mismatch_plan.ownership_plan.branch_owner_names[1] == "right");
    assert(!multi_hop_forwarded_parameter_owner_mismatch_plan.descriptor_storage_available);
    assert(!multi_hop_forwarded_parameter_owner_mismatch_plan.cleanup_owner_proven);
    assert(!multi_hop_forwarded_parameter_owner_mismatch_plan.lowering_enabled);

    auto assert_argument_shape_forwarded_parameter_plan = [&](std::string const& function_name) {
        auto plan = orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(name("flag"), call(function_name, name("items")), call(function_name, name("items"))),
            context,
            state
        );
        assert(
            plan.kind ==
            orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::unsupported_computed_shape
        );
        assert(
            plan.ownership_plan.kind ==
            orison::lowering::ComputedDynamicArrayIterableOwnershipPlanKind::unsupported_computed_shape
        );
        assert(
            plan.ownership_plan.unsupported_reason ==
            orison::lowering::ComputedDynamicArrayIterableUnsupportedReason::
                forwarded_owner_resolution_argument_shape
        );
        assert(plan.ownership_plan.branch_owner_names.empty());
        assert(!plan.descriptor_storage_available);
        assert(!plan.cleanup_owner_proven);
        assert(!plan.lowering_enabled);
    };
    assert_argument_shape_forwarded_parameter_plan("forward_missing_argument");
    assert_argument_shape_forwarded_parameter_plan("forward_literal_argument");
    assert_argument_shape_forwarded_parameter_plan("forward_unknown_owner_argument");

    auto projected_argument_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_projected_argument", name("returned")),
                call("forward_projected_argument", name("returned"))
            ),
            context,
            state
        );
    assert(
        projected_argument_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(projected_argument_forwarded_parameter_plan.source_owner_name == "returned.values");
    assert(projected_argument_forwarded_parameter_plan.handoff_owner_name == "returned.values");
    assert(projected_argument_forwarded_parameter_plan.descriptor_storage_name == "%returned.values.addr0");
    assert(projected_argument_forwarded_parameter_plan.descriptor_storage_available);
    assert(projected_argument_forwarded_parameter_plan.cleanup_owner_proven);

    auto unknown_callee_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_unknown_callee", name("items")),
                call("forward_unknown_callee", name("items"))
            ),
            context,
            state
        );
    assert(
        unknown_callee_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::unsupported_computed_shape
    );
    assert(
        unknown_callee_forwarded_parameter_plan.ownership_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableOwnershipPlanKind::unsupported_computed_shape
    );
    assert(
        unknown_callee_forwarded_parameter_plan.ownership_plan.unsupported_reason ==
        orison::lowering::ComputedDynamicArrayIterableUnsupportedReason::
            forwarded_owner_resolution_callee_shape
    );
    assert(unknown_callee_forwarded_parameter_plan.ownership_plan.branch_owner_names.empty());
    assert(!unknown_callee_forwarded_parameter_plan.descriptor_storage_available);
    assert(!unknown_callee_forwarded_parameter_plan.cleanup_owner_proven);
    assert(!unknown_callee_forwarded_parameter_plan.lowering_enabled);

    auto forwarded_owner_fallback_report_plan = orison::lowering::ComputedDynamicArrayIterableOwnershipPlan {};
    forwarded_owner_fallback_report_plan.kind =
        orison::lowering::ComputedDynamicArrayIterableOwnershipPlanKind::unsupported_computed_shape;
    forwarded_owner_fallback_report_plan.unsupported_reason =
        orison::lowering::ComputedDynamicArrayIterableUnsupportedReason::
            forwarded_owner_resolution_unsupported_shape;
    forwarded_owner_fallback_report_plan.source_type_name = "DynamicArray<UInt32>";
    assert(
        orison::lowering::computed_dynamic_array_iterable_failure_summary_report(
            forwarded_owner_fallback_report_plan
        ) == "computed DynamicArray unsupported shape: cannot prove a single owner for DynamicArray<UInt32>; "
            "forwarded owner resolution unsupported shape"
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_ownership_plan_report(
            forwarded_owner_fallback_report_plan
        ).find("unsupported reason forwarded owner resolution unsupported shape") != std::string::npos
    );

    auto cyclic_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_cycle_left", name("items")),
                call("forward_cycle_left", name("items"))
            ),
            context,
            state
        );
    assert(
        cyclic_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::unsupported_computed_shape
    );
    assert(
        cyclic_forwarded_parameter_plan.ownership_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableOwnershipPlanKind::unsupported_computed_shape
    );
    assert(
        cyclic_forwarded_parameter_plan.ownership_plan.unsupported_reason ==
        orison::lowering::ComputedDynamicArrayIterableUnsupportedReason::
            forwarded_owner_resolution_depth_exhausted
    );
    assert(cyclic_forwarded_parameter_plan.ownership_plan.branch_owner_names.empty());
    assert(!cyclic_forwarded_parameter_plan.descriptor_storage_available);
    assert(!cyclic_forwarded_parameter_plan.cleanup_owner_proven);
    assert(!cyclic_forwarded_parameter_plan.lowering_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_failure_summary_report(
            cyclic_forwarded_parameter_plan.ownership_plan
        ) == "computed DynamicArray unsupported shape: cannot prove a single owner for DynamicArray<UInt32>; "
            "forwarded owner resolution depth exhausted"
    );

    auto depth_overflow_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_over1", name("items")),
                call("forward_over1", name("items"))
            ),
            context,
            state
        );
    assert(
        depth_overflow_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::unsupported_computed_shape
    );
    assert(
        depth_overflow_forwarded_parameter_plan.ownership_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableOwnershipPlanKind::unsupported_computed_shape
    );
    assert(
        depth_overflow_forwarded_parameter_plan.ownership_plan.unsupported_reason ==
        orison::lowering::ComputedDynamicArrayIterableUnsupportedReason::
            forwarded_owner_resolution_depth_exhausted
    );
    assert(depth_overflow_forwarded_parameter_plan.ownership_plan.branch_owner_names.empty());
    assert(!depth_overflow_forwarded_parameter_plan.descriptor_storage_available);
    assert(!depth_overflow_forwarded_parameter_plan.cleanup_owner_proven);
    assert(!depth_overflow_forwarded_parameter_plan.lowering_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_ownership_plan_report(
            depth_overflow_forwarded_parameter_plan.ownership_plan
        ).find("unsupported reason forwarded owner resolution depth exhausted") != std::string::npos
    );

    auto local_alias_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_alias", name("items")),
                call("forward_alias", name("items"))
            ),
            context,
            state
        );
    assert(
        local_alias_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(local_alias_forwarded_parameter_plan.source_owner_name == "items");
    assert(local_alias_forwarded_parameter_plan.handoff_owner_name == "items");
    assert(local_alias_forwarded_parameter_plan.descriptor_storage_name == "%items.addr");
    assert(local_alias_forwarded_parameter_plan.descriptor_storage_available);
    assert(local_alias_forwarded_parameter_plan.cleanup_owner_proven);

    auto local_let_alias_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_alias_let", name("items")),
                call("forward_alias_let", name("items"))
            ),
            context,
            state
        );
    assert(
        local_let_alias_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(local_let_alias_forwarded_parameter_plan.source_owner_name == "items");
    assert(local_let_alias_forwarded_parameter_plan.handoff_owner_name == "items");
    assert(local_let_alias_forwarded_parameter_plan.descriptor_storage_name == "%items.addr");
    assert(local_let_alias_forwarded_parameter_plan.descriptor_storage_available);
    assert(local_let_alias_forwarded_parameter_plan.cleanup_owner_proven);

    auto final_if_alias_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_final_if_alias", name("items")),
                call("forward_final_if_alias", name("items"))
            ),
            context,
            state
        );
    assert(
        final_if_alias_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(final_if_alias_forwarded_parameter_plan.source_owner_name == "items");
    assert(final_if_alias_forwarded_parameter_plan.handoff_owner_name == "items");
    assert(final_if_alias_forwarded_parameter_plan.descriptor_storage_name == "%items.addr");
    assert(final_if_alias_forwarded_parameter_plan.descriptor_storage_available);
    assert(final_if_alias_forwarded_parameter_plan.cleanup_owner_proven);

    auto final_switch_alias_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_final_switch_alias", name("items")),
                call("forward_final_switch_alias", name("items"))
            ),
            context,
            state
        );
    assert(
        final_switch_alias_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(final_switch_alias_forwarded_parameter_plan.source_owner_name == "items");
    assert(final_switch_alias_forwarded_parameter_plan.handoff_owner_name == "items");
    assert(final_switch_alias_forwarded_parameter_plan.descriptor_storage_name == "%items.addr");
    assert(final_switch_alias_forwarded_parameter_plan.descriptor_storage_available);
    assert(final_switch_alias_forwarded_parameter_plan.cleanup_owner_proven);

    auto final_if_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_final_if", name("items")),
                call("forward_final_if", name("items"))
            ),
            context,
            state
        );
    assert(
        final_if_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(final_if_forwarded_parameter_plan.source_owner_name == "items");
    assert(final_if_forwarded_parameter_plan.handoff_owner_name == "items");
    assert(final_if_forwarded_parameter_plan.descriptor_storage_name == "%items.addr");
    assert(final_if_forwarded_parameter_plan.descriptor_storage_available);
    assert(final_if_forwarded_parameter_plan.cleanup_owner_proven);

    auto final_switch_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_final_switch", name("items")),
                call("forward_final_switch", name("items"))
            ),
            context,
            state
        );
    assert(
        final_switch_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(final_switch_forwarded_parameter_plan.source_owner_name == "items");
    assert(final_switch_forwarded_parameter_plan.handoff_owner_name == "items");
    assert(final_switch_forwarded_parameter_plan.descriptor_storage_name == "%items.addr");
    assert(final_switch_forwarded_parameter_plan.descriptor_storage_available);
    assert(final_switch_forwarded_parameter_plan.cleanup_owner_proven);

    auto final_if_switch_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_final_if_switch", name("items")),
                call("forward_final_if_switch", name("items"))
            ),
            context,
            state
        );
    assert(
        final_if_switch_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(final_if_switch_forwarded_parameter_plan.source_owner_name == "items");
    assert(final_if_switch_forwarded_parameter_plan.handoff_owner_name == "items");
    assert(final_if_switch_forwarded_parameter_plan.descriptor_storage_name == "%items.addr");
    assert(final_if_switch_forwarded_parameter_plan.descriptor_storage_available);
    assert(final_if_switch_forwarded_parameter_plan.cleanup_owner_proven);

    auto final_if_switch_alias_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_final_if_switch_alias", name("items")),
                call("forward_final_if_switch_alias", name("items"))
            ),
            context,
            state
        );
    assert(
        final_if_switch_alias_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(final_if_switch_alias_forwarded_parameter_plan.source_owner_name == "items");
    assert(final_if_switch_alias_forwarded_parameter_plan.handoff_owner_name == "items");
    assert(final_if_switch_alias_forwarded_parameter_plan.descriptor_storage_name == "%items.addr");
    assert(final_if_switch_alias_forwarded_parameter_plan.descriptor_storage_available);
    assert(final_if_switch_alias_forwarded_parameter_plan.cleanup_owner_proven);

    auto final_switch_if_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_final_switch_if", name("items")),
                call("forward_final_switch_if", name("items"))
            ),
            context,
            state
        );
    assert(
        final_switch_if_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(final_switch_if_forwarded_parameter_plan.source_owner_name == "items");
    assert(final_switch_if_forwarded_parameter_plan.handoff_owner_name == "items");
    assert(final_switch_if_forwarded_parameter_plan.descriptor_storage_name == "%items.addr");
    assert(final_switch_if_forwarded_parameter_plan.descriptor_storage_available);
    assert(final_switch_if_forwarded_parameter_plan.cleanup_owner_proven);

    auto final_switch_if_alias_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_final_switch_if_alias", name("items")),
                call("forward_final_switch_if_alias", name("items"))
            ),
            context,
            state
        );
    assert(
        final_switch_if_alias_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(final_switch_if_alias_forwarded_parameter_plan.source_owner_name == "items");
    assert(final_switch_if_alias_forwarded_parameter_plan.handoff_owner_name == "items");
    assert(final_switch_if_alias_forwarded_parameter_plan.descriptor_storage_name == "%items.addr");
    assert(final_switch_if_alias_forwarded_parameter_plan.descriptor_storage_available);
    assert(final_switch_if_alias_forwarded_parameter_plan.cleanup_owner_proven);

    auto local_alias_with_harmless_local_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_alias_with_harmless_local", name("items")),
                call("forward_alias_with_harmless_local", name("items"))
            ),
            context,
            state
        );
    assert(
        local_alias_with_harmless_local_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(local_alias_with_harmless_local_forwarded_parameter_plan.source_owner_name == "items");
    assert(local_alias_with_harmless_local_forwarded_parameter_plan.handoff_owner_name == "items");
    assert(local_alias_with_harmless_local_forwarded_parameter_plan.descriptor_storage_name == "%items.addr");
    assert(local_alias_with_harmless_local_forwarded_parameter_plan.descriptor_storage_available);
    assert(local_alias_with_harmless_local_forwarded_parameter_plan.cleanup_owner_proven);

    auto final_if_alias_with_harmless_local_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_final_if_alias_with_harmless_local", name("items")),
                call("forward_final_if_alias_with_harmless_local", name("items"))
            ),
            context,
            state
        );
    assert(
        final_if_alias_with_harmless_local_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(final_if_alias_with_harmless_local_forwarded_parameter_plan.source_owner_name == "items");
    assert(final_if_alias_with_harmless_local_forwarded_parameter_plan.handoff_owner_name == "items");
    assert(final_if_alias_with_harmless_local_forwarded_parameter_plan.descriptor_storage_name == "%items.addr");
    assert(final_if_alias_with_harmless_local_forwarded_parameter_plan.descriptor_storage_available);
    assert(final_if_alias_with_harmless_local_forwarded_parameter_plan.cleanup_owner_proven);

    auto final_switch_alias_with_harmless_local_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_final_switch_alias_with_harmless_local", name("items")),
                call("forward_final_switch_alias_with_harmless_local", name("items"))
            ),
            context,
            state
        );
    assert(
        final_switch_alias_with_harmless_local_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(final_switch_alias_with_harmless_local_forwarded_parameter_plan.source_owner_name == "items");
    assert(final_switch_alias_with_harmless_local_forwarded_parameter_plan.handoff_owner_name == "items");
    assert(final_switch_alias_with_harmless_local_forwarded_parameter_plan.descriptor_storage_name == "%items.addr");
    assert(final_switch_alias_with_harmless_local_forwarded_parameter_plan.descriptor_storage_available);
    assert(final_switch_alias_with_harmless_local_forwarded_parameter_plan.cleanup_owner_proven);

    auto local_alias_with_multi_harmless_locals_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_alias_with_multi_harmless_locals", name("items")),
                call("forward_alias_with_multi_harmless_locals", name("items"))
            ),
            context,
            state
        );
    assert(
        local_alias_with_multi_harmless_locals_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(local_alias_with_multi_harmless_locals_forwarded_parameter_plan.source_owner_name == "items");
    assert(local_alias_with_multi_harmless_locals_forwarded_parameter_plan.handoff_owner_name == "items");
    assert(local_alias_with_multi_harmless_locals_forwarded_parameter_plan.descriptor_storage_name == "%items.addr");
    assert(local_alias_with_multi_harmless_locals_forwarded_parameter_plan.descriptor_storage_available);
    assert(local_alias_with_multi_harmless_locals_forwarded_parameter_plan.cleanup_owner_proven);

    auto final_if_alias_with_multi_harmless_locals_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_final_if_alias_with_multi_harmless_locals", name("items")),
                call("forward_final_if_alias_with_multi_harmless_locals", name("items"))
            ),
            context,
            state
        );
    assert(
        final_if_alias_with_multi_harmless_locals_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(final_if_alias_with_multi_harmless_locals_forwarded_parameter_plan.source_owner_name == "items");
    assert(final_if_alias_with_multi_harmless_locals_forwarded_parameter_plan.handoff_owner_name == "items");
    assert(final_if_alias_with_multi_harmless_locals_forwarded_parameter_plan.descriptor_storage_name == "%items.addr");
    assert(final_if_alias_with_multi_harmless_locals_forwarded_parameter_plan.descriptor_storage_available);
    assert(final_if_alias_with_multi_harmless_locals_forwarded_parameter_plan.cleanup_owner_proven);

    auto final_switch_alias_with_multi_harmless_locals_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_final_switch_alias_with_multi_harmless_locals", name("items")),
                call("forward_final_switch_alias_with_multi_harmless_locals", name("items"))
            ),
            context,
            state
        );
    assert(
        final_switch_alias_with_multi_harmless_locals_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(final_switch_alias_with_multi_harmless_locals_forwarded_parameter_plan.source_owner_name == "items");
    assert(final_switch_alias_with_multi_harmless_locals_forwarded_parameter_plan.handoff_owner_name == "items");
    assert(
        final_switch_alias_with_multi_harmless_locals_forwarded_parameter_plan.descriptor_storage_name ==
        "%items.addr"
    );
    assert(final_switch_alias_with_multi_harmless_locals_forwarded_parameter_plan.descriptor_storage_available);
    assert(final_switch_alias_with_multi_harmless_locals_forwarded_parameter_plan.cleanup_owner_proven);

    auto assert_same_owner_forwarded_parameter_plan = [&](std::string const& function_name) {
        auto plan = orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(name("flag"), call(function_name, name("items")), call(function_name, name("items"))),
            context,
            state
        );
        assert(
            plan.kind ==
            orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
                single_cleanup_owner_handoff_planned
        );
        assert(plan.source_owner_name == "items");
        assert(plan.handoff_owner_name == "items");
        assert(plan.descriptor_storage_name == "%items.addr");
        assert(plan.descriptor_storage_available);
        assert(plan.cleanup_owner_proven);
    };

    assert_same_owner_forwarded_parameter_plan("forward_alias_with_owner_in_ternary_alternate");
    assert_same_owner_forwarded_parameter_plan(
        "forward_final_if_alias_with_owner_in_ternary_alternate"
    );
    assert_same_owner_forwarded_parameter_plan(
        "forward_final_switch_alias_with_owner_in_ternary_alternate"
    );
    assert_same_owner_forwarded_parameter_plan(
        "forward_final_if_switch_alias_with_owner_in_ternary_alternate"
    );
    assert_same_owner_forwarded_parameter_plan(
        "forward_final_switch_if_alias_with_owner_in_ternary_alternate"
    );
    for (auto shape_name : {"binary", "cast", "unary"}) {
        assert_same_owner_forwarded_parameter_plan(
            std::string {"forward_alias_with_owner_in_"} + shape_name + "_local"
        );
        assert_same_owner_forwarded_parameter_plan(
            std::string {"forward_final_if_alias_with_owner_in_"} + shape_name + "_local"
        );
        assert_same_owner_forwarded_parameter_plan(
            std::string {"forward_final_switch_alias_with_owner_in_"} + shape_name + "_local"
        );
    }

    auto final_if_forwarded_parameter_mismatch_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_final_if_mismatch", name("left"), name("right")),
                call("forward_final_if_mismatch", name("left"), name("right"))
            ),
            context,
            state
        );
    assert(
        final_if_forwarded_parameter_mismatch_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::ownership_join_blocked
    );
    assert(final_if_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names.size() == 4);
    assert(final_if_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names[0] == "left");
    assert(final_if_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names[1] == "right");
    assert(final_if_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names[2] == "left");
    assert(final_if_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names[3] == "right");
    assert(!final_if_forwarded_parameter_mismatch_plan.descriptor_storage_available);
    assert(!final_if_forwarded_parameter_mismatch_plan.cleanup_owner_proven);
    assert(!final_if_forwarded_parameter_mismatch_plan.lowering_enabled);

    auto final_switch_forwarded_parameter_mismatch_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_final_switch_mismatch", name("left"), name("right")),
                call("forward_final_switch_mismatch", name("left"), name("right"))
            ),
            context,
            state
        );
    assert(
        final_switch_forwarded_parameter_mismatch_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::ownership_join_blocked
    );
    assert(final_switch_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names.size() == 4);
    assert(final_switch_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names[0] == "left");
    assert(final_switch_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names[1] == "right");
    assert(final_switch_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names[2] == "left");
    assert(final_switch_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names[3] == "right");
    assert(!final_switch_forwarded_parameter_mismatch_plan.descriptor_storage_available);
    assert(!final_switch_forwarded_parameter_mismatch_plan.cleanup_owner_proven);
    assert(!final_switch_forwarded_parameter_mismatch_plan.lowering_enabled);

    auto final_if_switch_forwarded_parameter_mismatch_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_final_if_switch_mismatch", name("left"), name("right")),
                call("forward_final_if_switch_mismatch", name("left"), name("right"))
            ),
            context,
            state
        );
    assert(
        final_if_switch_forwarded_parameter_mismatch_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::ownership_join_blocked
    );
    assert(final_if_switch_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names.size() == 6);
    assert(final_if_switch_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names[0] == "left");
    assert(final_if_switch_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names[1] == "right");
    assert(final_if_switch_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names[2] == "left");
    assert(final_if_switch_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names[3] == "left");
    assert(final_if_switch_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names[4] == "right");
    assert(final_if_switch_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names[5] == "left");
    assert(!final_if_switch_forwarded_parameter_mismatch_plan.descriptor_storage_available);
    assert(!final_if_switch_forwarded_parameter_mismatch_plan.cleanup_owner_proven);
    assert(!final_if_switch_forwarded_parameter_mismatch_plan.lowering_enabled);

    auto final_switch_if_forwarded_parameter_mismatch_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_final_switch_if_mismatch", name("left"), name("right")),
                call("forward_final_switch_if_mismatch", name("left"), name("right"))
            ),
            context,
            state
        );
    assert(
        final_switch_if_forwarded_parameter_mismatch_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::ownership_join_blocked
    );
    assert(final_switch_if_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names.size() == 6);
    assert(final_switch_if_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names[0] == "left");
    assert(final_switch_if_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names[1] == "right");
    assert(final_switch_if_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names[2] == "left");
    assert(final_switch_if_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names[3] == "left");
    assert(final_switch_if_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names[4] == "right");
    assert(final_switch_if_forwarded_parameter_mismatch_plan.ownership_plan.branch_owner_names[5] == "left");
    assert(!final_switch_if_forwarded_parameter_mismatch_plan.descriptor_storage_available);
    assert(!final_switch_if_forwarded_parameter_mismatch_plan.cleanup_owner_proven);
    assert(!final_switch_if_forwarded_parameter_mismatch_plan.lowering_enabled);

    assert_same_owner_forwarded_parameter_plan("forward_final_if_alias_with_extra");
    assert_same_owner_forwarded_parameter_plan("forward_final_switch_alias_with_extra");

    auto final_if_alias_reassigned_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_final_if_alias_reassigned", name("items")),
                call("forward_final_if_alias_reassigned", name("items"))
            ),
            context,
            state
        );
    assert(
        final_if_alias_reassigned_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::unsupported_computed_shape
    );
    assert(
        final_if_alias_reassigned_forwarded_parameter_plan.ownership_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableOwnershipPlanKind::unsupported_computed_shape
    );
    assert(
        final_if_alias_reassigned_forwarded_parameter_plan.ownership_plan.unsupported_reason ==
        orison::lowering::ComputedDynamicArrayIterableUnsupportedReason::
            forwarded_owner_resolution_alias_reassigned
    );
    assert(final_if_alias_reassigned_forwarded_parameter_plan.ownership_plan.branch_owner_names.empty());
    assert(!final_if_alias_reassigned_forwarded_parameter_plan.descriptor_storage_available);
    assert(!final_if_alias_reassigned_forwarded_parameter_plan.cleanup_owner_proven);
    assert(!final_if_alias_reassigned_forwarded_parameter_plan.lowering_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_failure_summary_report(
            final_if_alias_reassigned_forwarded_parameter_plan.ownership_plan
        ) == "computed DynamicArray unsupported shape: cannot prove a single owner for DynamicArray<UInt32>; "
            "forwarded owner resolution alias reassigned"
    );

    auto final_switch_alias_reassigned_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_final_switch_alias_reassigned", name("items")),
                call("forward_final_switch_alias_reassigned", name("items"))
            ),
            context,
            state
        );
    assert(
        final_switch_alias_reassigned_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::unsupported_computed_shape
    );
    assert(
        final_switch_alias_reassigned_forwarded_parameter_plan.ownership_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableOwnershipPlanKind::unsupported_computed_shape
    );
    assert(final_switch_alias_reassigned_forwarded_parameter_plan.ownership_plan.branch_owner_names.empty());
    assert(!final_switch_alias_reassigned_forwarded_parameter_plan.descriptor_storage_available);
    assert(!final_switch_alias_reassigned_forwarded_parameter_plan.cleanup_owner_proven);
    assert(!final_switch_alias_reassigned_forwarded_parameter_plan.lowering_enabled);

    auto final_if_switch_alias_reassigned_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_final_if_switch_alias_reassigned", name("items")),
                call("forward_final_if_switch_alias_reassigned", name("items"))
            ),
            context,
            state
        );
    assert(
        final_if_switch_alias_reassigned_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::unsupported_computed_shape
    );
    assert(
        final_if_switch_alias_reassigned_forwarded_parameter_plan.ownership_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableOwnershipPlanKind::unsupported_computed_shape
    );
    assert(final_if_switch_alias_reassigned_forwarded_parameter_plan.ownership_plan.branch_owner_names.empty());
    assert(!final_if_switch_alias_reassigned_forwarded_parameter_plan.descriptor_storage_available);
    assert(!final_if_switch_alias_reassigned_forwarded_parameter_plan.cleanup_owner_proven);
    assert(!final_if_switch_alias_reassigned_forwarded_parameter_plan.lowering_enabled);

    auto final_switch_if_alias_reassigned_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_final_switch_if_alias_reassigned", name("items")),
                call("forward_final_switch_if_alias_reassigned", name("items"))
            ),
            context,
            state
        );
    assert(
        final_switch_if_alias_reassigned_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::unsupported_computed_shape
    );
    assert(
        final_switch_if_alias_reassigned_forwarded_parameter_plan.ownership_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableOwnershipPlanKind::unsupported_computed_shape
    );
    assert(final_switch_if_alias_reassigned_forwarded_parameter_plan.ownership_plan.branch_owner_names.empty());
    assert(!final_switch_if_alias_reassigned_forwarded_parameter_plan.descriptor_storage_available);
    assert(!final_switch_if_alias_reassigned_forwarded_parameter_plan.cleanup_owner_proven);
    assert(!final_switch_if_alias_reassigned_forwarded_parameter_plan.lowering_enabled);

    assert_same_owner_forwarded_parameter_plan("forward_alias_with_extra");

    auto local_alias_reassigned_forwarded_parameter_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                call("forward_alias_reassigned", name("items")),
                call("forward_alias_reassigned", name("items"))
            ),
            context,
            state
        );
    assert(
        local_alias_reassigned_forwarded_parameter_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::unsupported_computed_shape
    );
    assert(
        local_alias_reassigned_forwarded_parameter_plan.ownership_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableOwnershipPlanKind::unsupported_computed_shape
    );
    assert(
        local_alias_reassigned_forwarded_parameter_plan.ownership_plan.unsupported_reason ==
        orison::lowering::ComputedDynamicArrayIterableUnsupportedReason::
            forwarded_owner_resolution_alias_reassigned
    );
    assert(local_alias_reassigned_forwarded_parameter_plan.ownership_plan.branch_owner_names.empty());
    assert(!local_alias_reassigned_forwarded_parameter_plan.descriptor_storage_available);
    assert(!local_alias_reassigned_forwarded_parameter_plan.cleanup_owner_proven);
    assert(!local_alias_reassigned_forwarded_parameter_plan.lowering_enabled);

    auto aggregate_field_dynamic_array_plan =
        orison::lowering::plan_dynamic_array_iterable_descriptor(member(name("returned"), "values"), context, state);
    assert(
        aggregate_field_dynamic_array_plan.kind ==
        orison::lowering::DynamicArrayIterableDescriptorPlanKind::named_descriptor_owner
    );
    assert(aggregate_field_dynamic_array_plan.source_type_name == "DynamicArray<UInt32>");
    assert(aggregate_field_dynamic_array_plan.element_source_type_name == "UInt32");
    assert(aggregate_field_dynamic_array_plan.owner_name == "returned.values");
    assert(aggregate_field_dynamic_array_plan.descriptor_storage == "%returned.values.addr0");
    assert(aggregate_field_dynamic_array_plan.can_lower_now);
    assert(aggregate_field_dynamic_array_plan.cleanup_owner_proven);
    auto aggregate_field_computed_handoff_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(name("returned"), "values"),
                member(name("returned"), "values")
            ),
            context,
            state
        );
    assert(
        aggregate_field_computed_handoff_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(aggregate_field_computed_handoff_plan.source_owner_name == "returned.values");
    assert(aggregate_field_computed_handoff_plan.handoff_owner_name == "returned.values");
    assert(aggregate_field_computed_handoff_plan.descriptor_storage_name == "%returned.values.addr0");
    assert(aggregate_field_computed_handoff_plan.descriptor_storage_available);
    assert(aggregate_field_computed_handoff_plan.cleanup_owner_proven);

    auto forwarded_aggregate_field_computed_handoff_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(call("forward_payload_box", name("returned")), "values"),
                member(call("forward_payload_box", name("returned")), "values")
            ),
            context,
            state
        );
    assert(
        forwarded_aggregate_field_computed_handoff_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(forwarded_aggregate_field_computed_handoff_plan.source_owner_name == "returned.values");
    assert(forwarded_aggregate_field_computed_handoff_plan.handoff_owner_name == "returned.values");
    assert(forwarded_aggregate_field_computed_handoff_plan.descriptor_storage_name == "%returned.values.addr0");
    assert(forwarded_aggregate_field_computed_handoff_plan.descriptor_storage_available);
    assert(forwarded_aggregate_field_computed_handoff_plan.cleanup_owner_proven);

    auto forwarded_aggregate_field_harmless_local_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(call("forward_payload_box_with_harmless_local", name("returned")), "values"),
                member(call("forward_payload_box_with_harmless_local", name("returned")), "values")
            ),
            context,
            state
        );
    assert(
        forwarded_aggregate_field_harmless_local_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(forwarded_aggregate_field_harmless_local_plan.source_owner_name == "returned.values");
    assert(forwarded_aggregate_field_harmless_local_plan.handoff_owner_name == "returned.values");
    assert(forwarded_aggregate_field_harmless_local_plan.descriptor_storage_name == "%returned.values.addr0");
    assert(forwarded_aggregate_field_harmless_local_plan.descriptor_storage_available);
    assert(forwarded_aggregate_field_harmless_local_plan.cleanup_owner_proven);

    auto forwarded_aggregate_field_mismatch_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(call("forward_payload_box", name("returned")), "values"),
                member(call("forward_payload_box", name("other_returned")), "values")
            ),
            context,
            state
        );
    assert(
        forwarded_aggregate_field_mismatch_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::ownership_join_blocked
    );
    assert(forwarded_aggregate_field_mismatch_plan.ownership_plan.branch_owner_names.size() == 2);
    assert(forwarded_aggregate_field_mismatch_plan.ownership_plan.branch_owner_names[0] == "returned.values");
    assert(forwarded_aggregate_field_mismatch_plan.ownership_plan.branch_owner_names[1] == "other_returned.values");
    assert(!forwarded_aggregate_field_mismatch_plan.descriptor_storage_available);
    assert(!forwarded_aggregate_field_mismatch_plan.cleanup_owner_proven);
    assert(!forwarded_aggregate_field_mismatch_plan.lowering_enabled);

    auto forwarded_aggregate_field_extra_statement_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(call("forward_payload_box_extra", name("returned")), "values"),
                member(call("forward_payload_box_extra", name("returned")), "values")
            ),
            context,
            state
        );
    assert(
        forwarded_aggregate_field_extra_statement_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(forwarded_aggregate_field_extra_statement_plan.source_owner_name == "returned.values");
    assert(forwarded_aggregate_field_extra_statement_plan.handoff_owner_name == "returned.values");
    assert(forwarded_aggregate_field_extra_statement_plan.descriptor_storage_name == "%returned.values.addr0");
    assert(forwarded_aggregate_field_extra_statement_plan.descriptor_storage_available);
    assert(forwarded_aggregate_field_extra_statement_plan.cleanup_owner_proven);

    auto forwarded_aggregate_field_helper_mismatch_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(call("forward_payload_box_mismatch", name("returned"), name("other_returned")), "values"),
                member(call("forward_payload_box_mismatch", name("returned"), name("other_returned")), "values")
            ),
            context,
            state
        );
    assert(
        forwarded_aggregate_field_helper_mismatch_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::ownership_join_blocked
    );
    assert(forwarded_aggregate_field_helper_mismatch_plan.ownership_plan.branch_owner_names.size() == 4);
    assert(forwarded_aggregate_field_helper_mismatch_plan.ownership_plan.branch_owner_names[0] == "returned.values");
    assert(
        forwarded_aggregate_field_helper_mismatch_plan.ownership_plan.branch_owner_names[1] ==
        "other_returned.values"
    );
    assert(forwarded_aggregate_field_helper_mismatch_plan.ownership_plan.branch_owner_names[2] == "returned.values");
    assert(
        forwarded_aggregate_field_helper_mismatch_plan.ownership_plan.branch_owner_names[3] ==
        "other_returned.values"
    );
    assert(!forwarded_aggregate_field_helper_mismatch_plan.descriptor_storage_available);
    assert(!forwarded_aggregate_field_helper_mismatch_plan.cleanup_owner_proven);
    assert(!forwarded_aggregate_field_helper_mismatch_plan.lowering_enabled);

    auto nested_aggregate_field_dynamic_array_plan =
        orison::lowering::plan_dynamic_array_iterable_descriptor(
            member(member(name("returned_outer"), "inner"), "values"),
            context,
            state
        );
    assert(
        nested_aggregate_field_dynamic_array_plan.kind ==
        orison::lowering::DynamicArrayIterableDescriptorPlanKind::named_descriptor_owner
    );
    assert(nested_aggregate_field_dynamic_array_plan.source_type_name == "DynamicArray<UInt32>");
    assert(nested_aggregate_field_dynamic_array_plan.element_source_type_name == "UInt32");
    assert(nested_aggregate_field_dynamic_array_plan.owner_name == "returned_outer.inner.values");
    assert(nested_aggregate_field_dynamic_array_plan.descriptor_storage == "%returned_outer.inner.values.addr0");
    assert(nested_aggregate_field_dynamic_array_plan.can_lower_now);
    assert(nested_aggregate_field_dynamic_array_plan.cleanup_owner_proven);
    auto nested_aggregate_field_computed_handoff_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(member(name("returned_outer"), "inner"), "values"),
                member(member(name("returned_outer"), "inner"), "values")
            ),
            context,
            state
        );
    assert(
        nested_aggregate_field_computed_handoff_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(nested_aggregate_field_computed_handoff_plan.source_owner_name == "returned_outer.inner.values");
    assert(nested_aggregate_field_computed_handoff_plan.handoff_owner_name == "returned_outer.inner.values");
    assert(nested_aggregate_field_computed_handoff_plan.descriptor_storage_name ==
        "%returned_outer.inner.values.addr0");
    assert(nested_aggregate_field_computed_handoff_plan.descriptor_storage_available);
    assert(nested_aggregate_field_computed_handoff_plan.cleanup_owner_proven);

    auto forwarded_nested_aggregate_field_computed_handoff_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(member(call("forward_outer_payload_box", name("returned_outer")), "inner"), "values"),
                member(member(call("forward_outer_payload_box", name("returned_outer")), "inner"), "values")
            ),
            context,
            state
        );
    assert(
        forwarded_nested_aggregate_field_computed_handoff_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(forwarded_nested_aggregate_field_computed_handoff_plan.source_owner_name ==
        "returned_outer.inner.values");
    assert(forwarded_nested_aggregate_field_computed_handoff_plan.handoff_owner_name ==
        "returned_outer.inner.values");
    assert(forwarded_nested_aggregate_field_computed_handoff_plan.descriptor_storage_name ==
        "%returned_outer.inner.values.addr0");
    assert(forwarded_nested_aggregate_field_computed_handoff_plan.descriptor_storage_available);
    assert(forwarded_nested_aggregate_field_computed_handoff_plan.cleanup_owner_proven);

    auto forwarded_nested_aggregate_field_harmless_local_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(
                    member(call("forward_outer_payload_box_with_harmless_local", name("returned_outer")), "inner"),
                    "values"
                ),
                member(
                    member(call("forward_outer_payload_box_with_harmless_local", name("returned_outer")), "inner"),
                    "values"
                )
            ),
            context,
            state
        );
    assert(
        forwarded_nested_aggregate_field_harmless_local_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(forwarded_nested_aggregate_field_harmless_local_plan.source_owner_name ==
        "returned_outer.inner.values");
    assert(forwarded_nested_aggregate_field_harmless_local_plan.handoff_owner_name ==
        "returned_outer.inner.values");
    assert(forwarded_nested_aggregate_field_harmless_local_plan.descriptor_storage_name ==
        "%returned_outer.inner.values.addr0");
    assert(forwarded_nested_aggregate_field_harmless_local_plan.descriptor_storage_available);
    assert(forwarded_nested_aggregate_field_harmless_local_plan.cleanup_owner_proven);

    auto forwarded_nested_aggregate_field_mismatch_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(member(call("forward_outer_payload_box", name("returned_outer")), "inner"), "values"),
                member(member(call("forward_outer_payload_box", name("other_returned_outer")), "inner"), "values")
            ),
            context,
            state
        );
    assert(
        forwarded_nested_aggregate_field_mismatch_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::ownership_join_blocked
    );
    assert(forwarded_nested_aggregate_field_mismatch_plan.ownership_plan.branch_owner_names.size() == 2);
    assert(forwarded_nested_aggregate_field_mismatch_plan.ownership_plan.branch_owner_names[0] ==
        "returned_outer.inner.values");
    assert(forwarded_nested_aggregate_field_mismatch_plan.ownership_plan.branch_owner_names[1] ==
        "other_returned_outer.inner.values");
    assert(!forwarded_nested_aggregate_field_mismatch_plan.descriptor_storage_available);
    assert(!forwarded_nested_aggregate_field_mismatch_plan.cleanup_owner_proven);
    assert(!forwarded_nested_aggregate_field_mismatch_plan.lowering_enabled);

    auto forwarded_nested_aggregate_field_extra_statement_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(member(call("forward_outer_payload_box_extra", name("returned_outer")), "inner"), "values"),
                member(member(call("forward_outer_payload_box_extra", name("returned_outer")), "inner"), "values")
            ),
            context,
            state
        );
    assert(
        forwarded_nested_aggregate_field_extra_statement_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(forwarded_nested_aggregate_field_extra_statement_plan.source_owner_name ==
        "returned_outer.inner.values");
    assert(forwarded_nested_aggregate_field_extra_statement_plan.handoff_owner_name ==
        "returned_outer.inner.values");
    assert(forwarded_nested_aggregate_field_extra_statement_plan.descriptor_storage_name ==
        "%returned_outer.inner.values.addr0");
    assert(forwarded_nested_aggregate_field_extra_statement_plan.descriptor_storage_available);
    assert(forwarded_nested_aggregate_field_extra_statement_plan.cleanup_owner_proven);

    auto forwarded_nested_aggregate_field_helper_mismatch_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(
                    member(
                        call("forward_outer_payload_box_mismatch", name("returned_outer"), name("other_returned_outer")),
                        "inner"
                    ),
                    "values"
                ),
                member(
                    member(
                        call("forward_outer_payload_box_mismatch", name("returned_outer"), name("other_returned_outer")),
                        "inner"
                    ),
                    "values"
                )
            ),
            context,
            state
        );
    assert(
        forwarded_nested_aggregate_field_helper_mismatch_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::ownership_join_blocked
    );
    assert(forwarded_nested_aggregate_field_helper_mismatch_plan.ownership_plan.branch_owner_names.size() == 4);
    assert(forwarded_nested_aggregate_field_helper_mismatch_plan.ownership_plan.branch_owner_names[0] ==
        "returned_outer.inner.values");
    assert(forwarded_nested_aggregate_field_helper_mismatch_plan.ownership_plan.branch_owner_names[1] ==
        "other_returned_outer.inner.values");
    assert(forwarded_nested_aggregate_field_helper_mismatch_plan.ownership_plan.branch_owner_names[2] ==
        "returned_outer.inner.values");
    assert(forwarded_nested_aggregate_field_helper_mismatch_plan.ownership_plan.branch_owner_names[3] ==
        "other_returned_outer.inner.values");
    assert(!forwarded_nested_aggregate_field_helper_mismatch_plan.descriptor_storage_available);
    assert(!forwarded_nested_aggregate_field_helper_mismatch_plan.cleanup_owner_proven);
    assert(!forwarded_nested_aggregate_field_helper_mismatch_plan.lowering_enabled);

    auto forwarded_static_indexed_aggregate_field_computed_handoff_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(index(member(call("forward_holder", name("holder")), "buckets")), "items"),
                member(
                    index(
                        member(call("forward_holder", name("holder")), "buckets"),
                        cast(integer_literal("0"), "UInt64")
                    ),
                    "items"
                )
            ),
            context,
            state
        );
    assert(
        forwarded_static_indexed_aggregate_field_computed_handoff_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(forwarded_static_indexed_aggregate_field_computed_handoff_plan.source_owner_name ==
        "holder.buckets.element0.items");
    assert(forwarded_static_indexed_aggregate_field_computed_handoff_plan.handoff_owner_name ==
        "holder.buckets.element0.items");
    assert(forwarded_static_indexed_aggregate_field_computed_handoff_plan.descriptor_storage_name ==
        "%holder.buckets.element0.items.addr0");
    assert(forwarded_static_indexed_aggregate_field_computed_handoff_plan.descriptor_storage_available);
    assert(forwarded_static_indexed_aggregate_field_computed_handoff_plan.cleanup_owner_proven);

    auto forwarded_static_indexed_aggregate_field_harmless_local_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(index(member(call("forward_holder_with_harmless_local", name("holder")), "buckets")), "items"),
                member(
                    index(
                        member(call("forward_holder_with_harmless_local", name("holder")), "buckets"),
                        cast(integer_literal("0"), "UInt64")
                    ),
                    "items"
                )
            ),
            context,
            state
        );
    assert(
        forwarded_static_indexed_aggregate_field_harmless_local_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(forwarded_static_indexed_aggregate_field_harmless_local_plan.source_owner_name ==
        "holder.buckets.element0.items");
    assert(forwarded_static_indexed_aggregate_field_harmless_local_plan.handoff_owner_name ==
        "holder.buckets.element0.items");
    assert(forwarded_static_indexed_aggregate_field_harmless_local_plan.descriptor_storage_name ==
        "%holder.buckets.element0.items.addr0");
    assert(forwarded_static_indexed_aggregate_field_harmless_local_plan.descriptor_storage_available);
    assert(forwarded_static_indexed_aggregate_field_harmless_local_plan.cleanup_owner_proven);

    auto forwarded_static_indexed_aggregate_field_mismatch_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(index(member(call("forward_holder", name("holder")), "buckets")), "items"),
                member(index(member(call("forward_holder", name("other_holder")), "buckets")), "items")
            ),
            context,
            state
        );
    assert(
        forwarded_static_indexed_aggregate_field_mismatch_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::ownership_join_blocked
    );
    assert(forwarded_static_indexed_aggregate_field_mismatch_plan.ownership_plan.branch_owner_names.size() == 2);
    assert(forwarded_static_indexed_aggregate_field_mismatch_plan.ownership_plan.branch_owner_names[0] ==
        "holder.buckets.element0.items");
    assert(forwarded_static_indexed_aggregate_field_mismatch_plan.ownership_plan.branch_owner_names[1] ==
        "other_holder.buckets.element0.items");
    assert(!forwarded_static_indexed_aggregate_field_mismatch_plan.descriptor_storage_available);
    assert(!forwarded_static_indexed_aggregate_field_mismatch_plan.cleanup_owner_proven);
    assert(!forwarded_static_indexed_aggregate_field_mismatch_plan.lowering_enabled);

    auto forwarded_static_indexed_aggregate_field_dynamic_index_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                ),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                )
            ),
            context,
            state
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::cleanup_owner_unproven
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_plan.ownership_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableOwnershipPlanKind::ternary_single_owner_unproven
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_plan.ownership_plan.unsupported_reason ==
        orison::lowering::ComputedDynamicArrayIterableUnsupportedReason::runtime_aggregate_index
    );
    auto forwarded_static_indexed_aggregate_field_dynamic_index_leaf_descriptor =
        orison::lowering::plan_dynamic_array_iterable_descriptor(
            member(
                index(member(name("holder"), "buckets"), name("dynamic_index")),
                "items"
            ),
            context,
            state
        );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_leaf_descriptor.cleanup_owner_proof_status ==
        orison::lowering::DynamicArrayIterableCleanupOwnerProofStatus::audit_runtime_aggregate_descriptor
    );
    assert(!forwarded_static_indexed_aggregate_field_dynamic_index_leaf_descriptor.can_lower_now);
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_plan.ownership_plan.branch_owner_names.size() == 2
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_plan.ownership_plan.branch_owner_names[0] ==
        "holder.buckets[dynamic_index].items"
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_plan.ownership_plan.branch_owner_names[1] ==
        "holder.buckets[dynamic_index].items"
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_plan.ownership_plan
            .branch_descriptor_storage_names.size() == 2
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_plan.ownership_plan
            .branch_descriptor_storage_names[0] == "%holder.buckets.dynamic_index..items.addr"
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_plan.ownership_plan
            .branch_descriptor_storage_names[1] == "%holder.buckets.dynamic_index..items.addr"
    );
    assert(forwarded_static_indexed_aggregate_field_dynamic_index_plan.ownership_plan.ownership_join_matches);
    assert(!forwarded_static_indexed_aggregate_field_dynamic_index_plan.ownership_plan.cleanup_owner_proven);
    assert(forwarded_static_indexed_aggregate_field_dynamic_index_plan.source_owner_name ==
        "holder.buckets[dynamic_index].items");
    assert(forwarded_static_indexed_aggregate_field_dynamic_index_plan.handoff_owner_name ==
        "holder.buckets[dynamic_index].items");
    assert(forwarded_static_indexed_aggregate_field_dynamic_index_plan.descriptor_storage_name ==
        "%holder.buckets.dynamic_index..items.addr");
    assert(forwarded_static_indexed_aggregate_field_dynamic_index_plan.descriptor_storage_available);
    assert(forwarded_static_indexed_aggregate_field_dynamic_index_plan.runtime_aggregate_cleanup_proof_detected);
    assert(forwarded_static_indexed_aggregate_field_dynamic_index_plan.runtime_aggregate_single_owner_proven);
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_plan
            .runtime_aggregate_descriptor_storage_consistent
    );
    assert(!forwarded_static_indexed_aggregate_field_dynamic_index_plan.cleanup_owner_proven);
    assert(!forwarded_static_indexed_aggregate_field_dynamic_index_plan.lowering_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_failure_summary_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_plan.ownership_plan
        ) == "computed DynamicArray cleanup owner unproven: expected proven cleanup owner; branches resolve to "
            "holder.buckets[dynamic_index].items holder.buckets[dynamic_index].items for DynamicArray<UInt32>; "
            "branch cleanup proofs holder.buckets[dynamic_index].items "
            "[cleanup owner audit-only runtime aggregate descriptor] holder.buckets[dynamic_index].items "
            "[cleanup owner audit-only runtime aggregate descriptor]"
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_ownership_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_plan.ownership_plan
        ).find("unsupported reason runtime aggregate index") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_descriptor_handoff_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_plan
        ).find("%holder.buckets.dynamic_index..items.addr") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_descriptor_handoff_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_plan
        ).find("cleanup owner blocked") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_descriptor_handoff_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_plan
        ).find("runtime aggregate audit proof detected") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_descriptor_handoff_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_plan
        ).find("runtime aggregate single owner proven") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_descriptor_handoff_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_plan
        ).find("runtime aggregate descriptor storage consistent") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_descriptor_handoff_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_plan
        ).find("runtime aggregate cleanup proof blocked") != std::string::npos
    );
    auto forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate =
        orison::lowering::plan_computed_dynamic_array_iterable_cleanup_authorization_gate(
            ternary(
                name("flag"),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                ),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                )
            ),
            context,
            state
        );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate.kind ==
        orison::lowering::ComputedDynamicArrayIterableCleanupAuthorizationGateKind::
            cleanup_authorization_blocked
    );
    assert(forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate.handoff_inputs_ready);
    assert(
        !forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate
            .cleanup_authorization_contract_ready
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate
            .cleanup_authorization_proof_inputs.size() == 3
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate
            .cleanup_authorization_proof_inputs[0] == "runtime aggregate audit proof"
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate
            .cleanup_authorization_proof_inputs[1] == "runtime aggregate single owner"
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate
            .cleanup_authorization_proof_inputs[2] == "runtime aggregate descriptor storage consistency"
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate
            .cleanup_authorization_missing_requirements.size() == 1
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate
            .cleanup_authorization_missing_requirements[0] ==
        "runtime aggregate production cleanup authorization"
    );
    assert(!forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate.cleanup_owner_proven);
    assert(
        !forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate
            .production_cleanup_authorization_ready
    );
    assert(!forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate.production_cleanup_authorized);
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_authorization_gate_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate
        ).find("cleanup authorization blocked") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_authorization_gate_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate
        ).find("handoff inputs ready") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_authorization_gate_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate
        ).find("production cleanup authorization blocked") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_authorization_gate_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate
        ).find("authorization contract blocked") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_authorization_gate_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate
        ).find("authorization proof input: runtime aggregate audit proof") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_authorization_gate_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate
        ).find("authorization proof input: runtime aggregate single owner") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_authorization_gate_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate
        ).find("authorization proof input: runtime aggregate descriptor storage consistency") !=
        std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_authorization_gate_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate
        ).find("authorization missing: runtime aggregate production cleanup authorization") !=
        std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_authorization_gate_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorization_gate
        ).find("runtime aggregate cleanup authorization blocked") != std::string::npos
    );
    auto forwarded_static_indexed_aggregate_field_dynamic_index_auto_authorized_state = state;
    assert(
        orison::lowering::authorize_runtime_index_aggregate_computed_dynamic_array_cleanup(
            ternary(
                name("flag"),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                ),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                )
            ),
            context,
            forwarded_static_indexed_aggregate_field_dynamic_index_auto_authorized_state
        )
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_auto_authorized_state
            .computed_dynamic_array_production_cleanup_authorized_owners.contains(
                "holder.buckets[dynamic_index].items"
            )
    );
    auto forwarded_static_indexed_aggregate_field_dynamic_index_auto_authorized_gate =
        orison::lowering::plan_computed_dynamic_array_iterable_cleanup_authorization_gate(
            ternary(
                name("flag"),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                ),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                )
            ),
            context,
            forwarded_static_indexed_aggregate_field_dynamic_index_auto_authorized_state
        );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_auto_authorized_gate.kind ==
        orison::lowering::ComputedDynamicArrayIterableCleanupAuthorizationGateKind::
            cleanup_authorized
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_auto_authorized_gate
            .production_cleanup_authorization_ready
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_auto_authorized_gate
            .cleanup_authorization_contract_ready
    );
    auto forwarded_static_indexed_aggregate_field_dynamic_index_authorized_state = state;
    forwarded_static_indexed_aggregate_field_dynamic_index_authorized_state
        .computed_dynamic_array_production_cleanup_authorized_owners.insert(
            "holder.buckets[dynamic_index].items"
        );
    auto forwarded_static_indexed_aggregate_field_dynamic_index_authorized_gate =
        orison::lowering::plan_computed_dynamic_array_iterable_cleanup_authorization_gate(
            ternary(
                name("flag"),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                ),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                )
            ),
            context,
            forwarded_static_indexed_aggregate_field_dynamic_index_authorized_state
        );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_authorized_gate.kind ==
        orison::lowering::ComputedDynamicArrayIterableCleanupAuthorizationGateKind::
            cleanup_authorized
    );
    assert(forwarded_static_indexed_aggregate_field_dynamic_index_authorized_gate.handoff_inputs_ready);
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_authorized_gate
            .production_cleanup_authorization_ready
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_authorized_gate
            .cleanup_authorization_contract_ready
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_authorized_gate
            .cleanup_authorization_missing_requirements.empty()
    );
    assert(forwarded_static_indexed_aggregate_field_dynamic_index_authorized_gate.production_cleanup_authorized);
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_authorization_gate_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorized_gate
        ).find("cleanup authorized") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_authorization_gate_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorized_gate
        ).find("production cleanup authorization ready") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_authorization_gate_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorized_gate
        ).find("authorization contract ready") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_authorization_gate_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorized_gate
        ).find("authorization proof input: internal runtime aggregate production cleanup authorization") !=
        std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_authorization_gate_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorized_gate
        ).find("authorization missing: runtime aggregate production cleanup authorization") ==
        std::string::npos
    );
    auto forwarded_static_indexed_aggregate_field_dynamic_index_cleanup_sequence =
        orison::lowering::plan_computed_dynamic_array_iterable_cleanup_sequence(
            ternary(
                name("flag"),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                ),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                )
            ),
            context,
            state
        );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_cleanup_sequence.kind ==
        orison::lowering::ComputedDynamicArrayIterableCleanupSequencePlanKind::cleanup_authorization_blocked
    );
    assert(forwarded_static_indexed_aggregate_field_dynamic_index_cleanup_sequence.handoff_inputs_ready);
    assert(
        !forwarded_static_indexed_aggregate_field_dynamic_index_cleanup_sequence
            .cleanup_authorization_contract_ready
    );
    assert(
        !forwarded_static_indexed_aggregate_field_dynamic_index_cleanup_sequence
            .production_cleanup_authorization_ready
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_cleanup_sequence
            .cleanup_authorization_proof_inputs.size() == 3
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_cleanup_sequence
            .cleanup_authorization_missing_requirements.size() == 1
    );
    assert(!forwarded_static_indexed_aggregate_field_dynamic_index_cleanup_sequence.cleanup_authorized);
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_sequence_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_cleanup_sequence
        ).find("cleanup authorization blocked") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_sequence_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_cleanup_sequence
        ).find("handoff inputs ready") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_sequence_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_cleanup_sequence
        ).find("production cleanup authorization blocked") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_sequence_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_cleanup_sequence
        ).find("authorization proof input: runtime aggregate audit proof") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_sequence_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_cleanup_sequence
        ).find("authorization missing: runtime aggregate production cleanup authorization") !=
        std::string::npos
    );
    auto forwarded_static_indexed_aggregate_field_dynamic_index_authorized_cleanup_sequence =
        orison::lowering::plan_computed_dynamic_array_iterable_cleanup_sequence(
            ternary(
                name("flag"),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                ),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                )
            ),
            context,
            forwarded_static_indexed_aggregate_field_dynamic_index_authorized_state
        );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_authorized_cleanup_sequence.kind ==
        orison::lowering::ComputedDynamicArrayIterableCleanupSequencePlanKind::loop_cleanup_sequence_planned
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_authorized_cleanup_sequence
            .production_cleanup_authorization_ready
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_authorized_cleanup_sequence
            .cleanup_authorization_contract_ready
    );
    assert(forwarded_static_indexed_aggregate_field_dynamic_index_authorized_cleanup_sequence.cleanup_authorized);
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_authorized_cleanup_sequence
            .loop_body_has_cleanup_responsibility
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_authorized_cleanup_sequence
            .function_cleanup_resumes_after_loop
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_sequence_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorized_cleanup_sequence
        ).find("loop cleanup sequence planned") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_sequence_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorized_cleanup_sequence
        ).find("production cleanup authorization ready") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_sequence_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorized_cleanup_sequence
        ).find("authorization contract ready") != std::string::npos
    );
    auto forwarded_static_indexed_aggregate_field_dynamic_index_descriptor_render =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_render(
            ternary(
                name("flag"),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                ),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                )
            ),
            context,
            state
        );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_descriptor_render.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorRenderPlanKind::cleanup_authorization_blocked
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_descriptor_render_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_descriptor_render
        ).find("cleanup authorization blocked") != std::string::npos
    );
    auto forwarded_static_indexed_aggregate_field_dynamic_index_loop_control =
        orison::lowering::plan_computed_dynamic_array_iterable_loop_control_render(
            ternary(
                name("flag"),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                ),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                )
            ),
            context,
            state
        );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_loop_control.kind ==
        orison::lowering::ComputedDynamicArrayIterableLoopControlRenderPlanKind::cleanup_authorization_blocked
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_loop_control_render_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_loop_control
        ).find("cleanup authorization blocked") != std::string::npos
    );
    auto forwarded_static_indexed_aggregate_field_dynamic_index_element_address =
        orison::lowering::plan_computed_dynamic_array_iterable_element_address_render(
            ternary(
                name("flag"),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                ),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                )
            ),
            context,
            state
        );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_element_address.kind ==
        orison::lowering::ComputedDynamicArrayIterableElementAddressRenderPlanKind::cleanup_authorization_blocked
    );
    auto forwarded_static_indexed_aggregate_field_dynamic_index_element_load =
        orison::lowering::plan_computed_dynamic_array_iterable_element_load_render(
            ternary(
                name("flag"),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                ),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                )
            ),
            context,
            state
        );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_element_load.kind ==
        orison::lowering::ComputedDynamicArrayIterableElementLoadRenderPlanKind::cleanup_authorization_blocked
    );
    auto forwarded_static_indexed_aggregate_field_dynamic_index_loop_continue =
        orison::lowering::plan_computed_dynamic_array_iterable_loop_continue_render(
            ternary(
                name("flag"),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                ),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                )
            ),
            context,
            state
        );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_loop_continue.kind ==
        orison::lowering::ComputedDynamicArrayIterableLoopContinueRenderPlanKind::cleanup_authorization_blocked
    );
    auto forwarded_static_indexed_aggregate_field_dynamic_index_loop_render =
        orison::lowering::plan_computed_dynamic_array_iterable_loop_render_sequence(
            ternary(
                name("flag"),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                ),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                )
            ),
            context,
            state
        );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_loop_render.kind ==
        orison::lowering::ComputedDynamicArrayIterableLoopRenderSequencePlanKind::cleanup_authorization_blocked
    );
    auto forwarded_static_indexed_aggregate_field_dynamic_index_loop_exit =
        orison::lowering::plan_computed_dynamic_array_iterable_loop_exit_cleanup(
            ternary(
                name("flag"),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                ),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                )
            ),
            context,
            state
        );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_loop_exit.kind ==
        orison::lowering::ComputedDynamicArrayIterableLoopExitCleanupPlanKind::cleanup_authorization_blocked
    );
    auto forwarded_static_indexed_aggregate_field_dynamic_index_production_gate =
        orison::lowering::plan_computed_dynamic_array_iterable_production_emission_gate(
            ternary(
                name("flag"),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                ),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                )
            ),
            context,
            state
        );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_production_gate.kind ==
        orison::lowering::ComputedDynamicArrayIterableProductionEmissionGatePlanKind::
            cleanup_authorization_blocked
    );
    assert(
        !forwarded_static_indexed_aggregate_field_dynamic_index_production_gate
            .cleanup_authorization_contract_ready
    );
    assert(
        !forwarded_static_indexed_aggregate_field_dynamic_index_production_gate
            .production_cleanup_authorization_ready
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_production_gate
            .cleanup_authorization_proof_inputs.size() == 3
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_production_gate
            .cleanup_authorization_missing_requirements.size() == 1
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_production_emission_gate_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_production_gate
        ).find("authorization missing: runtime aggregate production cleanup authorization") !=
        std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_production_emission_gate_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_production_gate
        ).find("production cleanup authorization blocked") != std::string::npos
    );
    auto forwarded_static_indexed_aggregate_field_dynamic_index_authorized_production_gate =
        orison::lowering::plan_computed_dynamic_array_iterable_production_emission_gate(
            ternary(
                name("flag"),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                ),
                member(
                    index(member(call("forward_holder", name("holder")), "buckets"), name("dynamic_index")),
                    "items"
                )
            ),
            context,
            forwarded_static_indexed_aggregate_field_dynamic_index_authorized_state
        );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_authorized_production_gate.kind ==
        orison::lowering::ComputedDynamicArrayIterableProductionEmissionGatePlanKind::
            production_emission_gate_planned
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_authorized_production_gate
            .production_cleanup_authorization_ready
    );
    assert(
        forwarded_static_indexed_aggregate_field_dynamic_index_authorized_production_gate
            .cleanup_authorization_contract_ready
    );
    assert(!forwarded_static_indexed_aggregate_field_dynamic_index_authorized_production_gate
        .production_emission_enabled);
    assert(forwarded_static_indexed_aggregate_field_dynamic_index_authorized_production_gate
        .production_emission_mutation_allowed);
    assert(forwarded_static_indexed_aggregate_field_dynamic_index_authorized_production_gate
        .production_sequence_render_planned);
    assert(
        orison::lowering::computed_dynamic_array_iterable_production_emission_gate_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorized_production_gate
        ).find("production emission gate planned") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_production_emission_gate_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorized_production_gate
        ).find("production cleanup authorization ready") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_production_emission_gate_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorized_production_gate
        ).find("authorization contract ready") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_production_emission_gate_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorized_production_gate
        ).find("authorization missing: runtime aggregate production cleanup authorization") ==
        std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_production_emission_gate_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorized_production_gate
        ).find("runtime aggregate cleanup proof blocked") == std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_production_emission_gate_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorized_production_gate
        ).find("production emission mutation allowed") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_production_emission_gate_plan_report(
            forwarded_static_indexed_aggregate_field_dynamic_index_authorized_production_gate
        ).find("production emission disabled") != std::string::npos
    );

    auto forwarded_static_indexed_aggregate_field_extra_statement_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(index(member(call("forward_holder_extra", name("holder")), "buckets")), "items"),
                member(index(member(call("forward_holder_extra", name("holder")), "buckets")), "items")
            ),
            context,
            state
        );
    assert(
        forwarded_static_indexed_aggregate_field_extra_statement_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(forwarded_static_indexed_aggregate_field_extra_statement_plan.source_owner_name ==
        "holder.buckets.element0.items");
    assert(forwarded_static_indexed_aggregate_field_extra_statement_plan.handoff_owner_name ==
        "holder.buckets.element0.items");
    assert(forwarded_static_indexed_aggregate_field_extra_statement_plan.descriptor_storage_name ==
        "%holder.buckets.element0.items.addr0");
    assert(forwarded_static_indexed_aggregate_field_extra_statement_plan.descriptor_storage_available);
    assert(forwarded_static_indexed_aggregate_field_extra_statement_plan.cleanup_owner_proven);

    auto forwarded_static_indexed_aggregate_field_helper_mismatch_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(
                    index(
                        member(call("forward_holder_mismatch", name("holder"), name("other_holder")), "buckets")
                    ),
                    "items"
                ),
                member(
                    index(
                        member(call("forward_holder_mismatch", name("holder"), name("other_holder")), "buckets")
                    ),
                    "items"
                )
            ),
            context,
            state
        );
    assert(
        forwarded_static_indexed_aggregate_field_helper_mismatch_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::ownership_join_blocked
    );
    assert(forwarded_static_indexed_aggregate_field_helper_mismatch_plan.ownership_plan.branch_owner_names.size() == 4);
    assert(forwarded_static_indexed_aggregate_field_helper_mismatch_plan.ownership_plan.branch_owner_names[0] ==
        "holder.buckets.element0.items");
    assert(forwarded_static_indexed_aggregate_field_helper_mismatch_plan.ownership_plan.branch_owner_names[1] ==
        "other_holder.buckets.element0.items");
    assert(forwarded_static_indexed_aggregate_field_helper_mismatch_plan.ownership_plan.branch_owner_names[2] ==
        "holder.buckets.element0.items");
    assert(forwarded_static_indexed_aggregate_field_helper_mismatch_plan.ownership_plan.branch_owner_names[3] ==
        "other_holder.buckets.element0.items");
    assert(!forwarded_static_indexed_aggregate_field_helper_mismatch_plan.descriptor_storage_available);
    assert(!forwarded_static_indexed_aggregate_field_helper_mismatch_plan.cleanup_owner_proven);
    assert(!forwarded_static_indexed_aggregate_field_helper_mismatch_plan.lowering_enabled);

    auto choice_payload_expression = member(member(name("packet"), "Primary"), "values");
    auto choice_payload_source_type =
        orison::lowering::source_type_name_for_expression(choice_payload_expression, context, state);
    assert(choice_payload_source_type.has_value());
    assert(*choice_payload_source_type == "DynamicArray<UInt32>");
    auto choice_payload_dynamic_array_plan =
        orison::lowering::plan_dynamic_array_iterable_descriptor(choice_payload_expression, context, state);
    assert(
        choice_payload_dynamic_array_plan.kind ==
        orison::lowering::DynamicArrayIterableDescriptorPlanKind::named_descriptor_owner
    );
    assert(choice_payload_dynamic_array_plan.source_type_name == "DynamicArray<UInt32>");
    assert(choice_payload_dynamic_array_plan.element_source_type_name == "UInt32");
    assert(choice_payload_dynamic_array_plan.owner_name == "packet.Primary.values");
    assert(choice_payload_dynamic_array_plan.descriptor_storage == "%packet.Primary.values.addr0");
    assert(choice_payload_dynamic_array_plan.can_lower_now);
    assert(choice_payload_dynamic_array_plan.cleanup_owner_proven);
    auto choice_payload_computed_handoff_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(member(name("packet"), "Primary"), "values"),
                member(member(name("packet"), "Primary"), "values")
            ),
            context,
            state
        );
    assert(
        choice_payload_computed_handoff_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(choice_payload_computed_handoff_plan.source_owner_name == "packet.Primary.values");
    assert(choice_payload_computed_handoff_plan.handoff_owner_name == "packet.Primary.values");
    assert(choice_payload_computed_handoff_plan.descriptor_storage_name == "%packet.Primary.values.addr0");
    assert(choice_payload_computed_handoff_plan.descriptor_storage_available);
    assert(choice_payload_computed_handoff_plan.cleanup_owner_proven);

    auto forwarded_choice_payload_computed_handoff_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(member(call("forward_packet", name("packet")), "Primary"), "values"),
                member(member(call("forward_packet", name("packet")), "Primary"), "values")
            ),
            context,
            state
        );
    assert(
        forwarded_choice_payload_computed_handoff_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(forwarded_choice_payload_computed_handoff_plan.source_owner_name == "packet.Primary.values");
    assert(forwarded_choice_payload_computed_handoff_plan.handoff_owner_name == "packet.Primary.values");
    assert(forwarded_choice_payload_computed_handoff_plan.descriptor_storage_name ==
        "%packet.Primary.values.addr0");
    assert(forwarded_choice_payload_computed_handoff_plan.descriptor_storage_available);
    assert(forwarded_choice_payload_computed_handoff_plan.cleanup_owner_proven);

    auto forwarded_choice_payload_harmless_local_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(member(call("forward_packet_with_harmless_local", name("packet")), "Primary"), "values"),
                member(member(call("forward_packet_with_harmless_local", name("packet")), "Primary"), "values")
            ),
            context,
            state
        );
    assert(
        forwarded_choice_payload_harmless_local_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(forwarded_choice_payload_harmless_local_plan.source_owner_name == "packet.Primary.values");
    assert(forwarded_choice_payload_harmless_local_plan.handoff_owner_name == "packet.Primary.values");
    assert(forwarded_choice_payload_harmless_local_plan.descriptor_storage_name == "%packet.Primary.values.addr0");
    assert(forwarded_choice_payload_harmless_local_plan.descriptor_storage_available);
    assert(forwarded_choice_payload_harmless_local_plan.cleanup_owner_proven);

    auto forwarded_choice_payload_mismatch_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(member(call("forward_packet", name("packet")), "Primary"), "values"),
                member(member(call("forward_packet", name("other_packet")), "Primary"), "values")
            ),
            context,
            state
        );
    assert(
        forwarded_choice_payload_mismatch_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::ownership_join_blocked
    );
    assert(forwarded_choice_payload_mismatch_plan.ownership_plan.branch_owner_names.size() == 2);
    assert(forwarded_choice_payload_mismatch_plan.ownership_plan.branch_owner_names[0] == "packet.Primary.values");
    assert(
        forwarded_choice_payload_mismatch_plan.ownership_plan.branch_owner_names[1] ==
        "other_packet.Primary.values"
    );
    assert(!forwarded_choice_payload_mismatch_plan.descriptor_storage_available);
    assert(!forwarded_choice_payload_mismatch_plan.cleanup_owner_proven);
    assert(!forwarded_choice_payload_mismatch_plan.lowering_enabled);

    auto forwarded_choice_payload_extra_statement_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(member(call("forward_packet_extra", name("packet")), "Primary"), "values"),
                member(member(call("forward_packet_extra", name("packet")), "Primary"), "values")
            ),
            context,
            state
        );
    assert(
        forwarded_choice_payload_extra_statement_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(forwarded_choice_payload_extra_statement_plan.source_owner_name == "packet.Primary.values");
    assert(forwarded_choice_payload_extra_statement_plan.handoff_owner_name == "packet.Primary.values");
    assert(forwarded_choice_payload_extra_statement_plan.descriptor_storage_name == "%packet.Primary.values.addr0");
    assert(forwarded_choice_payload_extra_statement_plan.descriptor_storage_available);
    assert(forwarded_choice_payload_extra_statement_plan.cleanup_owner_proven);

    auto forwarded_choice_payload_helper_mismatch_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(
                name("flag"),
                member(
                    member(call("forward_packet_mismatch", name("packet"), name("other_packet")), "Primary"),
                    "values"
                ),
                member(
                    member(call("forward_packet_mismatch", name("packet"), name("other_packet")), "Primary"),
                    "values"
                )
            ),
            context,
            state
        );
    assert(
        forwarded_choice_payload_helper_mismatch_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::ownership_join_blocked
    );
    assert(forwarded_choice_payload_helper_mismatch_plan.ownership_plan.branch_owner_names.size() == 4);
    assert(forwarded_choice_payload_helper_mismatch_plan.ownership_plan.branch_owner_names[0] ==
        "packet.Primary.values");
    assert(forwarded_choice_payload_helper_mismatch_plan.ownership_plan.branch_owner_names[1] ==
        "other_packet.Primary.values");
    assert(forwarded_choice_payload_helper_mismatch_plan.ownership_plan.branch_owner_names[2] ==
        "packet.Primary.values");
    assert(forwarded_choice_payload_helper_mismatch_plan.ownership_plan.branch_owner_names[3] ==
        "other_packet.Primary.values");
    assert(!forwarded_choice_payload_helper_mismatch_plan.descriptor_storage_available);
    assert(!forwarded_choice_payload_helper_mismatch_plan.cleanup_owner_proven);
    assert(!forwarded_choice_payload_helper_mismatch_plan.lowering_enabled);

    auto missing_dynamic_array_plan =
        orison::lowering::plan_dynamic_array_iterable_descriptor(name("computed_left"), context, state);
    assert(
        missing_dynamic_array_plan.kind ==
        orison::lowering::DynamicArrayIterableDescriptorPlanKind::missing_named_descriptor_storage
    );
    assert(!missing_dynamic_array_plan.can_lower_now);
    assert(!missing_dynamic_array_plan.cleanup_owner_proven);
    assert(
        missing_dynamic_array_plan.cleanup_owner_proof_status ==
        orison::lowering::DynamicArrayIterableCleanupOwnerProofStatus::missing_cleanup_plan
    );
    assert(
        orison::lowering::dynamic_array_iterable_descriptor_plan_report(missing_dynamic_array_plan)
            .find("has no bound descriptor storage") != std::string::npos
    );

    auto computed_dynamic_array_plan = orison::lowering::plan_dynamic_array_iterable_descriptor(
        ternary(name("flag"), name("computed_left"), name("computed_right")),
        context,
        state
    );
    assert(
        computed_dynamic_array_plan.kind ==
        orison::lowering::DynamicArrayIterableDescriptorPlanKind::computed_owner_unproven
    );
    assert(computed_dynamic_array_plan.source_type_name == "DynamicArray<UInt32>");
    assert(computed_dynamic_array_plan.element_source_type_name == "UInt32");
    assert(!computed_dynamic_array_plan.can_lower_now);
    assert(!computed_dynamic_array_plan.cleanup_owner_proven);
    assert(
        computed_dynamic_array_plan.cleanup_owner_proof_status ==
        orison::lowering::DynamicArrayIterableCleanupOwnerProofStatus::missing_cleanup_plan
    );
    assert(
        orison::lowering::dynamic_array_iterable_descriptor_plan_report(computed_dynamic_array_plan)
            .find("requires a proven single descriptor owner") != std::string::npos
    );

    auto mismatched_computed_ownership_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_ownership_transfer(
            ternary(name("flag"), name("computed_left"), name("computed_right")),
            context,
            state
        );
    assert(
        mismatched_computed_ownership_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableOwnershipPlanKind::ternary_branch_owner_mismatch
    );
    assert(mismatched_computed_ownership_plan.source_type_name == "DynamicArray<UInt32>");
    assert(mismatched_computed_ownership_plan.element_source_type_name == "UInt32");
    assert(mismatched_computed_ownership_plan.branch_owner_names.size() == 2);
    assert(mismatched_computed_ownership_plan.branch_owner_names[0] == "computed_left");
    assert(mismatched_computed_ownership_plan.branch_owner_names[1] == "computed_right");
    assert(!mismatched_computed_ownership_plan.ownership_join_matches);
    assert(!mismatched_computed_ownership_plan.cleanup_owner_proven);
    assert(
        orison::lowering::computed_dynamic_array_iterable_ownership_plan_report(
            mismatched_computed_ownership_plan
        ).find("ternary branch owner mismatch") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_failure_summary_report(
            mismatched_computed_ownership_plan
        ) == "computed DynamicArray owner mismatch: expected one cleanup owner; branches resolve to computed_left "
            "computed_right for DynamicArray<UInt32>"
    );
    auto selected_owner_state = state;
    selected_owner_state.dynamic_array_local_cleanup_plans.push_back(
        orison::lowering::DynamicArrayDescriptorCleanupPlan {
            .owner_name = "computed_dynamic_array_selection",
            .source_type_name = "DynamicArray<UInt32>",
            .element_source_type_name = "UInt32",
            .element_llvm_type = "i32",
            .descriptor_storage_name = "%computed_dynamic_array_selection.addr",
            .descriptor_storage_status =
                orison::lowering::DynamicArrayDescriptorStorageStatus::lowered_local_descriptor,
            .element_size_bytes = 4,
        }
    );
    auto selected_owner_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_ownership_transfer(
            ternary(name("flag"), name("computed_left"), name("computed_right")),
            context,
            selected_owner_state
        );
    assert(
        selected_owner_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableOwnershipPlanKind::
            ternary_branch_selected_owner_proven
    );
    assert(selected_owner_plan.ownership_join_matches);
    assert(selected_owner_plan.cleanup_owner_proven);
    auto selected_handoff_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(name("flag"), name("computed_left"), name("computed_right")),
            context,
            selected_owner_state
        );
    assert(selected_handoff_plan.cleanup_owner_proven);
    assert(selected_handoff_plan.descriptor_storage_available);
    assert(selected_handoff_plan.handoff_owner_name == "computed_dynamic_array_selection");
    assert(selected_handoff_plan.descriptor_storage_name == "%computed_dynamic_array_selection.addr");
    auto mismatched_computed_handoff_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(name("flag"), name("computed_left"), name("computed_right")),
            context,
            state
        );
    assert(
        mismatched_computed_handoff_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::ownership_join_blocked
    );
    assert(mismatched_computed_handoff_plan.source_type_name == "DynamicArray<UInt32>");
    assert(!mismatched_computed_handoff_plan.descriptor_storage_available);
    assert(!mismatched_computed_handoff_plan.cleanup_owner_proven);
    assert(!mismatched_computed_handoff_plan.lowering_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_descriptor_handoff_plan_report(
            mismatched_computed_handoff_plan
        ).find("ownership join blocked") != std::string::npos
    );
    auto mismatched_computed_cleanup_sequence =
        orison::lowering::plan_computed_dynamic_array_iterable_cleanup_sequence(
            ternary(name("flag"), name("computed_left"), name("computed_right")),
            context,
            state
        );
    assert(
        mismatched_computed_cleanup_sequence.kind ==
        orison::lowering::ComputedDynamicArrayIterableCleanupSequencePlanKind::ownership_join_blocked
    );
    assert(!mismatched_computed_cleanup_sequence.loop_body_has_cleanup_responsibility);
    assert(!mismatched_computed_cleanup_sequence.function_cleanup_resumes_after_loop);
    assert(!mismatched_computed_cleanup_sequence.cleanup_sequence_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_sequence_plan_report(
            mismatched_computed_cleanup_sequence
        ).find("ownership join blocked") != std::string::npos
    );
    auto mismatched_computed_descriptor_render =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_render(
            ternary(name("flag"), name("computed_left"), name("computed_right")),
            context,
            state
        );
    assert(
        mismatched_computed_descriptor_render.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorRenderPlanKind::ownership_join_blocked
    );
    assert(mismatched_computed_descriptor_render.rendered_ir.empty());
    assert(!mismatched_computed_descriptor_render.descriptor_load_planned);
    assert(!mismatched_computed_descriptor_render.data_projection_planned);
    assert(!mismatched_computed_descriptor_render.length_projection_planned);
    assert(!mismatched_computed_descriptor_render.capacity_projection_planned);
    assert(!mismatched_computed_descriptor_render.render_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_descriptor_render_plan_report(
            mismatched_computed_descriptor_render
        ).find("ownership join blocked") != std::string::npos
    );
    auto mismatched_computed_loop_control_render =
        orison::lowering::plan_computed_dynamic_array_iterable_loop_control_render(
            ternary(name("flag"), name("computed_left"), name("computed_right")),
            context,
            state
        );
    assert(
        mismatched_computed_loop_control_render.kind ==
        orison::lowering::ComputedDynamicArrayIterableLoopControlRenderPlanKind::ownership_join_blocked
    );
    assert(mismatched_computed_loop_control_render.rendered_ir.empty());
    assert(!mismatched_computed_loop_control_render.entry_branch_planned);
    assert(!mismatched_computed_loop_control_render.index_phi_planned);
    assert(!mismatched_computed_loop_control_render.bounds_check_planned);
    assert(!mismatched_computed_loop_control_render.conditional_branch_planned);
    assert(!mismatched_computed_loop_control_render.render_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_loop_control_render_plan_report(
            mismatched_computed_loop_control_render
        ).find("ownership join blocked") != std::string::npos
    );
    auto mismatched_computed_element_address_render =
        orison::lowering::plan_computed_dynamic_array_iterable_element_address_render(
            ternary(name("flag"), name("computed_left"), name("computed_right")),
            context,
            state
        );
    assert(
        mismatched_computed_element_address_render.kind ==
        orison::lowering::ComputedDynamicArrayIterableElementAddressRenderPlanKind::ownership_join_blocked
    );
    assert(mismatched_computed_element_address_render.rendered_ir.empty());
    assert(!mismatched_computed_element_address_render.data_pointer_available);
    assert(!mismatched_computed_element_address_render.index_available);
    assert(!mismatched_computed_element_address_render.element_address_planned);
    assert(!mismatched_computed_element_address_render.render_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_element_address_render_plan_report(
            mismatched_computed_element_address_render
        ).find("ownership join blocked") != std::string::npos
    );
    auto mismatched_computed_element_load_render =
        orison::lowering::plan_computed_dynamic_array_iterable_element_load_render(
            ternary(name("flag"), name("computed_left"), name("computed_right")),
            context,
            state
        );
    assert(
        mismatched_computed_element_load_render.kind ==
        orison::lowering::ComputedDynamicArrayIterableElementLoadRenderPlanKind::ownership_join_blocked
    );
    assert(mismatched_computed_element_load_render.rendered_ir.empty());
    assert(!mismatched_computed_element_load_render.element_address_available);
    assert(!mismatched_computed_element_load_render.item_value_planned);
    assert(!mismatched_computed_element_load_render.render_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_element_load_render_plan_report(
            mismatched_computed_element_load_render
        ).find("ownership join blocked") != std::string::npos
    );
    auto mismatched_computed_loop_continue_render =
        orison::lowering::plan_computed_dynamic_array_iterable_loop_continue_render(
            ternary(name("flag"), name("computed_left"), name("computed_right")),
            context,
            state
        );
    assert(
        mismatched_computed_loop_continue_render.kind ==
        orison::lowering::ComputedDynamicArrayIterableLoopContinueRenderPlanKind::ownership_join_blocked
    );
    assert(mismatched_computed_loop_continue_render.rendered_ir.empty());
    assert(!mismatched_computed_loop_continue_render.continue_block_planned);
    assert(!mismatched_computed_loop_continue_render.next_index_planned);
    assert(!mismatched_computed_loop_continue_render.backedge_branch_planned);
    assert(!mismatched_computed_loop_continue_render.render_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_loop_continue_render_plan_report(
            mismatched_computed_loop_continue_render
        ).find("ownership join blocked") != std::string::npos
    );
    auto mismatched_computed_loop_render_sequence =
        orison::lowering::plan_computed_dynamic_array_iterable_loop_render_sequence(
            ternary(name("flag"), name("computed_left"), name("computed_right")),
            context,
            state
        );
    assert(
        mismatched_computed_loop_render_sequence.kind ==
        orison::lowering::ComputedDynamicArrayIterableLoopRenderSequencePlanKind::
            ownership_join_blocked
    );
    assert(mismatched_computed_loop_render_sequence.rendered_ir.empty());
    assert(!mismatched_computed_loop_render_sequence.descriptor_render_planned);
    assert(!mismatched_computed_loop_render_sequence.loop_control_render_planned);
    assert(!mismatched_computed_loop_render_sequence.body_block_planned);
    assert(!mismatched_computed_loop_render_sequence.element_address_render_planned);
    assert(!mismatched_computed_loop_render_sequence.element_load_render_planned);
    assert(!mismatched_computed_loop_render_sequence.loop_continue_render_planned);
    assert(!mismatched_computed_loop_render_sequence.render_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_loop_render_sequence_plan_report(
            mismatched_computed_loop_render_sequence
        ).find("ownership join blocked") != std::string::npos
    );
    auto mismatched_computed_loop_exit_cleanup =
        orison::lowering::plan_computed_dynamic_array_iterable_loop_exit_cleanup(
            ternary(name("flag"), name("computed_left"), name("computed_right")),
            context,
            state
        );
    assert(
        mismatched_computed_loop_exit_cleanup.kind ==
        orison::lowering::ComputedDynamicArrayIterableLoopExitCleanupPlanKind::
            ownership_join_blocked
    );
    assert(mismatched_computed_loop_exit_cleanup.rendered_ir.empty());
    assert(!mismatched_computed_loop_exit_cleanup.exit_block_planned);
    assert(!mismatched_computed_loop_exit_cleanup.cleanup_resumption_planned);
    assert(!mismatched_computed_loop_exit_cleanup.cleanup_sequence_enabled);
    assert(!mismatched_computed_loop_exit_cleanup.render_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_loop_exit_cleanup_plan_report(
            mismatched_computed_loop_exit_cleanup
        ).find("ownership join blocked") != std::string::npos
    );
    auto mismatched_computed_production_emission_gate =
        orison::lowering::plan_computed_dynamic_array_iterable_production_emission_gate(
            ternary(name("flag"), name("computed_left"), name("computed_right")),
            context,
            state
        );
    assert(
        mismatched_computed_production_emission_gate.kind ==
        orison::lowering::ComputedDynamicArrayIterableProductionEmissionGatePlanKind::
            ownership_join_blocked
    );
    assert(!mismatched_computed_production_emission_gate.ownership_ready);
    assert(!mismatched_computed_production_emission_gate.loop_render_ready);
    assert(!mismatched_computed_production_emission_gate.exit_cleanup_ready);
    assert(mismatched_computed_production_emission_gate.rendered_ir.empty());
    assert(!mismatched_computed_production_emission_gate.production_sequence_render_planned);
    assert(!mismatched_computed_production_emission_gate.production_emission_enabled);
    assert(!mismatched_computed_production_emission_gate.production_emission_mutation_allowed);
    assert(
        orison::lowering::computed_dynamic_array_iterable_production_emission_gate_plan_report(
            mismatched_computed_production_emission_gate
        ).find("ownership join blocked") != std::string::npos
    );

    auto proven_computed_ownership_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_ownership_transfer(
            ternary(name("flag"), name("items"), name("items")),
            context,
            state
        );
    assert(
        proven_computed_ownership_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableOwnershipPlanKind::ternary_single_owner_proven
    );
    assert(proven_computed_ownership_plan.ownership_join_matches);
    assert(proven_computed_ownership_plan.cleanup_owner_proven);
    assert(orison::lowering::is_owned_binding_consumed(proven_computed_ownership_plan.merged_transfers, "items"));
    assert(
        orison::lowering::computed_dynamic_array_iterable_ownership_plan_report(
            proven_computed_ownership_plan
        ).find("ternary single owner proven") != std::string::npos
    );
    auto proven_forwarded_ownership_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_ownership_transfer(
            call("forward_items", name("items")),
            context,
            state
        );
    assert(
        proven_forwarded_ownership_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableOwnershipPlanKind::single_owner_proven
    );
    assert(proven_forwarded_ownership_plan.branch_owner_names.size() == 1);
    assert(proven_forwarded_ownership_plan.branch_owner_names.front() == "items");
    assert(proven_forwarded_ownership_plan.ownership_join_matches);
    assert(proven_forwarded_ownership_plan.cleanup_owner_proven);
    assert(
        orison::lowering::is_owned_binding_consumed(
            proven_forwarded_ownership_plan.merged_transfers,
            "items"
        )
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_ownership_plan_report(
            proven_forwarded_ownership_plan
        ).find("single owner proven") != std::string::npos
    );
    auto proven_nested_computed_ownership_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_ownership_transfer(
            ternary(
                name("flag"),
                name("items"),
                ternary(name("other_flag"), name("items"), name("items"))
            ),
            context,
            state
        );
    assert(
        proven_nested_computed_ownership_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableOwnershipPlanKind::ternary_single_owner_proven
    );
    assert(proven_nested_computed_ownership_plan.branch_owner_names.size() == 3);
    assert(proven_nested_computed_ownership_plan.branch_owner_names[0] == "items");
    assert(proven_nested_computed_ownership_plan.branch_owner_names[1] == "items");
    assert(proven_nested_computed_ownership_plan.branch_owner_names[2] == "items");
    assert(proven_nested_computed_ownership_plan.ownership_join_matches);
    assert(proven_nested_computed_ownership_plan.cleanup_owner_proven);
    assert(
        orison::lowering::is_owned_binding_consumed(
            proven_nested_computed_ownership_plan.merged_transfers,
            "items"
        )
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_ownership_plan_report(
            proven_nested_computed_ownership_plan
        ).find("owners items items items [ownership join ok]") != std::string::npos
    );
    auto nested_mismatched_computed_ownership_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_ownership_transfer(
            ternary(
                name("flag"),
                name("items"),
                ternary(name("other_flag"), name("items"), name("computed_right"))
            ),
            context,
            state
        );
    assert(
        nested_mismatched_computed_ownership_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableOwnershipPlanKind::ternary_branch_owner_mismatch
    );
    assert(nested_mismatched_computed_ownership_plan.branch_owner_names.size() == 3);
    assert(nested_mismatched_computed_ownership_plan.branch_owner_names[0] == "items");
    assert(nested_mismatched_computed_ownership_plan.branch_owner_names[1] == "items");
    assert(nested_mismatched_computed_ownership_plan.branch_owner_names[2] == "computed_right");
    assert(!nested_mismatched_computed_ownership_plan.ownership_join_matches);
    assert(!nested_mismatched_computed_ownership_plan.cleanup_owner_proven);
    assert(
        orison::lowering::computed_dynamic_array_iterable_ownership_plan_report(
            nested_mismatched_computed_ownership_plan
        ).find("owners items items computed_right [ownership join blocked]") != std::string::npos
    );
    auto proven_computed_handoff_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(name("flag"), name("items"), name("items")),
            context,
            state
        );
    assert(
        proven_computed_handoff_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::
            single_cleanup_owner_handoff_planned
    );
    assert(proven_computed_handoff_plan.source_type_name == "DynamicArray<UInt32>");
    assert(proven_computed_handoff_plan.element_source_type_name == "UInt32");
    assert(proven_computed_handoff_plan.source_owner_name == "items");
    assert(proven_computed_handoff_plan.handoff_owner_name == "items");
    assert(proven_computed_handoff_plan.descriptor_storage_name == "%items.addr");
    assert(proven_computed_handoff_plan.descriptor_storage_available);
    assert(proven_computed_handoff_plan.cleanup_owner_proven);
    assert(!proven_computed_handoff_plan.lowering_enabled);
    auto proven_computed_handoff_report =
        orison::lowering::computed_dynamic_array_iterable_descriptor_handoff_plan_report(
            proven_computed_handoff_plan
        );
    assert(proven_computed_handoff_report.find("single cleanup owner handoff planned") != std::string::npos);
    assert(proven_computed_handoff_report.find("[lowering disabled]") != std::string::npos);
    auto proven_computed_cleanup_sequence =
        orison::lowering::plan_computed_dynamic_array_iterable_cleanup_sequence(
            ternary(name("flag"), name("items"), name("items")),
            context,
            state
        );
    assert(
        proven_computed_cleanup_sequence.kind ==
        orison::lowering::ComputedDynamicArrayIterableCleanupSequencePlanKind::loop_cleanup_sequence_planned
    );
    assert(proven_computed_cleanup_sequence.cleanup_owner_name == "items");
    assert(proven_computed_cleanup_sequence.descriptor_storage_name == "%items.addr");
    assert(proven_computed_cleanup_sequence.loop_entry_cleanup_owner_name == "items.loop.entry");
    assert(proven_computed_cleanup_sequence.loop_exit_cleanup_owner_name == "items");
    assert(proven_computed_cleanup_sequence.loop_entry_cleanup_operation_name == "items.computed_for.cleanup.acquire");
    assert(proven_computed_cleanup_sequence.loop_body_has_cleanup_responsibility);
    assert(proven_computed_cleanup_sequence.function_cleanup_resumes_after_loop);
    assert(!proven_computed_cleanup_sequence.cleanup_sequence_enabled);
    auto proven_computed_cleanup_sequence_report =
        orison::lowering::computed_dynamic_array_iterable_cleanup_sequence_plan_report(
            proven_computed_cleanup_sequence
        );
    assert(proven_computed_cleanup_sequence_report.find("loop cleanup sequence planned") != std::string::npos);
    assert(
        proven_computed_cleanup_sequence_report.find("operation items.computed_for.cleanup.acquire") !=
        std::string::npos
    );
    assert(proven_computed_cleanup_sequence_report.find("[cleanup sequence disabled]") != std::string::npos);
    auto proven_computed_descriptor_render =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_render(
            ternary(name("flag"), name("items"), name("items")),
            context,
            state
        );
    assert(
        proven_computed_descriptor_render.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorRenderPlanKind::descriptor_render_planned
    );
    assert(proven_computed_descriptor_render.cleanup_owner_name == "items");
    assert(proven_computed_descriptor_render.descriptor_storage_name == "%items.addr");
    assert(proven_computed_descriptor_render.descriptor_value_name == "%items.computed_for.descriptor");
    assert(proven_computed_descriptor_render.data_pointer_name == "%items.computed_for.data");
    assert(proven_computed_descriptor_render.length_name == "%items.computed_for.length");
    assert(proven_computed_descriptor_render.capacity_name == "%items.computed_for.capacity");
    assert(proven_computed_descriptor_render.rendered_ir.size() == 4);
    assert(
        proven_computed_descriptor_render.rendered_ir[0] ==
        "  %items.computed_for.descriptor = load { ptr, i64, i64 }, ptr %items.addr\n"
    );
    assert(
        proven_computed_descriptor_render.rendered_ir[1] ==
        "  %items.computed_for.data = extractvalue { ptr, i64, i64 } %items.computed_for.descriptor, 0\n"
    );
    assert(
        proven_computed_descriptor_render.rendered_ir[2] ==
        "  %items.computed_for.length = extractvalue { ptr, i64, i64 } %items.computed_for.descriptor, 1\n"
    );
    assert(
        proven_computed_descriptor_render.rendered_ir[3] ==
        "  %items.computed_for.capacity = extractvalue { ptr, i64, i64 } %items.computed_for.descriptor, 2\n"
    );
    assert(proven_computed_descriptor_render.descriptor_load_planned);
    assert(proven_computed_descriptor_render.data_projection_planned);
    assert(proven_computed_descriptor_render.length_projection_planned);
    assert(proven_computed_descriptor_render.capacity_projection_planned);
    assert(!proven_computed_descriptor_render.render_enabled);
    auto proven_computed_descriptor_render_report =
        orison::lowering::computed_dynamic_array_iterable_descriptor_render_plan_report(
            proven_computed_descriptor_render
        );
    assert(
        proven_computed_descriptor_render_report.find("descriptor load projection planned") !=
        std::string::npos
    );
    assert(proven_computed_descriptor_render_report.find("[render disabled]") != std::string::npos);
    auto proven_computed_loop_control_render =
        orison::lowering::plan_computed_dynamic_array_iterable_loop_control_render(
            ternary(name("flag"), name("items"), name("items")),
            context,
            state
        );
    assert(
        proven_computed_loop_control_render.kind ==
        orison::lowering::ComputedDynamicArrayIterableLoopControlRenderPlanKind::
            loop_control_render_planned
    );
    assert(proven_computed_loop_control_render.cleanup_owner_name == "items");
    assert(proven_computed_loop_control_render.condition_block_name == "items.computed_for.condition");
    assert(proven_computed_loop_control_render.body_block_name == "items.computed_for.body");
    assert(proven_computed_loop_control_render.continue_block_name == "items.computed_for.continue");
    assert(proven_computed_loop_control_render.exit_block_name == "items.computed_for.exit");
    assert(proven_computed_loop_control_render.index_name == "%items.computed_for.index");
    assert(proven_computed_loop_control_render.next_index_name == "%items.computed_for.next.index");
    assert(proven_computed_loop_control_render.bounds_check_name == "%items.computed_for.more");
    assert(proven_computed_loop_control_render.rendered_ir.size() == 5);
    assert(proven_computed_loop_control_render.rendered_ir[0] == "  br label %items.computed_for.condition\n");
    assert(proven_computed_loop_control_render.rendered_ir[1] == "items.computed_for.condition:\n");
    assert(
        proven_computed_loop_control_render.rendered_ir[2] ==
        "  %items.computed_for.index = phi i64 [ 0, %entry ], [ %items.computed_for.next.index, "
        "%items.computed_for.continue ]\n"
    );
    assert(
        proven_computed_loop_control_render.rendered_ir[3] ==
        "  %items.computed_for.more = icmp ult i64 %items.computed_for.index, %items.computed_for.length\n"
    );
    assert(
        proven_computed_loop_control_render.rendered_ir[4] ==
        "  br i1 %items.computed_for.more, label %items.computed_for.body, label %items.computed_for.exit\n"
    );
    assert(proven_computed_loop_control_render.entry_branch_planned);
    assert(proven_computed_loop_control_render.index_phi_planned);
    assert(proven_computed_loop_control_render.bounds_check_planned);
    assert(proven_computed_loop_control_render.conditional_branch_planned);
    assert(!proven_computed_loop_control_render.render_enabled);
    auto proven_computed_loop_control_render_report =
        orison::lowering::computed_dynamic_array_iterable_loop_control_render_plan_report(
            proven_computed_loop_control_render
        );
    assert(
        proven_computed_loop_control_render_report.find("loop control render planned") !=
        std::string::npos
    );
    assert(proven_computed_loop_control_render_report.find("[render disabled]") != std::string::npos);
    auto proven_computed_element_address_render =
        orison::lowering::plan_computed_dynamic_array_iterable_element_address_render(
            ternary(name("flag"), name("items"), name("items")),
            context,
            state
        );
    assert(
        proven_computed_element_address_render.kind ==
        orison::lowering::ComputedDynamicArrayIterableElementAddressRenderPlanKind::
            element_address_render_planned
    );
    assert(proven_computed_element_address_render.cleanup_owner_name == "items");
    assert(proven_computed_element_address_render.element_source_type_name == "UInt32");
    assert(proven_computed_element_address_render.element_llvm_type_name == "i32");
    assert(proven_computed_element_address_render.data_pointer_name == "%items.computed_for.data");
    assert(proven_computed_element_address_render.index_name == "%items.computed_for.index");
    assert(proven_computed_element_address_render.element_address_name == "%items.computed_for.element.addr");
    assert(proven_computed_element_address_render.rendered_ir.size() == 1);
    assert(
        proven_computed_element_address_render.rendered_ir[0] ==
        "  %items.computed_for.element.addr = getelementptr i32, ptr %items.computed_for.data, "
        "i64 %items.computed_for.index\n"
    );
    assert(proven_computed_element_address_render.data_pointer_available);
    assert(proven_computed_element_address_render.index_available);
    assert(proven_computed_element_address_render.element_address_planned);
    assert(!proven_computed_element_address_render.render_enabled);
    auto proven_computed_element_address_render_report =
        orison::lowering::computed_dynamic_array_iterable_element_address_render_plan_report(
            proven_computed_element_address_render
        );
    assert(
        proven_computed_element_address_render_report.find("element address render planned") !=
        std::string::npos
    );
    assert(
        proven_computed_element_address_render_report.find("lowers-to i32") !=
        std::string::npos
    );
    assert(proven_computed_element_address_render_report.find("[render disabled]") != std::string::npos);
    auto proven_computed_element_load_render =
        orison::lowering::plan_computed_dynamic_array_iterable_element_load_render(
            ternary(name("flag"), name("items"), name("items")),
            context,
            state
        );
    assert(
        proven_computed_element_load_render.kind ==
        orison::lowering::ComputedDynamicArrayIterableElementLoadRenderPlanKind::element_load_render_planned
    );
    assert(proven_computed_element_load_render.cleanup_owner_name == "items");
    assert(proven_computed_element_load_render.element_source_type_name == "UInt32");
    assert(proven_computed_element_load_render.element_llvm_type_name == "i32");
    assert(proven_computed_element_load_render.element_address_name == "%items.computed_for.element.addr");
    assert(proven_computed_element_load_render.item_value_name == "%items.computed_for.item");
    assert(proven_computed_element_load_render.rendered_ir.size() == 1);
    assert(
        proven_computed_element_load_render.rendered_ir[0] ==
        "  %items.computed_for.item = load i32, ptr %items.computed_for.element.addr\n"
    );
    assert(proven_computed_element_load_render.element_address_available);
    assert(proven_computed_element_load_render.item_value_planned);
    assert(!proven_computed_element_load_render.render_enabled);
    auto proven_computed_element_load_render_report =
        orison::lowering::computed_dynamic_array_iterable_element_load_render_plan_report(
            proven_computed_element_load_render
        );
    assert(
        proven_computed_element_load_render_report.find("element load render planned") !=
        std::string::npos
    );
    assert(
        proven_computed_element_load_render_report.find("item %items.computed_for.item") !=
        std::string::npos
    );
    assert(proven_computed_element_load_render_report.find("[render disabled]") != std::string::npos);
    auto proven_computed_loop_continue_render =
        orison::lowering::plan_computed_dynamic_array_iterable_loop_continue_render(
            ternary(name("flag"), name("items"), name("items")),
            context,
            state
        );
    assert(
        proven_computed_loop_continue_render.kind ==
        orison::lowering::ComputedDynamicArrayIterableLoopContinueRenderPlanKind::
            loop_continue_render_planned
    );
    assert(proven_computed_loop_continue_render.cleanup_owner_name == "items");
    assert(proven_computed_loop_continue_render.continue_block_name == "items.computed_for.continue");
    assert(proven_computed_loop_continue_render.condition_block_name == "items.computed_for.condition");
    assert(proven_computed_loop_continue_render.index_name == "%items.computed_for.index");
    assert(proven_computed_loop_continue_render.next_index_name == "%items.computed_for.next.index");
    assert(proven_computed_loop_continue_render.rendered_ir.size() == 3);
    assert(proven_computed_loop_continue_render.rendered_ir[0] == "items.computed_for.continue:\n");
    assert(
        proven_computed_loop_continue_render.rendered_ir[1] ==
        "  %items.computed_for.next.index = add i64 %items.computed_for.index, 1\n"
    );
    assert(
        proven_computed_loop_continue_render.rendered_ir[2] ==
        "  br label %items.computed_for.condition\n"
    );
    assert(proven_computed_loop_continue_render.continue_block_planned);
    assert(proven_computed_loop_continue_render.next_index_planned);
    assert(proven_computed_loop_continue_render.backedge_branch_planned);
    assert(!proven_computed_loop_continue_render.render_enabled);
    auto proven_computed_loop_continue_render_report =
        orison::lowering::computed_dynamic_array_iterable_loop_continue_render_plan_report(
            proven_computed_loop_continue_render
        );
    assert(
        proven_computed_loop_continue_render_report.find("loop continue render planned") !=
        std::string::npos
    );
    assert(
        proven_computed_loop_continue_render_report.find("next-index %items.computed_for.next.index") !=
        std::string::npos
    );
    assert(proven_computed_loop_continue_render_report.find("[render disabled]") != std::string::npos);
    auto proven_computed_loop_render_sequence =
        orison::lowering::plan_computed_dynamic_array_iterable_loop_render_sequence(
            ternary(name("flag"), name("items"), name("items")),
            context,
            state
        );
    assert(
        proven_computed_loop_render_sequence.kind ==
        orison::lowering::ComputedDynamicArrayIterableLoopRenderSequencePlanKind::
            loop_render_sequence_planned
    );
    assert(proven_computed_loop_render_sequence.cleanup_owner_name == "items");
    assert(proven_computed_loop_render_sequence.source_type_name == "DynamicArray<UInt32>");
    assert(proven_computed_loop_render_sequence.element_source_type_name == "UInt32");
    assert(proven_computed_loop_render_sequence.body_block_name == "items.computed_for.body");
    assert(proven_computed_loop_render_sequence.rendered_ir.size() == 15);
    assert(
        proven_computed_loop_render_sequence.rendered_ir[0] ==
        "  %items.computed_for.descriptor = load { ptr, i64, i64 }, ptr %items.addr\n"
    );
    assert(proven_computed_loop_render_sequence.rendered_ir[4] == "  br label %items.computed_for.condition\n");
    assert(proven_computed_loop_render_sequence.rendered_ir[9] == "items.computed_for.body:\n");
    assert(
        proven_computed_loop_render_sequence.rendered_ir[10] ==
        "  %items.computed_for.element.addr = getelementptr i32, ptr %items.computed_for.data, "
        "i64 %items.computed_for.index\n"
    );
    assert(
        proven_computed_loop_render_sequence.rendered_ir[11] ==
        "  %items.computed_for.item = load i32, ptr %items.computed_for.element.addr\n"
    );
    assert(proven_computed_loop_render_sequence.rendered_ir[12] == "items.computed_for.continue:\n");
    assert(
        proven_computed_loop_render_sequence.rendered_ir[14] ==
        "  br label %items.computed_for.condition\n"
    );
    assert(proven_computed_loop_render_sequence.descriptor_render_planned);
    assert(proven_computed_loop_render_sequence.loop_control_render_planned);
    assert(proven_computed_loop_render_sequence.body_block_planned);
    assert(proven_computed_loop_render_sequence.element_address_render_planned);
    assert(proven_computed_loop_render_sequence.element_load_render_planned);
    assert(proven_computed_loop_render_sequence.loop_continue_render_planned);
    assert(!proven_computed_loop_render_sequence.render_enabled);
    auto proven_computed_loop_render_sequence_report =
        orison::lowering::computed_dynamic_array_iterable_loop_render_sequence_plan_report(
            proven_computed_loop_render_sequence
        );
    assert(
        proven_computed_loop_render_sequence_report.find("loop render sequence planned") !=
        std::string::npos
    );
    assert(
        proven_computed_loop_render_sequence_report.find("body items.computed_for.body") !=
        std::string::npos
    );
    assert(proven_computed_loop_render_sequence_report.find("[render disabled]") != std::string::npos);
    auto proven_computed_loop_exit_cleanup =
        orison::lowering::plan_computed_dynamic_array_iterable_loop_exit_cleanup(
            ternary(name("flag"), name("items"), name("items")),
            context,
            state
        );
    assert(
        proven_computed_loop_exit_cleanup.kind ==
        orison::lowering::ComputedDynamicArrayIterableLoopExitCleanupPlanKind::
            loop_exit_cleanup_planned
    );
    assert(proven_computed_loop_exit_cleanup.cleanup_owner_name == "items");
    assert(proven_computed_loop_exit_cleanup.source_type_name == "DynamicArray<UInt32>");
    assert(proven_computed_loop_exit_cleanup.element_source_type_name == "UInt32");
    assert(proven_computed_loop_exit_cleanup.exit_block_name == "items.computed_for.exit");
    assert(proven_computed_loop_exit_cleanup.loop_entry_cleanup_owner_name == "items.loop.entry");
    assert(proven_computed_loop_exit_cleanup.loop_exit_cleanup_owner_name == "items");
    assert(proven_computed_loop_exit_cleanup.cleanup_resumption_operation_name == "items.computed_for.cleanup.resume");
    assert(proven_computed_loop_exit_cleanup.rendered_ir.size() == 2);
    assert(proven_computed_loop_exit_cleanup.rendered_ir[0] == "items.computed_for.exit:\n");
    assert(
        proven_computed_loop_exit_cleanup.rendered_ir[1] ==
        "  ; cleanup state handoff resume operation items.computed_for.cleanup.resume "
        "from items.loop.entry to items [cleanup calls disabled]\n"
    );
    assert(proven_computed_loop_exit_cleanup.exit_block_planned);
    assert(proven_computed_loop_exit_cleanup.cleanup_resumption_planned);
    assert(!proven_computed_loop_exit_cleanup.cleanup_sequence_enabled);
    assert(!proven_computed_loop_exit_cleanup.render_enabled);
    auto proven_computed_loop_exit_cleanup_report =
        orison::lowering::computed_dynamic_array_iterable_loop_exit_cleanup_plan_report(
            proven_computed_loop_exit_cleanup
        );
    assert(
        proven_computed_loop_exit_cleanup_report.find("loop exit cleanup planned") !=
        std::string::npos
    );
    assert(
        proven_computed_loop_exit_cleanup_report.find("exit items.computed_for.exit") !=
        std::string::npos
    );
    assert(proven_computed_loop_exit_cleanup_report.find("[cleanup sequence disabled]") != std::string::npos);
    auto proven_computed_production_emission_gate =
        orison::lowering::plan_computed_dynamic_array_iterable_production_emission_gate(
            ternary(name("flag"), name("items"), name("items")),
            context,
            state
        );
    assert(
        proven_computed_production_emission_gate.kind ==
        orison::lowering::ComputedDynamicArrayIterableProductionEmissionGatePlanKind::
            production_emission_gate_planned
    );
    assert(proven_computed_production_emission_gate.cleanup_owner_name == "items");
    assert(proven_computed_production_emission_gate.source_type_name == "DynamicArray<UInt32>");
    assert(proven_computed_production_emission_gate.element_source_type_name == "UInt32");
    assert(proven_computed_production_emission_gate.ownership_ready);
    assert(proven_computed_production_emission_gate.loop_render_ready);
    assert(proven_computed_production_emission_gate.loop_cleanup_ownership_ready);
    assert(proven_computed_production_emission_gate.function_cleanup_resumption_ready);
    assert(proven_computed_production_emission_gate.exit_cleanup_ready);
    assert(proven_computed_production_emission_gate.rendered_ir.size() == 17);
    assert(
        proven_computed_production_emission_gate.rendered_ir[0] ==
        "  %items.computed_for.descriptor = load { ptr, i64, i64 }, ptr %items.addr\n"
    );
    assert(proven_computed_production_emission_gate.rendered_ir[9] == "items.computed_for.body:\n");
    assert(proven_computed_production_emission_gate.rendered_ir[15] == "items.computed_for.exit:\n");
    assert(
        proven_computed_production_emission_gate.rendered_ir[16] ==
        "  ; cleanup state handoff resume operation items.computed_for.cleanup.resume "
        "from items.loop.entry to items [cleanup calls disabled]\n"
    );
    assert(proven_computed_production_emission_gate.production_sequence_render_planned);
    assert(!proven_computed_production_emission_gate.production_emission_enabled);
    assert(proven_computed_production_emission_gate.production_emission_mutation_allowed);
    auto proven_computed_production_emission_gate_report =
        orison::lowering::computed_dynamic_array_iterable_production_emission_gate_plan_report(
            proven_computed_production_emission_gate
        );
    assert(
        proven_computed_production_emission_gate_report.find("production emission gate planned") !=
        std::string::npos
    );
    assert(
        proven_computed_production_emission_gate_report.find("[production emission disabled]") !=
        std::string::npos
    );
    assert(
        proven_computed_production_emission_gate_report.find("[production emission mutation allowed]") !=
        std::string::npos
    );
    assert(
        proven_computed_production_emission_gate_report.find("[production sequence planned]") !=
        std::string::npos
    );
    assert(
        proven_computed_production_emission_gate_report.find("[loop cleanup ownership ready]") !=
        std::string::npos
    );
    assert(
        proven_computed_production_emission_gate_report.find("[function cleanup resumption ready]") !=
        std::string::npos
    );

    auto unproven_computed_ownership_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_ownership_transfer(
            ternary(name("flag"), name("predicted_items"), name("predicted_items")),
            context,
            state
        );
    assert(
        unproven_computed_ownership_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableOwnershipPlanKind::ternary_single_owner_unproven
    );
    assert(unproven_computed_ownership_plan.ownership_join_matches);
    assert(!unproven_computed_ownership_plan.cleanup_owner_proven);
    assert(
        orison::lowering::computed_dynamic_array_iterable_ownership_plan_report(
            unproven_computed_ownership_plan
        ).find("ternary single owner unproven") != std::string::npos
    );
    assert(
        orison::lowering::computed_dynamic_array_iterable_failure_summary_report(
            unproven_computed_ownership_plan
        ) == "computed DynamicArray cleanup owner unproven: expected proven cleanup owner; branches resolve to "
            "predicted_items predicted_items for DynamicArray<UInt32>; branch cleanup proofs predicted_items "
            "[cleanup owner predicted from semantic descriptor origin] predicted_items "
            "[cleanup owner predicted from semantic descriptor origin]"
    );
    auto unproven_computed_handoff_plan =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_handoff(
            ternary(name("flag"), name("predicted_items"), name("predicted_items")),
            context,
            state
        );
    assert(
        unproven_computed_handoff_plan.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorHandoffPlanKind::cleanup_owner_unproven
    );
    assert(unproven_computed_handoff_plan.source_owner_name == "predicted_items");
    assert(unproven_computed_handoff_plan.handoff_owner_name == "predicted_items");
    assert(unproven_computed_handoff_plan.descriptor_storage_name == "%predicted_items.addr");
    assert(unproven_computed_handoff_plan.descriptor_storage_available);
    assert(!unproven_computed_handoff_plan.cleanup_owner_proven);
    assert(!unproven_computed_handoff_plan.lowering_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_descriptor_handoff_plan_report(
            unproven_computed_handoff_plan
        ).find("cleanup owner unproven") != std::string::npos
    );
    auto unproven_computed_cleanup_sequence =
        orison::lowering::plan_computed_dynamic_array_iterable_cleanup_sequence(
            ternary(name("flag"), name("predicted_items"), name("predicted_items")),
            context,
            state
        );
    assert(
        unproven_computed_cleanup_sequence.kind ==
        orison::lowering::ComputedDynamicArrayIterableCleanupSequencePlanKind::cleanup_authorization_blocked
    );
    assert(unproven_computed_cleanup_sequence.cleanup_owner_name == "predicted_items");
    assert(unproven_computed_cleanup_sequence.handoff_inputs_ready);
    assert(!unproven_computed_cleanup_sequence.cleanup_authorized);
    assert(!unproven_computed_cleanup_sequence.loop_body_has_cleanup_responsibility);
    assert(!unproven_computed_cleanup_sequence.function_cleanup_resumes_after_loop);
    assert(!unproven_computed_cleanup_sequence.cleanup_sequence_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_cleanup_sequence_plan_report(
            unproven_computed_cleanup_sequence
        ).find("cleanup authorization blocked") != std::string::npos
    );
    auto unproven_computed_descriptor_render =
        orison::lowering::plan_computed_dynamic_array_iterable_descriptor_render(
            ternary(name("flag"), name("predicted_items"), name("predicted_items")),
            context,
            state
        );
    assert(
        unproven_computed_descriptor_render.kind ==
        orison::lowering::ComputedDynamicArrayIterableDescriptorRenderPlanKind::cleanup_authorization_blocked
    );
    assert(unproven_computed_descriptor_render.cleanup_owner_name == "predicted_items");
    assert(unproven_computed_descriptor_render.rendered_ir.empty());
    assert(!unproven_computed_descriptor_render.descriptor_load_planned);
    assert(!unproven_computed_descriptor_render.data_projection_planned);
    assert(!unproven_computed_descriptor_render.length_projection_planned);
    assert(!unproven_computed_descriptor_render.capacity_projection_planned);
    assert(!unproven_computed_descriptor_render.render_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_descriptor_render_plan_report(
            unproven_computed_descriptor_render
        ).find("cleanup authorization blocked") != std::string::npos
    );
    auto unproven_computed_loop_control_render =
        orison::lowering::plan_computed_dynamic_array_iterable_loop_control_render(
            ternary(name("flag"), name("predicted_items"), name("predicted_items")),
            context,
            state
        );
    assert(
        unproven_computed_loop_control_render.kind ==
        orison::lowering::ComputedDynamicArrayIterableLoopControlRenderPlanKind::cleanup_authorization_blocked
    );
    assert(unproven_computed_loop_control_render.cleanup_owner_name == "predicted_items");
    assert(unproven_computed_loop_control_render.rendered_ir.empty());
    assert(!unproven_computed_loop_control_render.entry_branch_planned);
    assert(!unproven_computed_loop_control_render.index_phi_planned);
    assert(!unproven_computed_loop_control_render.bounds_check_planned);
    assert(!unproven_computed_loop_control_render.conditional_branch_planned);
    assert(!unproven_computed_loop_control_render.render_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_loop_control_render_plan_report(
            unproven_computed_loop_control_render
        ).find("cleanup authorization blocked") != std::string::npos
    );
    auto unproven_computed_element_address_render =
        orison::lowering::plan_computed_dynamic_array_iterable_element_address_render(
            ternary(name("flag"), name("predicted_items"), name("predicted_items")),
            context,
            state
        );
    assert(
        unproven_computed_element_address_render.kind ==
        orison::lowering::ComputedDynamicArrayIterableElementAddressRenderPlanKind::cleanup_authorization_blocked
    );
    assert(unproven_computed_element_address_render.cleanup_owner_name == "predicted_items");
    assert(unproven_computed_element_address_render.rendered_ir.empty());
    assert(!unproven_computed_element_address_render.data_pointer_available);
    assert(!unproven_computed_element_address_render.index_available);
    assert(!unproven_computed_element_address_render.element_address_planned);
    assert(!unproven_computed_element_address_render.render_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_element_address_render_plan_report(
            unproven_computed_element_address_render
        ).find("cleanup authorization blocked") != std::string::npos
    );
    auto unproven_computed_element_load_render =
        orison::lowering::plan_computed_dynamic_array_iterable_element_load_render(
            ternary(name("flag"), name("predicted_items"), name("predicted_items")),
            context,
            state
        );
    assert(
        unproven_computed_element_load_render.kind ==
        orison::lowering::ComputedDynamicArrayIterableElementLoadRenderPlanKind::cleanup_authorization_blocked
    );
    assert(unproven_computed_element_load_render.cleanup_owner_name == "predicted_items");
    assert(unproven_computed_element_load_render.rendered_ir.empty());
    assert(!unproven_computed_element_load_render.element_address_available);
    assert(!unproven_computed_element_load_render.item_value_planned);
    assert(!unproven_computed_element_load_render.render_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_element_load_render_plan_report(
            unproven_computed_element_load_render
        ).find("cleanup authorization blocked") != std::string::npos
    );
    auto unproven_computed_loop_continue_render =
        orison::lowering::plan_computed_dynamic_array_iterable_loop_continue_render(
            ternary(name("flag"), name("predicted_items"), name("predicted_items")),
            context,
            state
        );
    assert(
        unproven_computed_loop_continue_render.kind ==
        orison::lowering::ComputedDynamicArrayIterableLoopContinueRenderPlanKind::cleanup_authorization_blocked
    );
    assert(unproven_computed_loop_continue_render.cleanup_owner_name == "predicted_items");
    assert(unproven_computed_loop_continue_render.rendered_ir.empty());
    assert(!unproven_computed_loop_continue_render.continue_block_planned);
    assert(!unproven_computed_loop_continue_render.next_index_planned);
    assert(!unproven_computed_loop_continue_render.backedge_branch_planned);
    assert(!unproven_computed_loop_continue_render.render_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_loop_continue_render_plan_report(
            unproven_computed_loop_continue_render
        ).find("cleanup authorization blocked") != std::string::npos
    );
    auto unproven_computed_loop_render_sequence =
        orison::lowering::plan_computed_dynamic_array_iterable_loop_render_sequence(
            ternary(name("flag"), name("predicted_items"), name("predicted_items")),
            context,
            state
        );
    assert(
        unproven_computed_loop_render_sequence.kind ==
        orison::lowering::ComputedDynamicArrayIterableLoopRenderSequencePlanKind::
            cleanup_authorization_blocked
    );
    assert(unproven_computed_loop_render_sequence.cleanup_owner_name == "predicted_items");
    assert(unproven_computed_loop_render_sequence.rendered_ir.empty());
    assert(!unproven_computed_loop_render_sequence.descriptor_render_planned);
    assert(!unproven_computed_loop_render_sequence.loop_control_render_planned);
    assert(!unproven_computed_loop_render_sequence.body_block_planned);
    assert(!unproven_computed_loop_render_sequence.element_address_render_planned);
    assert(!unproven_computed_loop_render_sequence.element_load_render_planned);
    assert(!unproven_computed_loop_render_sequence.loop_continue_render_planned);
    assert(!unproven_computed_loop_render_sequence.render_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_loop_render_sequence_plan_report(
            unproven_computed_loop_render_sequence
        ).find("cleanup authorization blocked") != std::string::npos
    );
    auto unproven_computed_loop_exit_cleanup =
        orison::lowering::plan_computed_dynamic_array_iterable_loop_exit_cleanup(
            ternary(name("flag"), name("predicted_items"), name("predicted_items")),
            context,
            state
        );
    assert(
        unproven_computed_loop_exit_cleanup.kind ==
        orison::lowering::ComputedDynamicArrayIterableLoopExitCleanupPlanKind::
            cleanup_authorization_blocked
    );
    assert(unproven_computed_loop_exit_cleanup.cleanup_owner_name == "predicted_items");
    assert(unproven_computed_loop_exit_cleanup.rendered_ir.empty());
    assert(!unproven_computed_loop_exit_cleanup.exit_block_planned);
    assert(!unproven_computed_loop_exit_cleanup.cleanup_resumption_planned);
    assert(!unproven_computed_loop_exit_cleanup.cleanup_sequence_enabled);
    assert(!unproven_computed_loop_exit_cleanup.render_enabled);
    assert(
        orison::lowering::computed_dynamic_array_iterable_loop_exit_cleanup_plan_report(
            unproven_computed_loop_exit_cleanup
        ).find("cleanup authorization blocked") != std::string::npos
    );
    auto unproven_computed_production_emission_gate =
        orison::lowering::plan_computed_dynamic_array_iterable_production_emission_gate(
            ternary(name("flag"), name("predicted_items"), name("predicted_items")),
            context,
            state
        );
    assert(
        unproven_computed_production_emission_gate.kind ==
        orison::lowering::ComputedDynamicArrayIterableProductionEmissionGatePlanKind::
            cleanup_authorization_blocked
    );
    assert(unproven_computed_production_emission_gate.cleanup_owner_name == "predicted_items");
    assert(!unproven_computed_production_emission_gate.ownership_ready);
    assert(!unproven_computed_production_emission_gate.loop_render_ready);
    assert(!unproven_computed_production_emission_gate.exit_cleanup_ready);
    assert(unproven_computed_production_emission_gate.rendered_ir.empty());
    assert(!unproven_computed_production_emission_gate.production_sequence_render_planned);
    assert(!unproven_computed_production_emission_gate.production_emission_enabled);
    assert(!unproven_computed_production_emission_gate.production_emission_mutation_allowed);
    assert(
        orison::lowering::computed_dynamic_array_iterable_production_emission_gate_plan_report(
            unproven_computed_production_emission_gate
        ).find("cleanup authorization blocked") != std::string::npos
    );

    auto not_dynamic_array_plan =
        orison::lowering::plan_dynamic_array_iterable_descriptor(name("left_values"), context, state);
    assert(
        not_dynamic_array_plan.kind ==
        orison::lowering::DynamicArrayIterableDescriptorPlanKind::not_dynamic_array
    );
    assert(!not_dynamic_array_plan.can_lower_now);
    assert(!not_dynamic_array_plan.cleanup_owner_proven);
    assert(
        not_dynamic_array_plan.cleanup_owner_proof_status ==
        orison::lowering::DynamicArrayIterableCleanupOwnerProofStatus::not_dynamic_array
    );

    auto array = orison::lowering::parse_llvm_array_type("[3 x i32]");
    assert(array.has_value());
    assert(array->element_type == "i32");
    assert(array->length == 3);

    assert(orison::lowering::source_type_name_for_llvm_type("%record.Bucket", context) == "Bucket");
    assert(orison::lowering::source_type_name_for_llvm_type("[3 x i32]", context) == "Array<UInt32, 3>");
    assert(orison::lowering::find_record_field(context.records.at("Wrapper"), "bucket") != nullptr);

    auto bucket_type = orison::lowering::lowered_type_for_source_type_name("Bucket", context);
    assert(bucket_type.has_value());
    assert(bucket_type->type == "%record.Bucket");

    auto array_type = orison::lowering::llvm_type_for_source_type_name("Array<Bucket, 2>", context);
    assert(array_type.has_value());
    assert(*array_type == "[2 x %record.Bucket]");

    auto maybe_scalar_type = orison::lowering::llvm_type_for_source_type_name("Maybe<UInt32>", context);
    assert(maybe_scalar_type.has_value());
    assert(*maybe_scalar_type == "{ i1, i32 }");

    auto maybe_record_type = orison::lowering::llvm_type_for_source_type_name("Maybe<Bucket>", context);
    assert(maybe_record_type.has_value());
    assert(*maybe_record_type == "{ i1, %record.Bucket }");

    auto maybe_array_type =
        orison::lowering::llvm_type_for_source_type_name("Maybe<Array<UInt32, 3>>", context);
    assert(maybe_array_type.has_value());
    assert(*maybe_array_type == "{ i1, [3 x i32] }");

    auto view_type = orison::lowering::llvm_type_for_source_type_name("shared.View<UInt32>", context);
    assert(view_type.has_value());
    assert(*view_type == std::string {orison::lowering::view_descriptor_llvm_type()});
    auto dynamic_array_type =
        orison::lowering::llvm_type_for_source_type_name("DynamicArray<UInt32>", context);
    assert(dynamic_array_type.has_value());
    assert(*dynamic_array_type == std::string {orison::lowering::dynamic_array_descriptor_llvm_type()});
    auto owned_dynamic_array_type =
        orison::lowering::llvm_type_for_source_type_name("DynamicArray<Bucket>", context);
    assert(owned_dynamic_array_type.has_value());
    assert(*owned_dynamic_array_type == std::string {orison::lowering::dynamic_array_descriptor_llvm_type()});

    auto maybe_unit_type = orison::lowering::llvm_type_for_source_type_name("Maybe<Unit>", context);
    assert(maybe_unit_type.has_value());
    assert(*maybe_unit_type == "i1");

    assert(orison::lowering::source_type_name_for_expression(name("wrapper"), context, state) == "Wrapper");
    assert(
        orison::lowering::source_type_name_for_expression(
            boolean_literal(true),
            context,
            state
        ) == "Bool"
    );
    assert(
        orison::lowering::source_type_name_for_expression(
            ternary(name("flag"), boolean_literal(true), boolean_literal(false)),
            context,
            state
        ) == "Bool"
    );
    assert(
        orison::lowering::source_type_name_for_expression(
            member(name("wrapper"), "bucket"),
            context,
            state
        ) == "Bucket"
    );
    assert(orison::lowering::source_type_name_for_expression(index(name("buckets")), context, state) == "Bucket");
    assert(orison::lowering::source_type_name_for_expression(index(name("bucket_array_pointer")), context, state) == "Bucket");
    assert(orison::lowering::source_type_name_for_expression(call("make_bucket"), context, state) == "Bucket");
    assert(
        orison::lowering::source_type_name_for_expression(
            null_safe_method_call(name("box"), "bump", cast(integer_literal("5"), "UInt32")),
            context,
            state
        ) == "Maybe<Box<UInt32>>"
    );
    assert(
        orison::lowering::source_type_name_for_expression(
            null_safe_member(
                null_safe_method_call(name("box"), "bump", cast(integer_literal("5"), "UInt32")),
                "value"
            ),
            context,
            state
        ) == "Maybe<UInt32>"
    );
    assert(
        orison::lowering::source_type_name_for_expression(
            null_safe_method_call(name("box"), "pair", cast(integer_literal("7"), "UInt32")),
            context,
            state
        ) == "Maybe<Array<Box<UInt32>, 2>>"
    );
    assert(
        orison::lowering::source_type_name_for_expression(
            null_safe_method_call(name("box"), "reset", cast(integer_literal("0"), "UInt32")),
            context,
            state
        ) == "Maybe<Unit>"
    );
    assert(
        !orison::lowering::source_type_name_for_expression(
            index(null_safe_method_call(name("box"), "pair", cast(integer_literal("7"), "UInt32"))),
            context,
            state
        ).has_value()
    );
    assert(
        orison::lowering::source_type_name_for_expression(
            cast(integer_literal("1"), "UInt32"),
            context,
            state
        ) == "UInt32"
    );
    assert(
        orison::lowering::source_type_name_for_expression(
            array_literal(cast(integer_literal("1"), "UInt32"), cast(integer_literal("2"), "UInt32")),
            context,
            state
        ) == "Array<UInt32, 2>"
    );
    assert(orison::lowering::source_type_name_for_expression(record_constructor("Bucket"), context, state) == "Bucket");
    assert(
        orison::lowering::source_type_name_for_expression(
            call("Success", cast(integer_literal("42"), "UInt32")),
            context,
            state
        ) == "Result"
    );
    auto ambiguous_choice_context = context;
    ambiguous_choice_context.choices.emplace("OtherResult", orison::lowering::LoweredChoiceLayout {
        .name = "OtherResult",
        .source_type_name = "OtherResult",
        .llvm_type_name = "{ i32, i32 }",
        .variants = {
            orison::lowering::LoweredChoiceVariant {
                .name = "Success",
                .lowered_payload_type = "i32",
                .tag = 0,
                .payloads = {
                    orison::lowering::LoweredChoicePayload {
                        .name = "value",
                        .source_type_name = "UInt32",
                        .llvm_type = "i32",
                        .index = 0,
                    },
                },
            },
        },
    });
    assert(
        !orison::lowering::source_type_name_for_expression(
            call("Success", cast(integer_literal("42"), "UInt32")),
            ambiguous_choice_context,
            state
        ).has_value()
    );
    assert(
        orison::lowering::source_type_name_for_expression(
            call("address_of", member(name("wrapper"), "bucket")),
            context,
            state
        ) == "Pointer<Bucket>"
    );
    assert(
        orison::lowering::source_type_name_for_expression(
            call("address_of", member(member(name("wrapper_pointer"), "bucket"), "values")),
            context,
            state
        ) == "Pointer<Array<UInt32, 3>>"
    );
    assert(
        orison::lowering::source_type_name_for_expression(
            call("Pointer", call("address_of", member(name("wrapper"), "bucket"))),
            context,
            state
        ) == "Pointer<Bucket>"
    );
    assert(
        orison::lowering::source_type_name_for_expression(
            call("Pointer", call("address_of", member(member(name("wrapper_pointer"), "bucket"), "values"))),
            context,
            state
        ) == "Pointer<Array<UInt32, 3>>"
    );
    assert(
        orison::lowering::source_type_name_for_expression(
            call(
                "raw_offset",
                call("Pointer", call("address_of", member(name("wrapper"), "bucket"))),
                cast(integer_literal("1"), "UInt64")
            ),
            context,
            state
        ) == "Pointer<Bucket>"
    );
    assert(
        orison::lowering::source_type_name_for_expression(
            array_literal(record_constructor("Bucket"), record_constructor("Bucket")),
            context,
            state
        ) == "Array<Bucket, 2>"
    );
    assert(
        orison::lowering::source_type_name_for_initializer(
            name("wrapper"),
            context,
            state,
            "%record.Wrapper"
        ) == "Wrapper"
    );
    assert(
        orison::lowering::source_type_name_for_initializer(
            cast(integer_literal("1"), "UInt32"),
            context,
            state,
            "i32"
        ) == "UInt32"
    );
    assert(
        orison::lowering::source_type_name_for_initializer(
            integer_literal("1"),
            context,
            state,
            "i32"
        ) == "UInt32"
    );
    assert(
        orison::lowering::source_type_name_for_value_statement(
            if_statement(
                two_statement_block(
                    let_statement("bucket", record_constructor("Bucket")),
                    expression_statement(member(name("bucket"), "values"))
                ),
                two_statement_block(
                    let_statement("bucket", record_constructor("Bucket")),
                    expression_statement(member(name("bucket"), "values"))
                )
            ),
            context,
            state
        ) == "Array<UInt32, 3>"
    );
    assert(
        orison::lowering::source_type_name_for_value_statement(
            switch_statement(
                one_statement_block(expression_statement(name("left_values"))),
                one_statement_block(expression_statement(name("right_values")))
            ),
            context,
            state
        ) == "Array<UInt32, 3>"
    );
    assert(
        !orison::lowering::source_type_name_for_value_statement(
            if_statement(
                one_statement_block(expression_statement(name("wrapper"))),
                one_statement_block(expression_statement(name("right_values")))
            ),
            context,
            state
        ).has_value()
    );
    assert(
        orison::lowering::source_type_name_for_expression(
            method_call(member(name("wrapper"), "bucket"), "view"),
            context,
            state
        ) == "Array<UInt32, 3>"
    );
    assert(
        orison::lowering::source_type_name_for_expression(
            ternary(name("flag"), name("left_values"), name("right_values")),
            context,
            state
        ) == "Array<UInt32, 3>"
    );
    assert(
        orison::lowering::source_type_name_for_expression(
            index(name("aliased_values")),
            context,
            state
        ) == "UInt32"
    );
    assert(
        orison::lowering::source_type_name_for_expression(
            ternary(
                name("flag"),
                array_literal(cast(integer_literal("1"), "UInt32"), cast(integer_literal("2"), "UInt32")),
                array_literal(cast(integer_literal("3"), "UInt32"), cast(integer_literal("4"), "UInt32"))
            ),
            context,
            state
        ) == "Array<UInt32, 2>"
    );
    assert(
        !orison::lowering::source_type_name_for_expression(
            array_literal(cast(integer_literal("1"), "UInt32"), cast(integer_literal("2"), "UInt64")),
            context,
            state
        ).has_value()
    );
    assert(
        !orison::lowering::source_type_name_for_expression(
            ternary(name("flag"), name("wrapper"), name("right_values")),
            context,
            state
        ).has_value()
    );

    return 0;
}
