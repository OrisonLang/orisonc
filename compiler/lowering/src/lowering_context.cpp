#include "orison/lowering/lowering_context.hpp"

#include "orison/lowering/c_abi_adapter.hpp"
#include "orison/lowering/generic_call_resolution.hpp"
#include "orison/lowering/member_call_receiver.hpp"
#include "orison/lowering/module_symbol_registry.hpp"
#include "orison/lowering/source_type_queries.hpp"
#include "orison/lowering/target_layout.hpp"
#include "orison/lowering/type_lowering.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cctype>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace orison::lowering {
namespace {

auto clone_expression(syntax::ExpressionSyntax const& expression) -> syntax::ExpressionSyntax;
auto clone_statement(syntax::StatementSyntax const& statement) -> syntax::StatementSyntax;
void collect_generic_calls_from_expression(
    syntax::ExpressionSyntax const& expression,
    syntax::ModuleSyntax const& module,
    std::unordered_map<std::string, syntax::FunctionSyntax const*> const& generic_functions,
    LoweringContext const& context,
    std::unordered_map<std::string, std::string> const& local_source_types,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& concrete_records,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::vector<std::shared_ptr<syntax::FunctionSyntax>>& specializations
);
void collect_generic_calls_from_statement(
    syntax::StatementSyntax const& statement,
    syntax::ModuleSyntax const& module,
    std::unordered_map<std::string, syntax::FunctionSyntax const*> const& generic_functions,
    LoweringContext const& context,
    std::unordered_map<std::string, std::string>& local_source_types,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& concrete_records,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::vector<std::shared_ptr<syntax::FunctionSyntax>>& specializations
);
struct GenericMethodCandidate {
    syntax::TypeSyntax const* receiver_type = nullptr;
    syntax::FunctionSyntax const* method = nullptr;
    std::vector<std::string> generic_parameters;
};

auto source_type_name_for_generic_method_collection_expression(
    syntax::ExpressionSyntax const& expression,
    std::vector<GenericMethodCandidate> const& generic_methods,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::string>;
auto generic_method_collection_substitutions(
    GenericMethodCandidate const& candidate,
    syntax::ExpressionSyntax const& call,
    std::vector<GenericMethodCandidate> const& generic_methods,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::unordered_map<std::string, syntax::TypeSyntax>>;
auto method_call_source_type(
    syntax::ExpressionSyntax const& expression,
    syntax::ModuleSyntax const& module,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::string>;
void seed_choice_case_payload_source_types(
    syntax::SwitchCaseSyntax const& switch_case,
    std::vector<syntax::ChoiceSyntax> const& choices,
    std::unordered_map<std::string, std::string>& local_source_types
);
auto infer_constructor_expression_type(
    syntax::ExpressionSyntax const& expression,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records
) -> std::optional<syntax::TypeSyntax>;

void collect_generic_method_calls_from_expression(
    syntax::ExpressionSyntax const& expression,
    std::vector<GenericMethodCandidate> const& generic_methods,
    syntax::ModuleSyntax const& module,
    std::unordered_map<std::string, syntax::FunctionSyntax const*> const& generic_functions,
    std::unordered_map<std::string, LoweredFunctionSignature> const& functions,
    std::unordered_map<std::string, std::string> const& local_source_types,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& concrete_records,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::unordered_set<std::string> const& record_names,
    std::vector<GenericMethodSpecialization>& specializations
);
void collect_generic_method_calls_from_statement(
    syntax::StatementSyntax const& statement,
    std::vector<GenericMethodCandidate> const& generic_methods,
    syntax::ModuleSyntax const& module,
    std::unordered_map<std::string, syntax::FunctionSyntax const*> const& generic_functions,
    std::unordered_map<std::string, LoweredFunctionSignature> const& functions,
    std::unordered_map<std::string, std::string>& local_source_types,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& concrete_records,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::unordered_set<std::string> const& record_names,
    std::vector<GenericMethodSpecialization>& specializations
);

auto unquoted_text(std::string_view text) -> std::string_view {
    if (text.size() >= 2 && text.front() == '"' && text.back() == '"') {
        return text.substr(1, text.size() - 2);
    }
    return text;
}

auto is_receiver_self_type(syntax::TypeSyntax const& type) -> bool {
    return type.generic_arguments.empty() &&
        (type.name == "This" || type.name == "shared.This" || type.name == "exclusive.This");
}

auto is_uninstantiated_generic_function(syntax::FunctionSyntax const& function) -> bool {
    return !function.generic_parameters.empty();
}

auto is_generic_receiver_pattern(
    syntax::TypeSyntax const& receiver_type,
    syntax::ModuleSyntax const& module
) -> bool {
    if (receiver_type.name == "DynamicArray" && receiver_type.generic_arguments.size() == 1) {
        auto const& argument = receiver_type.generic_arguments.front();
        return argument.generic_arguments.empty() && !argument.name.empty();
    }

    auto record = std::ranges::find_if(
        module.records,
        [&](syntax::RecordSyntax const& candidate) {
            return candidate.name == receiver_type.name;
        }
    );
    if (record == module.records.end() ||
        record->generic_parameters.size() != receiver_type.generic_arguments.size()) {
        return false;
    }

    for (auto index = std::size_t {0}; index < receiver_type.generic_arguments.size(); ++index) {
        auto const& argument = receiver_type.generic_arguments[index];
        if (argument.generic_arguments.empty() && argument.name == record->generic_parameters[index]) {
            return true;
        }
    }
    return false;
}

auto has_exclusive_receiver_parameter(syntax::FunctionSyntax const& method) -> bool {
    for (auto const& parameter : method.parameters) {
        if (parameter.name == "this" &&
            (parameter.type.name == "exclusive.This" || method.has_exclusive_receiver_parameter)) {
            return true;
        }
    }
    return false;
}

auto has_shared_receiver_parameter(syntax::FunctionSyntax const& method) -> bool {
    return method.has_shared_receiver_parameter || std::ranges::any_of(
        method.parameters,
        [](syntax::ParameterSyntax const& parameter) {
            return parameter.name == "this" && parameter.type.name == "shared.This";
        }
    );
}

auto has_lowerable_dynamic_array_receiver(syntax::TypeSyntax const& receiver_type) -> bool {
    auto source_type_name = render_source_type_name(receiver_type);
    auto sequence = dynamic_sequence_source_type(source_type_name);
    return sequence.has_value() && sequence->kind == DynamicSequenceKind::dynamic_array;
}

void lower_addressable_receiver_pointer(
    syntax::TypeSyntax const& receiver_type,
    syntax::FunctionSyntax const& method,
    LoweredFunctionSignature& signature
) {
    if (signature.parameter_types.empty()) {
        return;
    }
    auto const exclusive_receiver = has_exclusive_receiver_parameter(method);
    auto const shared_receiver = has_shared_receiver_parameter(method);
    auto const lowerable_dynamic_array_receiver = has_lowerable_dynamic_array_receiver(receiver_type);
    auto const lowerable_record_receiver = signature.parameter_types.front().starts_with("%record.");
    if ((!exclusive_receiver && !shared_receiver) ||
        (!lowerable_dynamic_array_receiver && !lowerable_record_receiver)) {
        return;
    }
    signature.parameter_types.front() = "ptr";
    signature.parameter_signedness.front() = IntegerSignedness::not_integer;
    signature.receiver_access = exclusive_receiver
        ? LoweredReceiverAccess::exclusive
        : LoweredReceiverAccess::shared;
}

auto render_record_type_name(syntax::TypeSyntax const& type) -> std::string {
    return render_source_type_name(type);
}

auto substitute_type(
    syntax::TypeSyntax const& type,
    std::unordered_map<std::string, syntax::TypeSyntax> const& substitutions
) -> syntax::TypeSyntax {
    if (type.generic_arguments.empty()) {
        auto substitution = substitutions.find(type.name);
        if (substitution != substitutions.end()) {
            return substitution->second;
        }
        return type;
    }

    auto substituted = syntax::TypeSyntax {.name = type.name};
    substituted.generic_arguments.reserve(type.generic_arguments.size());
    for (auto const& argument : type.generic_arguments) {
        substituted.generic_arguments.push_back(substitute_type(argument, substitutions));
    }
    return substituted;
}

auto parse_source_type_name(std::string_view type_name) -> syntax::TypeSyntax {
    auto depth = std::size_t {0};
    auto generic_start = std::optional<std::size_t> {};
    for (auto index = std::size_t {0}; index < type_name.size(); ++index) {
        auto const character = type_name[index];
        if (character == '<') {
            if (depth == 0 && !generic_start.has_value()) {
                generic_start = index;
            }
            ++depth;
            continue;
        }
        if (character == '>' && depth > 0) {
            --depth;
        }
    }
    if (!generic_start.has_value() || !type_name.ends_with(">")) {
        return syntax::TypeSyntax {.name = std::string {type_name}};
    }

    auto parsed = syntax::TypeSyntax {
        .name = std::string {type_name.substr(0, *generic_start)},
    };
    auto argument_start = *generic_start + 1;
    depth = 0;
    for (auto index = argument_start; index + 1 < type_name.size(); ++index) {
        auto const character = type_name[index];
        if (character == '<') {
            ++depth;
            continue;
        }
        if (character == '>' && depth > 0) {
            --depth;
            continue;
        }
        if (character == ',' && depth == 0) {
            auto argument = type_name.substr(argument_start, index - argument_start);
            while (!argument.empty() && argument.front() == ' ') {
                argument.remove_prefix(1);
            }
            while (!argument.empty() && argument.back() == ' ') {
                argument.remove_suffix(1);
            }
            parsed.generic_arguments.push_back(parse_source_type_name(argument));
            argument_start = index + 1;
        }
    }

    auto argument = type_name.substr(argument_start, type_name.size() - argument_start - 1);
    while (!argument.empty() && argument.front() == ' ') {
        argument.remove_prefix(1);
    }
    while (!argument.empty() && argument.back() == ' ') {
        argument.remove_suffix(1);
    }
    if (!argument.empty()) {
        parsed.generic_arguments.push_back(parse_source_type_name(argument));
    }
    return parsed;
}

auto normalized_scalar_literal(std::string_view text) -> std::string {
    auto normalized = std::string {};
    normalized.reserve(text.size());
    for (auto character : text) {
        if (character != '_') {
            normalized.push_back(character);
        }
    }
    return normalized;
}

auto normalized_integer_constant(std::string_view text) -> std::optional<std::string> {
    auto normalized = normalized_scalar_literal(text);
    auto base = 10;
    auto digits = std::string_view {normalized};
    if (digits.starts_with("0x") || digits.starts_with("0X")) {
        base = 16;
        digits.remove_prefix(2);
    } else if (digits.starts_with("0b") || digits.starts_with("0B")) {
        base = 2;
        digits.remove_prefix(2);
    }
    if (digits.empty()) {
        return std::nullopt;
    }

    auto value = std::uint64_t {0};
    auto const result = std::from_chars(digits.data(), digits.data() + digits.size(), value, base);
    if (result.ec != std::errc {} || result.ptr != digits.data() + digits.size()) {
        return std::nullopt;
    }
    return std::to_string(value);
}

auto constant_binary_instruction(
    std::string_view operator_text,
    LoweredType const& type
) -> std::optional<std::string_view> {
    auto const floating = type.type == "float" || type.type == "double";
    if (operator_text == "+") {
        return floating ? "fadd" : "add";
    }
    if (operator_text == "-") {
        return floating ? "fsub" : "sub";
    }
    if (operator_text == "*") {
        return floating ? "fmul" : "mul";
    }
    if (operator_text == "/") {
        if (floating) {
            return "fdiv";
        }
        return type.signedness == IntegerSignedness::signed_integer ? "sdiv" : "udiv";
    }
    if (operator_text == "%" && !floating && type.signedness != IntegerSignedness::not_integer) {
        return type.signedness == IntegerSignedness::signed_integer ? "srem" : "urem";
    }
    if (operator_text == "bit_and" && !floating) {
        return "and";
    }
    if (operator_text == "bit_or" && !floating) {
        return "or";
    }
    if (operator_text == "bit_xor" && !floating) {
        return "xor";
    }
    if (operator_text == "shift_left" && !floating) {
        return "shl";
    }
    if (operator_text == "shift_right" && !floating) {
        return type.signedness == IntegerSignedness::signed_integer ? "ashr" : "lshr";
    }
    return std::nullopt;
}

auto constant_integer_bit_width(std::string_view type) -> std::optional<unsigned> {
    if (!type.starts_with("i") || type.size() == 1) {
        return std::nullopt;
    }
    auto width = unsigned {0};
    auto digits = type.substr(1);
    auto const result = std::from_chars(digits.data(), digits.data() + digits.size(), width);
    if (result.ec != std::errc {} || result.ptr != digits.data() + digits.size()) {
        return std::nullopt;
    }
    return width;
}

auto integer_width_mask(unsigned width) -> std::uint64_t {
    return width >= 64
        ? std::numeric_limits<std::uint64_t>::max()
        : (std::uint64_t {1} << width) - 1;
}

auto parsed_integer_constant(std::string_view text, unsigned width) -> std::optional<std::uint64_t> {
    auto negative = !text.empty() && text.front() == '-';
    if (negative) {
        text.remove_prefix(1);
    }
    auto value = std::uint64_t {0};
    auto const parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || parsed.ec != std::errc {} || parsed.ptr != text.data() + text.size()) {
        return std::nullopt;
    }
    value &= integer_width_mask(width);
    return negative ? ((~value + 1) & integer_width_mask(width)) : value;
}

auto signed_integer_constant(std::uint64_t value, unsigned width) -> std::int64_t {
    value &= integer_width_mask(width);
    if (width >= 64) {
        return std::bit_cast<std::int64_t>(value);
    }
    auto const sign_bit = std::uint64_t {1} << (width - 1);
    return (value & sign_bit) == 0
        ? static_cast<std::int64_t>(value)
        : static_cast<std::int64_t>(value) - static_cast<std::int64_t>(std::uint64_t {1} << width);
}

auto formatted_integer_constant(
    std::uint64_t value,
    LoweredType const& type
) -> std::optional<std::string> {
    auto width = constant_integer_bit_width(type.type);
    if (!width.has_value() || *width == 0 || *width > 64) {
        return std::nullopt;
    }
    value &= integer_width_mask(*width);
    return type.signedness == IntegerSignedness::signed_integer
        ? std::to_string(signed_integer_constant(value, *width))
        : std::to_string(value);
}

auto parsed_float_constant(std::string_view text, std::string_view type) -> std::optional<double> {
    auto value = double {0};
    auto const parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || parsed.ec != std::errc {} || parsed.ptr != text.data() + text.size()) {
        return std::nullopt;
    }
    return type == "float" ? static_cast<double>(static_cast<float>(value)) : value;
}

auto formatted_float_constant(double value, std::string_view type) -> std::optional<std::string> {
    if (type == "float") {
        value = static_cast<double>(static_cast<float>(value));
    }
    auto buffer = std::array<char, 64> {};
    auto const formatted = std::to_chars(
        buffer.data(),
        buffer.data() + buffer.size(),
        value,
        std::chars_format::general,
        type == "float"
            ? std::numeric_limits<float>::max_digits10
            : std::numeric_limits<double>::max_digits10
    );
    if (formatted.ec != std::errc {}) {
        return std::nullopt;
    }
    auto result = std::string {buffer.data(), formatted.ptr};
    if (result.find_first_of(".eE") == std::string::npos) {
        result += ".0";
    }
    return result;
}

auto scalar_constant_expression_type(
    syntax::ExpressionSyntax const& expression,
    std::unordered_map<std::string, syntax::ConstantSyntax const*> const& declarations,
    LoweringContext const& context
) -> std::optional<LoweredType> {
    using syntax::ExpressionKind;
    if (expression.kind == ExpressionKind::name) {
        if (auto constant = context.constants.find(expression.text); constant != context.constants.end()) {
            return LoweredType {
                .type = constant->second.value.type,
                .signedness = constant->second.value.signedness,
            };
        }
        auto declaration = declarations.find(expression.text);
        return declaration == declarations.end()
            ? std::nullopt
            : lowered_type_for_source_type_name(
                render_source_type_name(declaration->second->type),
                context
            );
    }
    if (expression.kind == ExpressionKind::integer_literal) {
        return lowered_type_for_source_type_name("Int64", context);
    }
    if (expression.kind == ExpressionKind::float_literal) {
        return lowered_type_for_source_type_name("Float64", context);
    }
    if (expression.kind == ExpressionKind::boolean_literal) {
        return lowered_type_for_source_type_name("Bool", context);
    }
    if (expression.kind == ExpressionKind::cast) {
        return lowered_type_for_source_type_name(expression.text, context);
    }
    if (expression.kind == ExpressionKind::unary && expression.left != nullptr) {
        return expression.text == "not"
            ? lowered_type_for_source_type_name("Bool", context)
            : scalar_constant_expression_type(*expression.left, declarations, context);
    }
    if (expression.kind == ExpressionKind::binary && expression.left != nullptr &&
        expression.right != nullptr) {
        if (expression.text == "==" || expression.text == "!=" || expression.text == "<" ||
            expression.text == "<=" || expression.text == ">" || expression.text == ">=" ||
            expression.text == "and" || expression.text == "or") {
            return lowered_type_for_source_type_name("Bool", context);
        }
        auto left = scalar_constant_expression_type(*expression.left, declarations, context);
        auto right = scalar_constant_expression_type(*expression.right, declarations, context);
        if (expression.left->kind == ExpressionKind::integer_literal && right.has_value()) {
            return right;
        }
        if (expression.right->kind == ExpressionKind::integer_literal && left.has_value()) {
            return left;
        }
        return left.has_value() && right.has_value() && left->type == right->type &&
                left->signedness == right->signedness
            ? left
            : std::nullopt;
    }
    if (expression.kind == ExpressionKind::ternary && expression.right != nullptr &&
        expression.alternate != nullptr) {
        auto consequence = scalar_constant_expression_type(*expression.right, declarations, context);
        auto alternate = scalar_constant_expression_type(*expression.alternate, declarations, context);
        if (expression.right->kind == ExpressionKind::integer_literal && alternate.has_value()) {
            return alternate;
        }
        if (expression.alternate->kind == ExpressionKind::integer_literal && consequence.has_value()) {
            return consequence;
        }
        return consequence.has_value() && alternate.has_value() &&
                consequence->type == alternate->type &&
                consequence->signedness == alternate->signedness
            ? consequence
            : std::nullopt;
    }
    return std::nullopt;
}

auto constant_comparison_instruction(
    std::string_view operator_text,
    LoweredType const& operand_type
) -> std::optional<std::string> {
    auto predicate = std::string_view {};
    if (operator_text == "==") {
        predicate = operand_type.type == "float" || operand_type.type == "double" ? "oeq" : "eq";
    } else if (operator_text == "!=") {
        predicate = operand_type.type == "float" || operand_type.type == "double" ? "une" : "ne";
    } else if (operator_text == "<") {
        predicate = operand_type.type == "float" || operand_type.type == "double"
            ? "olt"
            : (operand_type.signedness == IntegerSignedness::signed_integer ? "slt" : "ult");
    } else if (operator_text == "<=") {
        predicate = operand_type.type == "float" || operand_type.type == "double"
            ? "ole"
            : (operand_type.signedness == IntegerSignedness::signed_integer ? "sle" : "ule");
    } else if (operator_text == ">") {
        predicate = operand_type.type == "float" || operand_type.type == "double"
            ? "ogt"
            : (operand_type.signedness == IntegerSignedness::signed_integer ? "sgt" : "ugt");
    } else if (operator_text == ">=") {
        predicate = operand_type.type == "float" || operand_type.type == "double"
            ? "oge"
            : (operand_type.signedness == IntegerSignedness::signed_integer ? "sge" : "uge");
    } else {
        return std::nullopt;
    }

    auto const floating = operand_type.type == "float" || operand_type.type == "double";
    if (!floating && !operand_type.type.starts_with("i")) {
        return std::nullopt;
    }
    if (operand_type.type == "i1" && operator_text != "==" && operator_text != "!=") {
        return std::nullopt;
    }
    return std::string {floating ? "fcmp " : "icmp "} + std::string {predicate};
}

auto trimmed_constant_text(std::string_view text) -> std::string_view {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
        text.remove_suffix(1);
    }
    return text;
}

auto split_constant_members(std::string_view text) -> std::optional<std::vector<std::string_view>> {
    auto members = std::vector<std::string_view> {};
    auto depth = std::size_t {0};
    auto start = std::size_t {0};
    for (auto index = std::size_t {0}; index < text.size(); ++index) {
        auto const character = text[index];
        if (character == '{' || character == '[' || character == '(') {
            ++depth;
            continue;
        }
        if (character == '}' || character == ']' || character == ')') {
            if (depth == 0) {
                return std::nullopt;
            }
            --depth;
            continue;
        }
        if (character != ',' || depth != 0) {
            continue;
        }
        auto member = trimmed_constant_text(text.substr(start, index - start));
        if (member.empty()) {
            return std::nullopt;
        }
        members.push_back(member);
        start = index + 1;
    }
    if (depth != 0) {
        return std::nullopt;
    }
    auto member = trimmed_constant_text(text.substr(start));
    if (!member.empty()) {
        members.push_back(member);
    } else if (!text.empty()) {
        return std::nullopt;
    }
    return members;
}

auto aggregate_constant_members(
    std::string_view value,
    char open,
    char close
) -> std::optional<std::vector<std::string_view>> {
    value = trimmed_constant_text(value);
    if (value.size() < 2 || value.front() != open || value.back() != close) {
        return std::nullopt;
    }
    return split_constant_members(value.substr(1, value.size() - 2));
}

auto typed_constant_value(
    std::string_view member,
    std::string_view llvm_type
) -> std::optional<std::string_view> {
    member = trimmed_constant_text(member);
    if (!member.starts_with(llvm_type)) {
        return std::nullopt;
    }
    member.remove_prefix(llvm_type.size());
    if (member.empty() || !std::isspace(static_cast<unsigned char>(member.front()))) {
        return std::nullopt;
    }
    return trimmed_constant_text(member);
}

auto record_layout_by_llvm_type(
    std::string_view llvm_type,
    LoweringContext const& context
) -> LoweredRecordLayout const* {
    for (auto const& [name, record] : context.records) {
        (void)name;
        if (record.llvm_type_name == llvm_type) {
            return &record;
        }
    }
    return nullptr;
}

auto literal_struct_field_types(std::string_view llvm_type) -> std::optional<std::vector<std::string>> {
    auto members = aggregate_constant_members(llvm_type, '{', '}');
    if (!members.has_value()) {
        return std::nullopt;
    }
    auto fields = std::vector<std::string> {};
    fields.reserve(members->size());
    for (auto member : *members) {
        fields.emplace_back(member);
    }
    return fields;
}

void write_constant_integer_bytes(
    std::uint64_t value,
    std::vector<std::uint8_t>& bytes,
    TargetByteOrder byte_order
) {
    for (auto index = std::size_t {0}; index < bytes.size(); ++index) {
        auto const shift_index = byte_order == TargetByteOrder::little_endian
            ? index
            : bytes.size() - index - 1;
        bytes[index] = static_cast<std::uint8_t>(value >> (shift_index * 8));
    }
}

auto encode_lowered_constant_bytes(
    std::string_view llvm_type,
    std::string_view value,
    LoweringContext const& context,
    TargetLayout const& target_layout
) -> std::optional<std::vector<std::uint8_t>> {
    auto type_layout = lowered_type_layout_bytes(llvm_type, context, target_layout);
    if (!type_layout.has_value()) {
        return std::nullopt;
    }
    if (value == "zeroinitializer") {
        return std::vector<std::uint8_t>(type_layout->size_bytes, 0);
    }

    if (auto width = constant_integer_bit_width(llvm_type); width.has_value()) {
        auto parsed = parsed_integer_constant(value, *width);
        if (!parsed.has_value() || *width > 64) {
            return std::nullopt;
        }
        auto bytes = std::vector<std::uint8_t>(type_layout->size_bytes, 0);
        write_constant_integer_bytes(*parsed, bytes, target_layout.byte_order);
        return bytes;
    }
    if (llvm_type == "float") {
        auto parsed = parsed_float_constant(value, llvm_type);
        if (!parsed.has_value()) {
            return std::nullopt;
        }
        auto bits = std::bit_cast<std::uint32_t>(static_cast<float>(*parsed));
        auto bytes = std::vector<std::uint8_t>(sizeof(bits), 0);
        write_constant_integer_bytes(bits, bytes, target_layout.byte_order);
        return bytes;
    }
    if (llvm_type == "double") {
        auto parsed = parsed_float_constant(value, llvm_type);
        if (!parsed.has_value()) {
            return std::nullopt;
        }
        auto bits = std::bit_cast<std::uint64_t>(*parsed);
        auto bytes = std::vector<std::uint8_t>(sizeof(bits), 0);
        write_constant_integer_bytes(bits, bytes, target_layout.byte_order);
        return bytes;
    }

    if (auto array_type = parse_llvm_array_type(llvm_type); array_type.has_value()) {
        auto members = aggregate_constant_members(value, '[', ']');
        auto element_layout = lowered_type_layout_bytes(
            array_type->element_type,
            context,
            target_layout
        );
        if (!members.has_value() || members->size() != array_type->length ||
            !element_layout.has_value()) {
            return std::nullopt;
        }
        auto bytes = std::vector<std::uint8_t>(type_layout->size_bytes, 0);
        for (auto index = std::size_t {0}; index < members->size(); ++index) {
            auto element_value = typed_constant_value((*members)[index], array_type->element_type);
            auto encoded = element_value.has_value()
                ? encode_lowered_constant_bytes(
                    array_type->element_type,
                    *element_value,
                    context,
                    target_layout
                )
                : std::nullopt;
            auto offset = index * element_layout->size_bytes;
            if (!encoded.has_value() || offset + encoded->size() > bytes.size()) {
                return std::nullopt;
            }
            std::ranges::copy(*encoded, bytes.begin() + static_cast<std::ptrdiff_t>(offset));
        }
        return bytes;
    }

    auto field_types = std::vector<std::string> {};
    if (auto const* record = record_layout_by_llvm_type(llvm_type, context); record != nullptr) {
        field_types.reserve(record->fields.size());
        for (auto const& field : record->fields) {
            field_types.push_back(field.llvm_type);
        }
    } else {
        auto literal_fields = literal_struct_field_types(llvm_type);
        if (!literal_fields.has_value()) {
            return std::nullopt;
        }
        field_types = std::move(*literal_fields);
    }

    auto members = aggregate_constant_members(value, '{', '}');
    auto field_views = std::vector<std::string_view> {};
    field_views.reserve(field_types.size());
    for (auto const& field_type : field_types) {
        field_views.push_back(field_type);
    }
    auto struct_layout = lowered_struct_layout_bytes(field_views, context, target_layout);
    if (!members.has_value() || members->size() != field_types.size() ||
        !struct_layout.has_value()) {
        return std::nullopt;
    }
    auto bytes = std::vector<std::uint8_t>(struct_layout->size_bytes, 0);
    for (auto index = std::size_t {0}; index < field_types.size(); ++index) {
        auto field_value = typed_constant_value((*members)[index], field_types[index]);
        auto encoded = field_value.has_value()
            ? encode_lowered_constant_bytes(field_types[index], *field_value, context, target_layout)
            : std::nullopt;
        auto const offset = struct_layout->field_offsets[index];
        if (!encoded.has_value() || offset + encoded->size() > bytes.size()) {
            return std::nullopt;
        }
        std::ranges::copy(*encoded, bytes.begin() + static_cast<std::ptrdiff_t>(offset));
    }
    return bytes;
}

auto render_byte_array_constant(std::vector<std::uint8_t> const& bytes) -> std::string {
    auto value = std::string {"["};
    for (auto index = std::size_t {0}; index < bytes.size(); ++index) {
        if (index != 0) {
            value += ", ";
        }
        value += "i8 ";
        value += std::to_string(bytes[index]);
    }
    value += "]";
    return value;
}

auto lower_scalar_constant_expression(
    syntax::ExpressionSyntax const& expression,
    LoweredType const& expected_type,
    std::unordered_map<std::string, syntax::ConstantSyntax const*> const& declarations,
    LoweringContext& context,
    std::unordered_set<std::string>& active_constants
) -> std::optional<LoweredExpression>;

auto lower_module_constant_expression(
    syntax::ExpressionSyntax const& expression,
    LoweredType const& expected_type,
    std::string_view expected_source_type_name,
    std::unordered_map<std::string, syntax::ConstantSyntax const*> const& declarations,
    LoweringContext& context,
    std::unordered_set<std::string>& active_constants
) -> std::optional<LoweredExpression>;

auto lower_module_constant(
    std::string const& name,
    std::unordered_map<std::string, syntax::ConstantSyntax const*> const& declarations,
    LoweringContext& context,
    std::unordered_set<std::string>& active_constants
) -> std::optional<LoweredModuleConstant> {
    if (auto existing = context.constants.find(name); existing != context.constants.end()) {
        return existing->second;
    }
    auto declaration = declarations.find(name);
    if (declaration == declarations.end() || active_constants.contains(name)) {
        return std::nullopt;
    }
    auto source_type_name = render_source_type_name(declaration->second->type);
    auto lowered_type = lowered_type_for_source_type_name(source_type_name, context);
    if (!lowered_type.has_value() || lowered_type->type == "void") {
        return std::nullopt;
    }

    active_constants.insert(name);
    auto value = lower_module_constant_expression(
        declaration->second->initializer,
        *lowered_type,
        source_type_name,
        declarations,
        context,
        active_constants
    );
    active_constants.erase(name);
    if (!value.has_value()) {
        return std::nullopt;
    }
    return LoweredModuleConstant {
        .source_type_name = std::move(source_type_name),
        .value = std::move(*value),
    };
}

auto lower_scalar_constant_expression(
    syntax::ExpressionSyntax const& expression,
    LoweredType const& expected_type,
    std::unordered_map<std::string, syntax::ConstantSyntax const*> const& declarations,
    LoweringContext& context,
    std::unordered_set<std::string>& active_constants
) -> std::optional<LoweredExpression> {
    using syntax::ExpressionKind;
    if (expression.kind == ExpressionKind::integer_literal && expected_type.type.starts_with("i")) {
        auto value = normalized_integer_constant(expression.text);
        return value.has_value()
            ? std::optional<LoweredExpression> {LoweredExpression {
                .type = expected_type.type,
                .value = std::move(*value),
                .signedness = expected_type.signedness,
            }}
            : std::nullopt;
    }
    if (expression.kind == ExpressionKind::float_literal &&
        (expected_type.type == "float" || expected_type.type == "double")) {
        return LoweredExpression {
            .type = expected_type.type,
            .value = normalized_scalar_literal(expression.text),
            .signedness = IntegerSignedness::not_integer,
        };
    }
    if (expression.kind == ExpressionKind::boolean_literal && expected_type.type == "i1") {
        return LoweredExpression {
            .type = "i1",
            .value = expression.text == "true" ? "1" : "0",
            .signedness = IntegerSignedness::not_integer,
        };
    }
    if (expression.kind == ExpressionKind::name) {
        auto constant = lower_module_constant(expression.text, declarations, context, active_constants);
        if (!constant.has_value() || constant->value.type != expected_type.type ||
            constant->value.signedness != expected_type.signedness) {
            return std::nullopt;
        }
        context.constants.emplace(expression.text, *constant);
        return constant->value;
    }
    if (expression.kind == ExpressionKind::cast && expression.left != nullptr) {
        auto cast_type = lowered_type_for_source_type_name(expression.text, context);
        if (!cast_type.has_value() || cast_type->type != expected_type.type ||
            cast_type->signedness != expected_type.signedness) {
            return std::nullopt;
        }
        if (expression.left->kind == ExpressionKind::integer_literal) {
            return lower_scalar_constant_expression(
                *expression.left,
                expected_type,
                declarations,
                context,
                active_constants
            );
        }
        auto source_type = scalar_constant_expression_type(*expression.left, declarations, context);
        if (!source_type.has_value()) {
            return std::nullopt;
        }
        auto operand = lower_scalar_constant_expression(
            *expression.left,
            *source_type,
            declarations,
            context,
            active_constants
        );
        if (!operand.has_value()) {
            return std::nullopt;
        }
        if (source_type->type == expected_type.type) {
            operand->signedness = expected_type.signedness;
            return operand;
        }
        auto source_width = constant_integer_bit_width(source_type->type);
        auto target_width = constant_integer_bit_width(expected_type.type);
        if (!source_width.has_value() || !target_width.has_value()) {
            return std::nullopt;
        }
        auto value = parsed_integer_constant(operand->value, *source_width);
        if (!value.has_value()) {
            return std::nullopt;
        }
        if (*target_width > *source_width &&
            source_type->signedness == IntegerSignedness::signed_integer) {
            *value = static_cast<std::uint64_t>(
                signed_integer_constant(*value, *source_width)
            );
        }
        auto formatted = formatted_integer_constant(*value, expected_type);
        if (!formatted.has_value()) {
            return std::nullopt;
        }
        return LoweredExpression {
            .type = expected_type.type,
            .value = std::move(*formatted),
            .signedness = expected_type.signedness,
        };
    }
    if (expression.kind == ExpressionKind::unary && expression.left != nullptr) {
        auto operand = lower_scalar_constant_expression(
            *expression.left,
            expected_type,
            declarations,
            context,
            active_constants
        );
        if (!operand.has_value()) {
            return std::nullopt;
        }
        if (expression.text == "+" &&
            (expected_type.type.starts_with("i") || expected_type.type == "float" || expected_type.type == "double")) {
            return operand;
        }
        if (expression.text == "not" && expected_type.type == "i1") {
            auto value = parsed_integer_constant(operand->value, 1);
            if (!value.has_value()) {
                return std::nullopt;
            }
            operand->value = *value == 0 ? "1" : "0";
            return operand;
        }
        if (expression.text == "bit_not" && expected_type.type.starts_with("i")) {
            auto width = constant_integer_bit_width(expected_type.type);
            auto value = width.has_value()
                ? parsed_integer_constant(operand->value, *width)
                : std::nullopt;
            auto formatted = value.has_value()
                ? formatted_integer_constant(~*value, expected_type)
                : std::nullopt;
            if (!formatted.has_value()) {
                return std::nullopt;
            }
            operand->value = std::move(*formatted);
            return operand;
        }
        if (expression.text == "-") {
            if (expected_type.type == "float" || expected_type.type == "double") {
                auto value = parsed_float_constant(operand->value, expected_type.type);
                auto formatted = value.has_value()
                    ? formatted_float_constant(-*value, expected_type.type)
                    : std::nullopt;
                if (!formatted.has_value()) {
                    return std::nullopt;
                }
                operand->value = std::move(*formatted);
                return operand;
            }
            auto width = constant_integer_bit_width(expected_type.type);
            auto value = width.has_value()
                ? parsed_integer_constant(operand->value, *width)
                : std::nullopt;
            auto formatted = value.has_value()
                ? formatted_integer_constant((~*value) + 1, expected_type)
                : std::nullopt;
            if (!formatted.has_value()) {
                return std::nullopt;
            }
            operand->value = std::move(*formatted);
            return operand;
        }
        return std::nullopt;
    }
    if (expression.kind == ExpressionKind::binary && expression.left != nullptr &&
        expression.right != nullptr) {
        if ((expression.text == "and" || expression.text == "or") && expected_type.type == "i1") {
            auto left = lower_scalar_constant_expression(
                *expression.left,
                expected_type,
                declarations,
                context,
                active_constants
            );
            auto right = lower_scalar_constant_expression(
                *expression.right,
                expected_type,
                declarations,
                context,
                active_constants
            );
            if (!left.has_value() || !right.has_value()) {
                return std::nullopt;
            }
            auto left_value = parsed_integer_constant(left->value, 1);
            auto right_value = parsed_integer_constant(right->value, 1);
            if (!left_value.has_value() || !right_value.has_value()) {
                return std::nullopt;
            }
            auto result = expression.text == "and"
                ? (*left_value != 0 && *right_value != 0)
                : (*left_value != 0 || *right_value != 0);
            return LoweredExpression {
                .type = "i1",
                .value = result ? "1" : "0",
                .signedness = IntegerSignedness::not_integer,
            };
        }
        if (expected_type.type == "i1") {
            auto left_type = scalar_constant_expression_type(*expression.left, declarations, context);
            auto right_type = scalar_constant_expression_type(*expression.right, declarations, context);
            auto operand_type = expression.left->kind == ExpressionKind::integer_literal
                ? right_type
                : left_type;
            if (!operand_type.has_value() ||
                (right_type.has_value() && expression.right->kind != ExpressionKind::integer_literal &&
                 (operand_type->type != right_type->type ||
                  operand_type->signedness != right_type->signedness))) {
                return std::nullopt;
            }
            auto instruction = constant_comparison_instruction(expression.text, *operand_type);
            if (!instruction.has_value()) {
                return std::nullopt;
            }
            auto left = lower_scalar_constant_expression(
                *expression.left,
                *operand_type,
                declarations,
                context,
                active_constants
            );
            auto right = lower_scalar_constant_expression(
                *expression.right,
                *operand_type,
                declarations,
                context,
                active_constants
            );
            if (!left.has_value() || !right.has_value()) {
                return std::nullopt;
            }
            auto result = false;
            if (operand_type->type == "float" || operand_type->type == "double") {
                auto left_value = parsed_float_constant(left->value, operand_type->type);
                auto right_value = parsed_float_constant(right->value, operand_type->type);
                if (!left_value.has_value() || !right_value.has_value()) {
                    return std::nullopt;
                }
                if (expression.text == "==") result = *left_value == *right_value;
                else if (expression.text == "!=") result = *left_value != *right_value;
                else if (expression.text == "<") result = *left_value < *right_value;
                else if (expression.text == "<=") result = *left_value <= *right_value;
                else if (expression.text == ">") result = *left_value > *right_value;
                else if (expression.text == ">=") result = *left_value >= *right_value;
            } else {
                auto width = constant_integer_bit_width(operand_type->type);
                auto left_value = width.has_value()
                    ? parsed_integer_constant(left->value, *width)
                    : std::nullopt;
                auto right_value = width.has_value()
                    ? parsed_integer_constant(right->value, *width)
                    : std::nullopt;
                if (!width.has_value() || !left_value.has_value() || !right_value.has_value()) {
                    return std::nullopt;
                }
                if (expression.text == "==") result = *left_value == *right_value;
                else if (expression.text == "!=") result = *left_value != *right_value;
                else if (operand_type->signedness == IntegerSignedness::signed_integer) {
                    auto left_signed = signed_integer_constant(*left_value, *width);
                    auto right_signed = signed_integer_constant(*right_value, *width);
                    if (expression.text == "<") result = left_signed < right_signed;
                    else if (expression.text == "<=") result = left_signed <= right_signed;
                    else if (expression.text == ">") result = left_signed > right_signed;
                    else if (expression.text == ">=") result = left_signed >= right_signed;
                } else {
                    if (expression.text == "<") result = *left_value < *right_value;
                    else if (expression.text == "<=") result = *left_value <= *right_value;
                    else if (expression.text == ">") result = *left_value > *right_value;
                    else if (expression.text == ">=") result = *left_value >= *right_value;
                }
            }
            return LoweredExpression {
                .type = "i1",
                .value = result ? "1" : "0",
                .signedness = IntegerSignedness::not_integer,
            };
        }
        auto instruction = constant_binary_instruction(expression.text, expected_type);
        if (!instruction.has_value()) {
            return std::nullopt;
        }
        auto left = lower_scalar_constant_expression(
            *expression.left,
            expected_type,
            declarations,
            context,
            active_constants
        );
        auto right = lower_scalar_constant_expression(
            *expression.right,
            expected_type,
            declarations,
            context,
            active_constants
        );
        if (!left.has_value() || !right.has_value()) {
            return std::nullopt;
        }
        if (expected_type.type == "float" || expected_type.type == "double") {
            auto left_value = parsed_float_constant(left->value, expected_type.type);
            auto right_value = parsed_float_constant(right->value, expected_type.type);
            if (!left_value.has_value() || !right_value.has_value()) {
                return std::nullopt;
            }
            auto value = double {0};
            if (expression.text == "+") value = *left_value + *right_value;
            else if (expression.text == "-") value = *left_value - *right_value;
            else if (expression.text == "*") value = *left_value * *right_value;
            else if (expression.text == "/" && *right_value != 0.0) value = *left_value / *right_value;
            else return std::nullopt;
            auto formatted = formatted_float_constant(value, expected_type.type);
            return formatted.has_value()
                ? std::optional<LoweredExpression> {LoweredExpression {
                    .type = expected_type.type,
                    .value = std::move(*formatted),
                    .signedness = expected_type.signedness,
                }}
                : std::nullopt;
        }
        auto width = constant_integer_bit_width(expected_type.type);
        auto left_value = width.has_value()
            ? parsed_integer_constant(left->value, *width)
            : std::nullopt;
        auto right_value = width.has_value()
            ? parsed_integer_constant(right->value, *width)
            : std::nullopt;
        if (!width.has_value() || !left_value.has_value() || !right_value.has_value()) {
            return std::nullopt;
        }
        auto value = std::uint64_t {0};
        if (expression.text == "+") value = *left_value + *right_value;
        else if (expression.text == "-") value = *left_value - *right_value;
        else if (expression.text == "*") value = *left_value * *right_value;
        else if (expression.text == "bit_and") value = *left_value & *right_value;
        else if (expression.text == "bit_or") value = *left_value | *right_value;
        else if (expression.text == "bit_xor") value = *left_value ^ *right_value;
        else if (expression.text == "shift_left" && *right_value < *width) {
            value = *left_value << *right_value;
        } else if (expression.text == "shift_right" && *right_value < *width) {
            value = expected_type.signedness == IntegerSignedness::signed_integer
                ? static_cast<std::uint64_t>(signed_integer_constant(*left_value, *width) >> *right_value)
                : *left_value >> *right_value;
        } else if ((expression.text == "/" || expression.text == "%") && *right_value != 0) {
            if (expected_type.signedness == IntegerSignedness::signed_integer) {
                auto left_signed = signed_integer_constant(*left_value, *width);
                auto right_signed = signed_integer_constant(*right_value, *width);
                auto minimum = signed_integer_constant(
                    std::uint64_t {1} << (*width - 1),
                    *width
                );
                if (right_signed == 0 ||
                    (left_signed == minimum && right_signed == -1)) {
                    return std::nullopt;
                }
                value = static_cast<std::uint64_t>(
                    expression.text == "/" ? left_signed / right_signed : left_signed % right_signed
                );
            } else {
                value = expression.text == "/"
                    ? *left_value / *right_value
                    : *left_value % *right_value;
            }
        } else {
            return std::nullopt;
        }
        auto formatted = formatted_integer_constant(value, expected_type);
        if (!formatted.has_value()) {
            return std::nullopt;
        }
        return LoweredExpression {
            .type = expected_type.type,
            .value = std::move(*formatted),
            .signedness = expected_type.signedness,
        };
    }
    if (expression.kind == ExpressionKind::ternary && expression.left != nullptr &&
        expression.right != nullptr && expression.alternate != nullptr) {
        auto condition_type = LoweredType {
            .type = "i1",
            .signedness = IntegerSignedness::not_integer,
        };
        auto condition = lower_scalar_constant_expression(
            *expression.left,
            condition_type,
            declarations,
            context,
            active_constants
        );
        auto condition_value = condition.has_value()
            ? parsed_integer_constant(condition->value, 1)
            : std::nullopt;
        if (!condition_value.has_value()) {
            return std::nullopt;
        }
        return lower_scalar_constant_expression(
            *condition_value != 0 ? *expression.right : *expression.alternate,
            expected_type,
            declarations,
            context,
            active_constants
        );
    }
    return std::nullopt;
}

auto lower_module_constant_expression(
    syntax::ExpressionSyntax const& expression,
    LoweredType const& expected_type,
    std::string_view expected_source_type_name,
    std::unordered_map<std::string, syntax::ConstantSyntax const*> const& declarations,
    LoweringContext& context,
    std::unordered_set<std::string>& active_constants
) -> std::optional<LoweredExpression> {
    if (expression.kind == syntax::ExpressionKind::name &&
        (declarations.contains(expression.text) || context.constants.contains(expression.text))) {
        auto constant = lower_module_constant(
            expression.text,
            declarations,
            context,
            active_constants
        );
        if (!constant.has_value() || constant->value.type != expected_type.type ||
            constant->value.signedness != expected_type.signedness) {
            return std::nullopt;
        }
        context.constants.emplace(expression.text, *constant);
        return constant->value;
    }

    if (expected_type.type == "ptr" && expression.kind == syntax::ExpressionKind::call &&
        expression.left != nullptr && expression.left->kind == syntax::ExpressionKind::name &&
        expression.left->text == "Pointer" && expression.arguments.size() == 1) {
        auto address_type = LoweredType {
            .type = "i64",
            .signedness = IntegerSignedness::not_integer,
        };
        auto address = lower_module_constant_expression(
            expression.arguments.front(),
            address_type,
            "Address",
            declarations,
            context,
            active_constants
        );
        if (!address.has_value()) {
            return std::nullopt;
        }
        return LoweredExpression {
            .type = "ptr",
            .value = "inttoptr (i64 " + address->value + " to ptr)",
            .signedness = IntegerSignedness::not_integer,
        };
    }

    auto resolved_source_type_name = resolved_source_type_alias_name(
        expected_source_type_name,
        context
    );
    auto record = resolved_source_type_name.has_value()
        ? context.records.find(*resolved_source_type_name)
        : context.records.end();
    if (record == context.records.end()) {
        record = context.records.find(std::string {expected_source_type_name});
    }
    if (record != context.records.end()) {
        if (expression.kind != syntax::ExpressionKind::call || expression.left == nullptr ||
            expression.left->kind != syntax::ExpressionKind::name ||
            (record->second.name != expression.left->text &&
             !record->second.name.starts_with(expression.left->text + "<")) ||
            record->second.llvm_type_name != expected_type.type ||
            record->second.fields.size() != expression.arguments.size()) {
            return std::nullopt;
        }
        if (record->second.fields.empty()) {
            return LoweredExpression {
                .type = expected_type.type,
                .value = "zeroinitializer",
                .signedness = IntegerSignedness::not_integer,
            };
        }

        auto value = std::string {"{ "};
        for (auto index = std::size_t {0}; index < record->second.fields.size(); ++index) {
            auto const& field = record->second.fields[index];
            auto field_type = lowered_type_for_source_type_name(field.source_type_name, context);
            if (!field_type.has_value() || field_type->type != field.llvm_type) {
                return std::nullopt;
            }
            auto lowered_field = lower_module_constant_expression(
                expression.arguments[index],
                *field_type,
                field.source_type_name,
                declarations,
                context,
                active_constants
            );
            if (!lowered_field.has_value()) {
                return std::nullopt;
            }
            if (index != 0) {
                value += ", ";
            }
            value += lowered_field->type;
            value += " ";
            value += lowered_field->value;
        }
        value += " }";
        return LoweredExpression {
            .type = expected_type.type,
            .value = std::move(value),
            .signedness = IntegerSignedness::not_integer,
        };
    }

    auto choice = resolved_source_type_name.has_value()
        ? context.choices.find(*resolved_source_type_name)
        : context.choices.end();
    if (choice == context.choices.end()) {
        choice = context.choices.find(std::string {expected_source_type_name});
    }
    if (choice != context.choices.end() && choice->second.llvm_type_name == expected_type.type) {
        auto constructor_name = static_cast<std::string const*>(nullptr);
        auto arguments = static_cast<std::vector<syntax::ExpressionSyntax> const*>(nullptr);
        if (expression.kind == syntax::ExpressionKind::name) {
            constructor_name = &expression.text;
        } else if (expression.kind == syntax::ExpressionKind::call && expression.left != nullptr &&
                   expression.left->kind == syntax::ExpressionKind::name) {
            constructor_name = &expression.left->text;
            arguments = &expression.arguments;
        }
        if (constructor_name == nullptr) {
            return std::nullopt;
        }

        auto variant = std::find_if(
            choice->second.variants.begin(),
            choice->second.variants.end(),
            [&](LoweredChoiceVariant const& candidate) {
                return candidate.name == *constructor_name;
            }
        );
        auto argument_count = arguments == nullptr ? std::size_t {0} : arguments->size();
        if (variant == choice->second.variants.end() ||
            variant->payloads.size() != argument_count) {
            return std::nullopt;
        }
        if (choice->second.llvm_type_name == "i32") {
            return variant->payloads.empty()
                ? std::optional<LoweredExpression> {LoweredExpression {
                    .type = expected_type.type,
                    .value = std::to_string(variant->tag),
                    .signedness = expected_type.signedness,
                }}
                : std::nullopt;
        }

        constexpr auto payload_prefix = std::string_view {"{ i32, "};
        auto const& choice_type = choice->second.llvm_type_name;
        if (!choice_type.starts_with(payload_prefix) || !choice_type.ends_with(" }")) {
            return std::nullopt;
        }
        auto payload_field_type = choice_type.substr(
            payload_prefix.size(),
            choice_type.size() - payload_prefix.size() - 2
        );
        auto payload_value = std::string {"zeroinitializer"};
        if (!variant->payloads.empty()) {
            if (variant->payloads.size() == 1) {
                auto const& payload = variant->payloads.front();
                auto payload_type = lowered_type_for_source_type_name(payload.source_type_name, context);
                if (!payload_type.has_value() || payload_type->type != payload.llvm_type) {
                    return std::nullopt;
                }
                auto lowered_payload = lower_module_constant_expression(
                    arguments->front(),
                    *payload_type,
                    payload.source_type_name,
                    declarations,
                    context,
                    active_constants
                );
                if (!lowered_payload.has_value()) {
                    return std::nullopt;
                }
                payload_value = std::move(lowered_payload->value);
            } else {
                payload_value = "{ ";
                for (auto index = std::size_t {0}; index < variant->payloads.size(); ++index) {
                    auto const& payload = variant->payloads[index];
                    auto payload_type = lowered_type_for_source_type_name(
                        payload.source_type_name,
                        context
                    );
                    if (!payload_type.has_value() || payload_type->type != payload.llvm_type) {
                        return std::nullopt;
                    }
                    auto lowered_payload = lower_module_constant_expression(
                        (*arguments)[index],
                        *payload_type,
                        payload.source_type_name,
                        declarations,
                        context,
                        active_constants
                    );
                    if (!lowered_payload.has_value()) {
                        return std::nullopt;
                    }
                    if (index != 0) {
                        payload_value += ", ";
                    }
                    payload_value += lowered_payload->type;
                    payload_value += " ";
                    payload_value += lowered_payload->value;
                }
                payload_value += " }";
            }
            if (variant->lowered_payload_type != payload_field_type) {
                auto payload_bytes = encode_lowered_constant_bytes(
                    variant->lowered_payload_type,
                    payload_value,
                    context,
                    native_target_layout()
                );
                auto storage_type = parse_llvm_array_type(payload_field_type);
                if (!payload_bytes.has_value() || !storage_type.has_value() ||
                    storage_type->element_type != "i8" ||
                    payload_bytes->size() > storage_type->length) {
                    return std::nullopt;
                }
                payload_bytes->resize(storage_type->length, 0);
                payload_value = render_byte_array_constant(*payload_bytes);
            }
        }
        return LoweredExpression {
            .type = expected_type.type,
            .value = "{ i32 " + std::to_string(variant->tag) + ", " +
                payload_field_type + " " + payload_value + " }",
            .signedness = expected_type.signedness,
        };
    }

    auto maybe_payload_source_type = resolved_source_type_name.has_value()
        ? maybe_payload_source_type_name(*resolved_source_type_name)
        : std::nullopt;
    if (maybe_payload_source_type.has_value()) {
        auto resolved_payload_source_type = resolved_source_type_alias_name(
            *maybe_payload_source_type,
            context
        );
        if (resolved_payload_source_type == "Unit" && expected_type.type == "i1") {
            if (expression.kind == syntax::ExpressionKind::name && expression.text == "Empty") {
                return LoweredExpression {
                    .type = "i1",
                    .value = "0",
                    .signedness = IntegerSignedness::not_integer,
                };
            }
            if (expression.kind == syntax::ExpressionKind::call && expression.left != nullptr &&
                expression.left->kind == syntax::ExpressionKind::name &&
                expression.left->text == "Some" && expression.arguments.size() == 1 &&
                expression.arguments.front().kind == syntax::ExpressionKind::name &&
                expression.arguments.front().text == "unit") {
                return LoweredExpression {
                    .type = "i1",
                    .value = "1",
                    .signedness = IntegerSignedness::not_integer,
                };
            }
            return std::nullopt;
        }

        auto payload_type = lowered_type_for_source_type_name(*maybe_payload_source_type, context);
        auto maybe_llvm_type = payload_type.has_value()
            ? "{ i1, " + payload_type->type + " }"
            : std::string {};
        if (!payload_type.has_value() || maybe_llvm_type != expected_type.type) {
            return std::nullopt;
        }
        if (expression.kind == syntax::ExpressionKind::name && expression.text == "Empty") {
            return LoweredExpression {
                .type = expected_type.type,
                .value = "{ i1 0, " + payload_type->type + " zeroinitializer }",
                .signedness = expected_type.signedness,
            };
        }
        if (expression.kind != syntax::ExpressionKind::call || expression.left == nullptr ||
            expression.left->kind != syntax::ExpressionKind::name ||
            expression.left->text != "Some" || expression.arguments.size() != 1) {
            return std::nullopt;
        }
        auto payload = lower_module_constant_expression(
            expression.arguments.front(),
            *payload_type,
            *maybe_payload_source_type,
            declarations,
            context,
            active_constants
        );
        if (!payload.has_value()) {
            return std::nullopt;
        }
        return LoweredExpression {
            .type = expected_type.type,
            .value = "{ i1 1, " + payload->type + " " + payload->value + " }",
            .signedness = expected_type.signedness,
        };
    }

    auto array_type = parse_llvm_array_type(expected_type.type);
    if (!array_type.has_value()) {
        return lower_scalar_constant_expression(
            expression,
            expected_type,
            declarations,
            context,
            active_constants
        );
    }
    if (expression.kind != syntax::ExpressionKind::array_literal ||
        expression.arguments.size() != array_type->length) {
        return std::nullopt;
    }
    if (array_type->length == 0) {
        return LoweredExpression {
            .type = expected_type.type,
            .value = "zeroinitializer",
            .signedness = IntegerSignedness::not_integer,
        };
    }

    auto element_source_type_name = resolved_source_type_name.has_value()
        ? array_element_source_type_name(*resolved_source_type_name)
        : std::nullopt;
    if (!element_source_type_name.has_value()) {
        return std::nullopt;
    }
    auto element_type = lowered_type_for_source_type_name(*element_source_type_name, context);
    if (!element_type.has_value() || element_type->type != array_type->element_type) {
        return std::nullopt;
    }

    auto value = std::string {"["};
    for (auto index = std::size_t {0}; index < expression.arguments.size(); ++index) {
        auto element = lower_module_constant_expression(
            expression.arguments[index],
            *element_type,
            *element_source_type_name,
            declarations,
            context,
            active_constants
        );
        if (!element.has_value()) {
            return std::nullopt;
        }
        if (index != 0) {
            value += ", ";
        }
        value += element->type;
        value += " ";
        value += element->value;
    }
    value += "]";
    return LoweredExpression {
        .type = expected_type.type,
        .value = std::move(value),
        .signedness = IntegerSignedness::not_integer,
    };
}

void collect_module_constants(
    syntax::ModuleSyntax const& module,
    std::vector<semantics::ImportedConstantDeclaration> const& imported_constants,
    LoweringContext& context
) {
    auto materialized_imports = std::vector<syntax::ConstantSyntax> {};
    materialized_imports.reserve(imported_constants.size());
    for (auto const& imported : imported_constants) {
        auto materialized = semantics::materialize_imported_constant(imported);
        if (materialized.has_value()) {
            materialized_imports.push_back(std::move(*materialized));
        }
    }

    auto declarations = std::unordered_map<std::string, syntax::ConstantSyntax const*> {};
    for (auto const& constant : materialized_imports) {
        declarations.emplace(constant.name, &constant);
    }
    for (auto const& constant : module.constants) {
        declarations.emplace(constant.name, &constant);
    }
    auto active_constants = std::unordered_set<std::string> {};
    for (auto const& constant : materialized_imports) {
        auto lowered = lower_module_constant(constant.name, declarations, context, active_constants);
        if (lowered.has_value()) {
            context.constants.emplace(constant.name, std::move(*lowered));
        }
    }
    for (auto const& constant : module.constants) {
        auto lowered = lower_module_constant(constant.name, declarations, context, active_constants);
        if (lowered.has_value()) {
            context.constants.emplace(constant.name, std::move(*lowered));
        }
    }
}

auto iterable_element_source_type_name(std::string_view source_type_name) -> std::optional<std::string> {
    if (auto sequence = dynamic_sequence_source_type(source_type_name)) {
        return sequence->element_source_type_name;
    }
    return array_element_source_type_name(source_type_name);
}

auto iterable_element_source_type(syntax::TypeSyntax const& source_type)
    -> std::optional<syntax::TypeSyntax> {
    auto const expected_argument_count = source_type.name == "Array" ? std::size_t {2} : std::size_t {1};
    if ((source_type.name != "Array" && source_type.name != "DynamicArray" &&
         source_type.name != "View") ||
        source_type.generic_arguments.size() != expected_argument_count) {
        return std::nullopt;
    }
    return source_type.generic_arguments.front();
}

auto generic_parameter_set(syntax::RecordSyntax const& record) -> std::unordered_set<std::string> {
    auto parameters = std::unordered_set<std::string> {};
    for (auto const& parameter : record.generic_parameters) {
        parameters.insert(parameter);
    }
    return parameters;
}

auto generic_parameter_set(syntax::ChoiceSyntax const& choice) -> std::unordered_set<std::string> {
    auto parameters = std::unordered_set<std::string> {};
    for (auto const& parameter : choice.generic_parameters) {
        parameters.insert(parameter);
    }
    return parameters;
}

auto generic_parameter_set(std::vector<std::string> const& generic_parameters) -> std::unordered_set<std::string> {
    auto parameters = std::unordered_set<std::string> {};
    for (auto const& parameter : generic_parameters) {
        parameters.insert(parameter);
    }
    return parameters;
}

auto contains_generic_parameter_reference(
    syntax::TypeSyntax const& type,
    std::unordered_set<std::string> const& generic_parameters
) -> bool {
    if (type.generic_arguments.empty()) {
        return generic_parameters.contains(type.name);
    }
    return std::ranges::any_of(
        type.generic_arguments,
        [&](syntax::TypeSyntax const& argument) {
            return contains_generic_parameter_reference(argument, generic_parameters);
        }
    );
}

auto unify_constructor_type(
    syntax::TypeSyntax const& pattern,
    syntax::TypeSyntax const& actual,
    std::unordered_set<std::string> const& generic_parameters,
    std::unordered_map<std::string, syntax::TypeSyntax>& substitutions
) -> bool {
    if (pattern.generic_arguments.empty() && generic_parameters.contains(pattern.name)) {
        auto existing = substitutions.find(pattern.name);
        if (existing == substitutions.end()) {
            substitutions.emplace(pattern.name, actual);
            return true;
        }
        return render_source_type_name(existing->second) == render_source_type_name(actual);
    }

    if (pattern.name != actual.name || pattern.generic_arguments.size() != actual.generic_arguments.size()) {
        return false;
    }
    for (auto index = std::size_t {0}; index < pattern.generic_arguments.size(); ++index) {
        if (!unify_constructor_type(
                pattern.generic_arguments[index],
                actual.generic_arguments[index],
                generic_parameters,
                substitutions
            )) {
            return false;
        }
    }
    return true;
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
    cloned.nested_statements.reserve(expression.nested_statements.size());
    for (auto const& statement : expression.nested_statements) {
        cloned.nested_statements.push_back(std::make_unique<syntax::StatementSyntax>(clone_statement(*statement)));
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

auto clone_switch_case(syntax::SwitchCaseSyntax const& switch_case) -> syntax::SwitchCaseSyntax {
    auto cloned = syntax::SwitchCaseSyntax {
        .is_default = switch_case.is_default,
        .pattern = clone_expression(switch_case.pattern),
    };
    cloned.statements.reserve(switch_case.statements.size());
    for (auto const& statement : switch_case.statements) {
        cloned.statements.push_back(std::make_unique<syntax::StatementSyntax>(clone_statement(*statement)));
    }
    return cloned;
}

auto clone_statement(syntax::StatementSyntax const& statement) -> syntax::StatementSyntax {
    auto cloned = syntax::StatementSyntax {
        .kind = statement.kind,
        .line = statement.line,
        .valid = statement.valid,
        .name = statement.name,
        .annotated_type = statement.annotated_type,
        .assignment_target = clone_expression(statement.assignment_target),
        .assignment_operator = statement.assignment_operator,
        .expression = clone_expression(statement.expression),
    };
    cloned.nested_statements.reserve(statement.nested_statements.size());
    for (auto const& nested_statement : statement.nested_statements) {
        cloned.nested_statements.push_back(clone_statement(nested_statement));
    }
    cloned.alternate_statements.reserve(statement.alternate_statements.size());
    for (auto const& alternate_statement : statement.alternate_statements) {
        cloned.alternate_statements.push_back(clone_statement(alternate_statement));
    }
    cloned.switch_cases.reserve(statement.switch_cases.size());
    for (auto const& switch_case : statement.switch_cases) {
        cloned.switch_cases.push_back(clone_switch_case(switch_case));
    }
    return cloned;
}

auto clone_function(syntax::FunctionSyntax const& function) -> syntax::FunctionSyntax {
    auto cloned = syntax::FunctionSyntax {
        .visibility = function.visibility,
        .line = function.line,
        .is_async = function.is_async,
        .is_unsafe = function.is_unsafe,
        .has_exclusive_receiver_parameter = function.has_exclusive_receiver_parameter,
        .has_shared_receiver_parameter = function.has_shared_receiver_parameter,
        .name = function.name,
        .generic_parameters = function.generic_parameters,
        .parameters = function.parameters,
        .return_type = function.return_type,
        .where_constraints = function.where_constraints,
    };
    cloned.body_statements.reserve(function.body_statements.size());
    for (auto const& statement : function.body_statements) {
        cloned.body_statements.push_back(clone_statement(statement));
    }
    return cloned;
}

auto sanitized_specialization_part(std::string source_type_name) -> std::string {
    for (auto& character : source_type_name) {
        if (!std::isalnum(static_cast<unsigned char>(character))) {
            character = '_';
        }
    }
    return source_type_name;
}

auto specialized_function_symbol_name(
    syntax::FunctionSyntax const& function,
    std::unordered_map<std::string, syntax::TypeSyntax> const& substitutions
) -> std::string {
    auto symbol = function.name;
    for (auto const& generic_parameter : function.generic_parameters) {
        auto substitution = substitutions.find(generic_parameter);
        if (substitution == substitutions.end()) {
            return function.name;
        }
        symbol += "__";
        symbol += sanitized_specialization_part(render_source_type_name(substitution->second));
    }
    return symbol;
}

auto specialized_method_symbol_name(
    std::string_view receiver_type_name,
    syntax::FunctionSyntax const& method,
    std::vector<std::string> const& generic_parameters,
    std::unordered_map<std::string, syntax::TypeSyntax> const& substitutions
) -> std::string {
    auto method_name = method.name;
    for (auto const& generic_parameter : generic_parameters) {
        auto substitution = substitutions.find(generic_parameter);
        if (substitution == substitutions.end()) {
            return lowered_method_symbol_name(receiver_type_name, method.name);
        }
        method_name += "__";
        method_name += sanitized_specialization_part(render_source_type_name(substitution->second));
    }
    return lowered_method_symbol_name(receiver_type_name, method_name);
}

void append_unique_generic_parameter(std::vector<std::string>& parameters, std::string const& parameter) {
    if (!parameter.empty() && !std::ranges::contains(parameters, parameter)) {
        parameters.push_back(parameter);
    }
}

auto receiver_pattern_generic_parameters(
    syntax::TypeSyntax const& receiver_type,
    syntax::ModuleSyntax const& module
) -> std::vector<std::string> {
    if (receiver_type.name == "DynamicArray" && receiver_type.generic_arguments.size() == 1) {
        auto const& argument = receiver_type.generic_arguments.front();
        if (argument.generic_arguments.empty()) {
            return {argument.name};
        }
    }

    auto record = std::ranges::find_if(
        module.records,
        [&](syntax::RecordSyntax const& candidate) {
            return candidate.name == receiver_type.name;
        }
    );
    if (record == module.records.end() ||
        record->generic_parameters.size() != receiver_type.generic_arguments.size()) {
        return {};
    }

    auto parameters = std::vector<std::string> {};
    for (auto index = std::size_t {0}; index < receiver_type.generic_arguments.size(); ++index) {
        auto const& argument = receiver_type.generic_arguments[index];
        if (!argument.generic_arguments.empty() || argument.name != record->generic_parameters[index]) {
            continue;
        }
        append_unique_generic_parameter(parameters, argument.name);
    }
    return parameters;
}

auto generic_method_parameters(
    syntax::TypeSyntax const& receiver_type,
    syntax::FunctionSyntax const& method,
    syntax::ModuleSyntax const& module
) -> std::vector<std::string> {
    auto parameters = method.generic_parameters;
    for (auto const& parameter : receiver_pattern_generic_parameters(receiver_type, module)) {
        append_unique_generic_parameter(parameters, parameter);
    }
    return parameters;
}

void record_dynamic_array_descriptor_parameter_types(
    syntax::FunctionSyntax const& function,
    LoweredFunctionSignature& signature,
    bool allow_owned_element_descriptors = false
) {
    for (auto index = std::size_t {0}; index < function.parameters.size(); ++index) {
        if (index >= signature.parameter_types.size()) {
            continue;
        }
        if (function.parameters[index].name == "this" && signature.parameter_types[index] == "ptr") {
            continue;
        }
        auto source_type_name = render_source_type_name(function.parameters[index].type);
        auto sequence = dynamic_sequence_source_type(source_type_name);
        if (!sequence.has_value() ||
            sequence->kind != DynamicSequenceKind::dynamic_array) {
            continue;
        }
        if (function.parameters[index].name == "this") {
            signature.parameter_types[index] = std::string {dynamic_array_descriptor_llvm_type()};
            signature.parameter_signedness[index] = IntegerSignedness::not_integer;
            continue;
        }
        if (!allow_owned_element_descriptors &&
            !is_scalar_or_nonowning_source_type(sequence->element_source_type_name)) {
            continue;
        }
        if (index < signature.parameter_source_type_names.size()) {
            signature.parameter_source_type_names[index] = std::move(source_type_name);
        }
        signature.parameter_types[index] = std::string {dynamic_array_descriptor_llvm_type()};
        signature.parameter_signedness[index] = IntegerSignedness::not_integer;
    }
}

auto specialized_function_copy(
    syntax::FunctionSyntax const& function,
    std::unordered_map<std::string, syntax::TypeSyntax> const& substitutions
) -> syntax::FunctionSyntax {
    auto specialized = clone_function(function);
    specialized.name = specialized_function_symbol_name(function, substitutions);
    specialized.generic_parameters.clear();
    specialized.return_type = substitute_type(specialized.return_type, substitutions);
    for (auto& parameter : specialized.parameters) {
        parameter.type = substitute_type(parameter.type, substitutions);
    }
    return specialized;
}

auto canonicalize_specialization_type(
    syntax::TypeSyntax type,
    std::vector<semantics::ImportedTypeDeclarationMetadata> const& imported_types,
    syntax::ModuleSyntax const& module,
    semantics::GenericSpecializationTypeIdentity& identity
) -> syntax::TypeSyntax {
    auto declaration = std::ranges::find_if(
        imported_types,
        [&](semantics::ImportedTypeDeclarationMetadata const& candidate) {
            return candidate.local_name == type.name;
        }
    );
    if (declaration != imported_types.end()) {
        identity.package_name = declaration->package_name;
        identity.declaration_name = declaration->declaration_name;
        type.name = declaration->declaration_name;
    } else {
        identity.declaration_name = type.name;
        auto const is_local_type = std::ranges::any_of(
            module.type_aliases,
            [&](syntax::TypeAliasSyntax const& candidate) { return candidate.name == type.name; }
        ) || std::ranges::any_of(
            module.records,
            [&](syntax::RecordSyntax const& candidate) { return candidate.name == type.name; }
        ) || std::ranges::any_of(
            module.choices,
            [&](syntax::ChoiceSyntax const& candidate) { return candidate.name == type.name; }
        );
        if (is_local_type) {
            identity.package_name = module.package_name;
        }
    }
    identity.generic_arguments.resize(type.generic_arguments.size());
    for (auto index = std::size_t {0}; index < type.generic_arguments.size(); ++index) {
        type.generic_arguments[index] = canonicalize_specialization_type(
            std::move(type.generic_arguments[index]),
            imported_types,
            module,
            identity.generic_arguments[index]
        );
    }
    return type;
}

auto specialization_identity_text(
    semantics::GenericSpecializationTypeIdentity const& identity,
    std::string_view target_package
) -> std::string {
    auto text = identity.package_name.empty() || identity.package_name == target_package
        ? identity.declaration_name
        : identity.package_name + "." + identity.declaration_name;
    if (identity.generic_arguments.empty()) {
        return text;
    }
    text += '<';
    for (auto index = std::size_t {0}; index < identity.generic_arguments.size(); ++index) {
        if (index > 0) {
            text += ',';
        }
        text += specialization_identity_text(identity.generic_arguments[index], target_package);
    }
    text += '>';
    return text;
}

auto default_specialization_identity(syntax::TypeSyntax const& type)
    -> semantics::GenericSpecializationTypeIdentity {
    auto identity = semantics::GenericSpecializationTypeIdentity {.declaration_name = type.name};
    for (auto const& argument : type.generic_arguments) {
        identity.generic_arguments.push_back(default_specialization_identity(argument));
    }
    return identity;
}

auto request_type_identity(
    semantics::GenericFunctionSpecializationRequest const& request,
    std::size_t index
) -> semantics::GenericSpecializationTypeIdentity {
    return index < request.type_identities.size()
        ? request.type_identities[index]
        : default_specialization_identity(request.type_arguments[index]);
}

auto specialization_type_suffix(semantics::GenericFunctionSpecializationRequest const& request) -> std::string {
    auto suffix = std::string {};
    for (auto index = std::size_t {0}; index < request.type_arguments.size(); ++index) {
        suffix += "__";
        suffix += sanitized_specialization_part(
            specialization_identity_text(request_type_identity(request, index), request.package_name)
        );
    }
    return suffix;
}

auto localize_requested_specialization_type(
    syntax::TypeSyntax type,
    semantics::GenericSpecializationTypeIdentity const& identity,
    syntax::ModuleSyntax const& module,
    std::vector<semantics::ImportedTypeDeclarationMetadata> const& imported_types
) -> std::optional<syntax::TypeSyntax> {
    if (identity.package_name.empty() || identity.package_name == module.package_name) {
        type.name = identity.declaration_name;
    } else {
        auto declaration = std::ranges::find_if(
            imported_types,
            [&](semantics::ImportedTypeDeclarationMetadata const& candidate) {
                return candidate.package_name == identity.package_name &&
                    candidate.declaration_name == identity.declaration_name;
            }
        );
        if (declaration == imported_types.end()) {
            return std::nullopt;
        }
        if (declaration->lowering_alias_target.has_value() &&
            identity.generic_arguments.empty() && type.generic_arguments.empty()) {
            return declaration->lowering_alias_target;
        }
        type.name = declaration->local_name;
    }
    if (type.generic_arguments.size() != identity.generic_arguments.size()) {
        return std::nullopt;
    }
    for (auto index = std::size_t {0}; index < type.generic_arguments.size(); ++index) {
        auto localized = localize_requested_specialization_type(
            std::move(type.generic_arguments[index]),
            identity.generic_arguments[index],
            module,
            imported_types
        );
        if (!localized.has_value()) {
            return std::nullopt;
        }
        type.generic_arguments[index] = std::move(*localized);
    }
    return type;
}

auto specialization_request_for_imported_function(
    semantics::SemanticFunctionSummary const& imported_function,
    syntax::FunctionSyntax const& specialization,
    std::vector<semantics::ImportedTypeDeclarationMetadata> const& imported_types,
    syntax::ModuleSyntax const& module
) -> std::optional<semantics::GenericFunctionSpecializationRequest> {
    if (imported_function.parameters.size() != specialization.parameters.size()) {
        return std::nullopt;
    }

    auto const generic_parameters = generic_parameter_set(imported_function.generic_parameters);
    auto substitutions = std::unordered_map<std::string, syntax::TypeSyntax> {};
    for (auto index = std::size_t {0}; index < imported_function.parameters.size(); ++index) {
        if (!unify_constructor_type(
                parse_source_type_name(imported_function.parameters[index].type_name),
                specialization.parameters[index].type,
                generic_parameters,
                substitutions
            )) {
            return std::nullopt;
        }
    }

    auto request = semantics::GenericFunctionSpecializationRequest {
        .package_name = imported_function.source_package_name,
        .declaration_name = imported_function.source_declaration_name,
    };
    request.type_arguments.reserve(imported_function.generic_parameters.size());
    request.type_identities.reserve(imported_function.generic_parameters.size());
    for (auto const& generic_parameter : imported_function.generic_parameters) {
        auto substitution = substitutions.find(generic_parameter);
        if (substitution == substitutions.end()) {
            return std::nullopt;
        }
        auto identity = semantics::GenericSpecializationTypeIdentity {};
        request.type_arguments.push_back(canonicalize_specialization_type(
            substitution->second, imported_types, module, identity
        ));
        request.type_identities.push_back(std::move(identity));
    }
    return request;
}

auto same_specialization_request(
    semantics::GenericFunctionSpecializationRequest const& left,
    semantics::GenericFunctionSpecializationRequest const& right
) -> bool {
    if (left.package_name != right.package_name ||
        left.declaration_name != right.declaration_name ||
        left.type_arguments.size() != right.type_arguments.size()) {
        return false;
    }
    for (auto index = std::size_t {0}; index < left.type_arguments.size(); ++index) {
        if (request_type_identity(left, index) != request_type_identity(right, index)) {
            return false;
        }
    }
    return true;
}

void append_requested_generic_function_specializations(
    syntax::ModuleSyntax const& module,
    std::vector<semantics::GenericFunctionSpecializationRequest> const& requests,
    std::vector<semantics::ImportedTypeDeclarationMetadata> const& imported_types,
    std::vector<std::shared_ptr<syntax::FunctionSyntax>>& specializations,
    diagnostics::DiagnosticBag& diagnostics
) {
    for (auto const& request : requests) {
        if (request.package_name != module.package_name) {
            continue;
        }
        auto function = std::ranges::find_if(
            module.functions,
            [&](syntax::FunctionSyntax const& candidate) {
                return candidate.name == request.declaration_name;
            }
        );
        if (function == module.functions.end()) {
            diagnostics.error(
                1,
                "generic specialization request names unknown function '" + request.declaration_name + "'"
            );
            continue;
        }
        if (function->visibility != syntax::Visibility::public_visibility) {
            diagnostics.error(
                function->line,
                "generic specialization request names non-public function '" + request.declaration_name + "'"
            );
            continue;
        }
        if (function->generic_parameters.empty()) {
            diagnostics.error(
                function->line,
                "generic specialization request names non-generic function '" + request.declaration_name + "'"
            );
            continue;
        }
        if (function->generic_parameters.size() != request.type_arguments.size()) {
            diagnostics.error(
                function->line,
                "generic specialization request for '" + request.declaration_name +
                    "' has the wrong number of type arguments"
            );
            continue;
        }

        auto substitutions = std::unordered_map<std::string, syntax::TypeSyntax> {};
        auto can_localize = true;
        for (auto index = std::size_t {0}; index < function->generic_parameters.size(); ++index) {
            auto localized = localize_requested_specialization_type(
                request.type_arguments[index],
                request_type_identity(request, index),
                module,
                imported_types
            );
            if (!localized.has_value()) {
                diagnostics.error(
                    function->line,
                    "generic specialization request for '" + request.declaration_name +
                        "' uses a type that is unavailable through explicit producer inputs"
                );
                can_localize = false;
                break;
            }
            substitutions.emplace(function->generic_parameters[index], std::move(*localized));
        }
        if (!can_localize) {
            continue;
        }
        auto specialization = specialized_function_copy(*function, substitutions);
        if (request.type_identities.size() == request.type_arguments.size()) {
            specialization.name = function->name + specialization_type_suffix(request);
        }
        auto const already_recorded = std::ranges::any_of(
            specializations,
            [&](std::shared_ptr<syntax::FunctionSyntax> const& existing) {
                return existing->name == specialization.name;
            }
        );
        if (!already_recorded) {
            specializations.push_back(
                std::make_shared<syntax::FunctionSyntax>(std::move(specialization))
            );
        }
    }
}

auto specialized_method_copy(
    syntax::FunctionSyntax const& method,
    syntax::TypeSyntax const& concrete_receiver_type,
    std::unordered_map<std::string, syntax::TypeSyntax> const& substitutions
) -> syntax::FunctionSyntax {
    auto specialized = clone_function(method);
    specialized.generic_parameters.clear();
    specialized.return_type = substitute_type(specialized.return_type, substitutions);
    for (auto& parameter : specialized.parameters) {
        if (parameter.name == "this" && is_receiver_self_type(parameter.type)) {
            if (parameter.type.name == "exclusive.This") {
                specialized.has_exclusive_receiver_parameter = true;
            } else if (parameter.type.name == "shared.This") {
                specialized.has_shared_receiver_parameter = true;
            }
            parameter.type = concrete_receiver_type;
        } else {
            parameter.type = substitute_type(parameter.type, substitutions);
        }
    }
    return specialized;
}

void collect_generic_calls_from_expression(
    syntax::ExpressionSyntax const& expression,
    syntax::ModuleSyntax const& module,
    std::unordered_map<std::string, syntax::FunctionSyntax const*> const& generic_functions,
    LoweringContext const& context,
    std::unordered_map<std::string, std::string> const& local_source_types,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& concrete_records,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::vector<std::shared_ptr<syntax::FunctionSyntax>>& specializations
) {
    if (expression.kind == syntax::ExpressionKind::call &&
        expression.left != nullptr &&
        expression.left->kind == syntax::ExpressionKind::name) {
        auto function = generic_functions.find(expression.left->text);
        if (function != generic_functions.end()) {
            auto resolver = GenericCallSourceResolver {
                .module = &module,
                .generic_functions = &generic_functions,
                .functions = &context.functions,
                .local_source_types = &local_source_types,
                .concrete_records = &concrete_records,
                .generic_records = &generic_records,
                .lowering_context = &context,
            };
            if (auto substitutions =
                    bind_generic_function_call_substitutions(
                        *function->second,
                        expression,
                        resolver
                    )) {
                auto specialization = specialized_function_copy(*function->second, *substitutions);
                auto already_recorded = std::ranges::any_of(
                    specializations,
                    [&](std::shared_ptr<syntax::FunctionSyntax> const& existing) {
                        return existing->name == specialization.name;
                    }
                );
                if (!already_recorded) {
                    specializations.push_back(
                        std::make_shared<syntax::FunctionSyntax>(std::move(specialization))
                    );
                }
            }
        }
    }

    for (auto const& argument : expression.arguments) {
        collect_generic_calls_from_expression(
            argument,
            module,
            generic_functions,
            context,
            local_source_types,
            concrete_records,
            generic_records,
            specializations
        );
    }
    auto nested_source_types = local_source_types;
    for (auto const& nested_statement : expression.nested_statements) {
        collect_generic_calls_from_statement(
            *nested_statement,
            module,
            generic_functions,
            context,
            nested_source_types,
            concrete_records,
            generic_records,
            specializations
        );
    }
    if (expression.left != nullptr) {
        collect_generic_calls_from_expression(
            *expression.left,
            module,
            generic_functions,
            context,
            local_source_types,
            concrete_records,
            generic_records,
            specializations
        );
    }
    if (expression.right != nullptr) {
        collect_generic_calls_from_expression(
            *expression.right,
            module,
            generic_functions,
            context,
            local_source_types,
            concrete_records,
            generic_records,
            specializations
        );
    }
    if (expression.alternate != nullptr) {
        collect_generic_calls_from_expression(
            *expression.alternate,
            module,
            generic_functions,
            context,
            local_source_types,
            concrete_records,
            generic_records,
            specializations
        );
    }
}

void collect_generic_calls_from_statement(
    syntax::StatementSyntax const& statement,
    syntax::ModuleSyntax const& module,
    std::unordered_map<std::string, syntax::FunctionSyntax const*> const& generic_functions,
    LoweringContext const& context,
    std::unordered_map<std::string, std::string>& local_source_types,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& concrete_records,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::vector<std::shared_ptr<syntax::FunctionSyntax>>& specializations
) {
    if ((statement.kind == syntax::StatementKind::let_binding ||
         statement.kind == syntax::StatementKind::var_binding) &&
        !statement.name.empty()) {
        if (!statement.annotated_type.name.empty()) {
            local_source_types[statement.name] = render_source_type_name(statement.annotated_type);
        } else {
            auto resolver = GenericCallSourceResolver {
                .module = &module,
                .generic_functions = &generic_functions,
                .functions = &context.functions,
                .local_source_types = &local_source_types,
                .concrete_records = &concrete_records,
                .generic_records = &generic_records,
                .lowering_context = &context,
            };
            auto inferred_source_type = source_type_name_for_generic_call_argument(
                statement.expression,
                resolver
            );
            if (!inferred_source_type.has_value()) {
                inferred_source_type = method_call_source_type(statement.expression, module, resolver);
            }
            if (inferred_source_type.has_value()) {
                local_source_types[statement.name] = std::move(*inferred_source_type);
            }
        }
    }
    collect_generic_calls_from_expression(
        statement.assignment_target,
        module,
        generic_functions,
        context,
        local_source_types,
        concrete_records,
        generic_records,
        specializations
    );
    collect_generic_calls_from_expression(
        statement.expression,
        module,
        generic_functions,
        context,
        local_source_types,
        concrete_records,
        generic_records,
        specializations
    );
    auto nested_source_types = local_source_types;
    if (statement.kind == syntax::StatementKind::for_statement && !statement.name.empty()) {
        auto resolver = GenericCallSourceResolver {
            .module = &module,
            .generic_functions = &generic_functions,
            .functions = &context.functions,
            .local_source_types = &local_source_types,
            .concrete_records = &concrete_records,
            .generic_records = &generic_records,
            .lowering_context = &context,
        };
        auto iterable_source_type =
            source_type_name_for_generic_call_argument(statement.expression, resolver);
        if (!iterable_source_type.has_value() &&
            statement.expression.kind == syntax::ExpressionKind::call &&
            statement.expression.left != nullptr &&
            statement.expression.left->kind == syntax::ExpressionKind::name) {
            auto source_function = std::ranges::find_if(
                module.functions,
                [&](syntax::FunctionSyntax const& function) {
                    return function.name == statement.expression.left->text &&
                        function.parameters.size() == statement.expression.arguments.size();
                }
            );
            if (source_function != module.functions.end()) {
                iterable_source_type = render_source_type_name(source_function->return_type);
            }
        }
        if (!iterable_source_type.has_value()) {
            iterable_source_type = method_call_source_type(statement.expression, module, resolver);
        }
        if (iterable_source_type.has_value()) {
            if (auto element_source_type = iterable_element_source_type_name(*iterable_source_type)) {
                nested_source_types[statement.name] = std::move(*element_source_type);
            }
        }
    }
    for (auto const& nested_statement : statement.nested_statements) {
        collect_generic_calls_from_statement(
            nested_statement,
            module,
            generic_functions,
            context,
            nested_source_types,
            concrete_records,
            generic_records,
            specializations
        );
    }
    auto alternate_source_types = local_source_types;
    for (auto const& alternate_statement : statement.alternate_statements) {
        collect_generic_calls_from_statement(
            alternate_statement,
            module,
            generic_functions,
            context,
            alternate_source_types,
            concrete_records,
            generic_records,
            specializations
        );
    }
    for (auto const& switch_case : statement.switch_cases) {
        collect_generic_calls_from_expression(
            switch_case.pattern,
            module,
            generic_functions,
            context,
            local_source_types,
            concrete_records,
            generic_records,
            specializations
        );
        auto case_source_types = local_source_types;
        seed_choice_case_payload_source_types(switch_case, module.choices, case_source_types);
        for (auto const& case_statement : switch_case.statements) {
            collect_generic_calls_from_statement(
                *case_statement,
                module,
                generic_functions,
                context,
                case_source_types,
                concrete_records,
                generic_records,
                specializations
            );
        }
    }
}

auto method_call_source_type(
    syntax::ExpressionSyntax const& expression,
    syntax::ModuleSyntax const& module,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::string> {
    if (expression.kind != syntax::ExpressionKind::call ||
        expression.left == nullptr ||
        expression.left->kind != syntax::ExpressionKind::member_access ||
        expression.left->left == nullptr) {
        return std::nullopt;
    }

    auto receiver_source_type =
        source_type_name_for_generic_call_argument(*expression.left->left, resolver);
    if (!receiver_source_type.has_value()) {
        return std::nullopt;
    }

    auto result = std::optional<std::string> {};
    auto ambiguous = false;
    auto inspect_methods = [&](syntax::TypeSyntax const& receiver_type, auto const& methods) {
        if (ambiguous) {
            return;
        }
        for (auto const& method : methods) {
            if (method.name != expression.left->text ||
                method.parameters.empty() ||
                method.parameters.front().name != "this" ||
                method.parameters.size() != expression.arguments.size() + 1) {
                continue;
            }

            auto generic_parameters = generic_method_parameters(receiver_type, method, module);
            auto return_source_type = std::optional<std::string> {};
            if (generic_parameters.empty()) {
                if (render_source_type_name(receiver_type) != *receiver_source_type) {
                    continue;
                }
                auto arguments_match = true;
                for (auto index = std::size_t {0}; index < expression.arguments.size(); ++index) {
                    auto argument_source_type =
                        source_type_name_for_generic_call_argument(expression.arguments[index], resolver);
                    if (!argument_source_type.has_value() ||
                        *argument_source_type != render_source_type_name(method.parameters[index + 1].type)) {
                        arguments_match = false;
                        break;
                    }
                }
                if (!arguments_match) {
                    continue;
                }
                return_source_type = render_source_type_name(method.return_type);
            } else {
                auto substitutions = bind_generic_method_call_substitutions(
                    receiver_type,
                    method,
                    expression,
                    resolver
                );
                if (!substitutions.has_value() ||
                    std::ranges::any_of(
                        generic_parameters,
                        [&](std::string const& parameter) {
                            return !substitutions->contains(parameter);
                        }
                    )) {
                    continue;
                }
                auto concrete_receiver_type = substitute_type(receiver_type, *substitutions);
                if (render_source_type_name(concrete_receiver_type) != *receiver_source_type) {
                    continue;
                }
                return_source_type =
                    render_source_type_name(substitute_type(method.return_type, *substitutions));
            }

            if (result.has_value()) {
                result.reset();
                ambiguous = true;
                return;
            }
            result = std::move(*return_source_type);
        }
    };

    for (auto const& implementation : module.implementations) {
        inspect_methods(implementation.receiver_type, implementation.methods);
    }
    for (auto const& extension : module.extensions) {
        inspect_methods(extension.receiver_type, extension.methods);
    }
    return ambiguous ? std::nullopt : result;
}

auto collect_generic_function_specializations(
    syntax::ModuleSyntax const& module,
    semantics::SemanticModuleSummary const& semantic_module,
    LoweringContext const& context
) -> std::vector<std::shared_ptr<syntax::FunctionSyntax>> {
    auto generic_functions = std::unordered_map<std::string, syntax::FunctionSyntax const*> {};
    for (auto const& function : module.functions) {
        if (!function.generic_parameters.empty()) {
            generic_functions.emplace(function.name, &function);
        }
    }
    auto imported_generic_functions = std::vector<syntax::FunctionSyntax> {};
    imported_generic_functions.reserve(semantic_module.functions.size());
    for (auto const& function : semantic_module.functions) {
        if (function.kind != semantics::SemanticFunctionKind::imported_source_function ||
            function.generic_parameters.empty()) {
            continue;
        }
        auto parameters = std::vector<syntax::ParameterSyntax> {};
        parameters.reserve(function.parameters.size());
        for (auto const& parameter : function.parameters) {
            parameters.push_back(syntax::ParameterSyntax {
                .name = parameter.name,
                .type = parse_source_type_name(parameter.type_name),
            });
        }
        imported_generic_functions.push_back(syntax::FunctionSyntax {
            .visibility = syntax::Visibility::public_visibility,
            .name = function.name,
            .generic_parameters = function.generic_parameters,
            .parameters = std::move(parameters),
            .return_type = parse_source_type_name(function.return_type_name),
        });
    }
    for (auto const& function : imported_generic_functions) {
        generic_functions.emplace(function.name, &function);
    }
    if (generic_functions.empty()) {
        return {};
    }
    auto generic_records = std::unordered_map<std::string, syntax::RecordSyntax const*> {};
    auto concrete_records = std::unordered_map<std::string, syntax::RecordSyntax const*> {};
    for (auto const& record : module.records) {
        if (!record.generic_parameters.empty()) {
            generic_records.emplace(record.name, &record);
        } else {
            concrete_records.emplace(record.name, &record);
        }
    }

    auto specializations = std::vector<std::shared_ptr<syntax::FunctionSyntax>> {};
    for (auto const& function : module.functions) {
        auto local_source_types = std::unordered_map<std::string, std::string> {};
        for (auto const& parameter : function.parameters) {
            local_source_types[parameter.name] = render_source_type_name(parameter.type);
        }
        for (auto const& statement : function.body_statements) {
            collect_generic_calls_from_statement(
                statement,
                module,
                generic_functions,
                context,
                local_source_types,
                concrete_records,
                generic_records,
                specializations
            );
        }
    }
    return specializations;
}

void seed_choice_case_payload_source_types(
    syntax::SwitchCaseSyntax const& switch_case,
    std::vector<syntax::ChoiceSyntax> const& choices,
    std::unordered_map<std::string, std::string>& local_source_types
) {
    if (switch_case.pattern.kind != syntax::ExpressionKind::call ||
        switch_case.pattern.left == nullptr ||
        switch_case.pattern.left->kind != syntax::ExpressionKind::name) {
        return;
    }

    for (auto const& choice : choices) {
        for (auto const& variant : choice.variants) {
            if (variant.name != switch_case.pattern.left->text ||
                variant.payloads.size() != switch_case.pattern.arguments.size()) {
                continue;
            }
            for (auto index = std::size_t {0}; index < switch_case.pattern.arguments.size(); ++index) {
                auto const& argument = switch_case.pattern.arguments[index];
                if (argument.kind == syntax::ExpressionKind::name &&
                    !variant.payloads[index].type.name.empty()) {
                    local_source_types[argument.text] = render_source_type_name(variant.payloads[index].type);
                }
            }
            return;
        }
    }
}

void seed_choice_case_payload_source_types(
    syntax::SwitchCaseSyntax const& switch_case,
    std::vector<syntax::ChoiceSyntax> const& choices,
    std::unordered_map<std::string, syntax::TypeSyntax>& local_source_types
) {
    if (switch_case.pattern.kind != syntax::ExpressionKind::call ||
        switch_case.pattern.left == nullptr ||
        switch_case.pattern.left->kind != syntax::ExpressionKind::name) {
        return;
    }

    for (auto const& choice : choices) {
        for (auto const& variant : choice.variants) {
            if (variant.name != switch_case.pattern.left->text ||
                variant.payloads.size() != switch_case.pattern.arguments.size()) {
                continue;
            }
            for (auto index = std::size_t {0}; index < switch_case.pattern.arguments.size(); ++index) {
                auto const& argument = switch_case.pattern.arguments[index];
                if (argument.kind == syntax::ExpressionKind::name &&
                    !variant.payloads[index].type.name.empty()) {
                    local_source_types[argument.text] = variant.payloads[index].type;
                }
            }
            return;
        }
    }
}

void collect_generic_method_calls_from_expression(
    syntax::ExpressionSyntax const& expression,
    std::vector<GenericMethodCandidate> const& generic_methods,
    syntax::ModuleSyntax const& module,
    std::unordered_map<std::string, syntax::FunctionSyntax const*> const& generic_functions,
    std::unordered_map<std::string, LoweredFunctionSignature> const& functions,
    std::unordered_map<std::string, std::string> const& local_source_types,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& concrete_records,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::unordered_set<std::string> const& record_names,
    std::vector<GenericMethodSpecialization>& specializations
) {
    if (expression.kind == syntax::ExpressionKind::call &&
        expression.left != nullptr &&
        expression.left->kind == syntax::ExpressionKind::member_access &&
        expression.left->left != nullptr) {
        auto resolver = GenericCallSourceResolver {
            .module = &module,
            .generic_functions = &generic_functions,
            .functions = &functions,
            .local_source_types = &local_source_types,
            .concrete_records = &concrete_records,
            .record_names = &record_names,
        };
        auto actual_receiver_type = source_type_name_for_generic_method_collection_expression(
            *expression.left->left,
            generic_methods,
            resolver
        );
        if (actual_receiver_type.has_value()) {
            for (auto const& candidate : generic_methods) {
                if (candidate.receiver_type == nullptr ||
                    candidate.method == nullptr ||
                    candidate.generic_parameters.empty() ||
                    candidate.method->name != expression.left->text) {
                    continue;
                }
                auto substitutions = generic_method_collection_substitutions(
                    candidate,
                    expression,
                    generic_methods,
                    resolver
                );
                if (!substitutions.has_value()) {
                    continue;
                }
                auto concrete_receiver_type = substitute_type(*candidate.receiver_type, *substitutions);
                auto concrete_receiver_type_name = render_source_type_name(concrete_receiver_type);
                if (concrete_receiver_type_name != *actual_receiver_type) {
                    continue;
                }
                auto specialized = specialized_method_copy(*candidate.method, concrete_receiver_type, *substitutions);
                auto symbol_name = specialized_method_symbol_name(
                    concrete_receiver_type_name,
                    *candidate.method,
                    candidate.generic_parameters,
                    *substitutions
                );
                auto already_recorded = std::ranges::any_of(
                    specializations,
                    [&](GenericMethodSpecialization const& existing) {
                        return existing.symbol_name == symbol_name && existing.source_method == candidate.method;
                    }
                );
                if (already_recorded) {
                    continue;
                }
                specializations.push_back(GenericMethodSpecialization {
                    .receiver_type_name = std::move(concrete_receiver_type_name),
                    .method_name = candidate.method->name,
                    .symbol_name = std::move(symbol_name),
                    .source_method = candidate.method,
                    .method = std::make_shared<syntax::FunctionSyntax>(std::move(specialized)),
                });
            }
        }
    }

    for (auto const& argument : expression.arguments) {
        collect_generic_method_calls_from_expression(
            argument,
            generic_methods,
            module,
            generic_functions,
            functions,
            local_source_types,
            concrete_records,
            generic_records,
            record_names,
            specializations
        );
    }
    auto nested_source_types = local_source_types;
    for (auto const& nested_statement : expression.nested_statements) {
        collect_generic_method_calls_from_statement(
            *nested_statement,
            generic_methods,
            module,
            generic_functions,
            functions,
            nested_source_types,
            concrete_records,
            generic_records,
            record_names,
            specializations
        );
    }
    if (expression.left != nullptr) {
        collect_generic_method_calls_from_expression(
            *expression.left,
            generic_methods,
            module,
            generic_functions,
            functions,
            local_source_types,
            concrete_records,
            generic_records,
            record_names,
            specializations
        );
    }
    if (expression.right != nullptr) {
        collect_generic_method_calls_from_expression(
            *expression.right,
            generic_methods,
            module,
            generic_functions,
            functions,
            local_source_types,
            concrete_records,
            generic_records,
            record_names,
            specializations
        );
    }
    if (expression.alternate != nullptr) {
        collect_generic_method_calls_from_expression(
            *expression.alternate,
            generic_methods,
            module,
            generic_functions,
            functions,
            local_source_types,
            concrete_records,
            generic_records,
            record_names,
            specializations
        );
    }
}

void collect_generic_method_calls_from_statement(
    syntax::StatementSyntax const& statement,
    std::vector<GenericMethodCandidate> const& generic_methods,
    syntax::ModuleSyntax const& module,
    std::unordered_map<std::string, syntax::FunctionSyntax const*> const& generic_functions,
    std::unordered_map<std::string, LoweredFunctionSignature> const& functions,
    std::unordered_map<std::string, std::string>& local_source_types,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& concrete_records,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::unordered_set<std::string> const& record_names,
    std::vector<GenericMethodSpecialization>& specializations
) {
    if ((statement.kind == syntax::StatementKind::let_binding ||
         statement.kind == syntax::StatementKind::var_binding) &&
        !statement.name.empty()) {
        if (!statement.annotated_type.name.empty()) {
            local_source_types[statement.name] = render_source_type_name(statement.annotated_type);
        } else {
            auto resolver = GenericCallSourceResolver {
                .module = &module,
                .generic_functions = &generic_functions,
                .functions = &functions,
                .local_source_types = &local_source_types,
                .concrete_records = &concrete_records,
                .generic_records = &generic_records,
                .record_names = &record_names,
            };
            auto inferred_source_type = source_type_name_for_generic_method_collection_expression(
                statement.expression,
                generic_methods,
                resolver
            );
            if (!inferred_source_type.has_value()) {
                if (auto inferred_constructor_type =
                        infer_constructor_expression_type(statement.expression, generic_records)) {
                    inferred_source_type = render_source_type_name(*inferred_constructor_type);
                }
            }
            if (inferred_source_type.has_value()) {
                local_source_types[statement.name] = std::move(*inferred_source_type);
            }
        }
    }
    collect_generic_method_calls_from_expression(
        statement.assignment_target,
        generic_methods,
        module,
        generic_functions,
        functions,
        local_source_types,
        concrete_records,
        generic_records,
        record_names,
        specializations
    );
    collect_generic_method_calls_from_expression(
        statement.expression,
        generic_methods,
        module,
        generic_functions,
        functions,
        local_source_types,
        concrete_records,
        generic_records,
        record_names,
        specializations
    );
    auto nested_source_types = local_source_types;
    if (statement.kind == syntax::StatementKind::for_statement && !statement.name.empty()) {
        auto resolver = GenericCallSourceResolver {
            .module = &module,
            .generic_functions = &generic_functions,
            .functions = &functions,
            .local_source_types = &local_source_types,
            .concrete_records = &concrete_records,
            .generic_records = &generic_records,
            .record_names = &record_names,
        };
        if (auto iterable_source_type = source_type_name_for_generic_method_collection_expression(
                statement.expression,
                generic_methods,
                resolver
            )) {
            if (auto element_source_type = iterable_element_source_type_name(*iterable_source_type)) {
                nested_source_types[statement.name] = std::move(*element_source_type);
            }
        }
    }
    for (auto const& nested_statement : statement.nested_statements) {
        collect_generic_method_calls_from_statement(
            nested_statement,
            generic_methods,
            module,
            generic_functions,
            functions,
            nested_source_types,
            concrete_records,
            generic_records,
            record_names,
            specializations
        );
    }
    auto alternate_source_types = local_source_types;
    for (auto const& alternate_statement : statement.alternate_statements) {
        collect_generic_method_calls_from_statement(
            alternate_statement,
            generic_methods,
            module,
            generic_functions,
            functions,
            alternate_source_types,
            concrete_records,
            generic_records,
            record_names,
            specializations
        );
    }
    for (auto const& switch_case : statement.switch_cases) {
        collect_generic_method_calls_from_expression(
            switch_case.pattern,
            generic_methods,
            module,
            generic_functions,
            functions,
            local_source_types,
            concrete_records,
            generic_records,
            record_names,
            specializations
        );
        auto case_local_source_types = local_source_types;
        seed_choice_case_payload_source_types(switch_case, module.choices, case_local_source_types);
        for (auto const& case_statement : switch_case.statements) {
            collect_generic_method_calls_from_statement(
                *case_statement,
                generic_methods,
                module,
                generic_functions,
                functions,
                case_local_source_types,
                concrete_records,
                generic_records,
                record_names,
                specializations
            );
        }
    }
}

struct GenericLayoutFunctionDeclarations {
    std::unordered_map<std::string, syntax::FunctionSyntax const*> ordinary_functions;
    std::unordered_map<std::string, syntax::FunctionSyntax const*> generic_functions;
    std::unordered_map<std::string, syntax::RecordSyntax const*> concrete_records;
    std::unordered_set<std::string> record_names;
    std::vector<GenericMethodCandidate> methods;
    std::vector<syntax::ChoiceSyntax> const* choices = nullptr;
};

auto infer_constructor_expression_type(
    syntax::ExpressionSyntax const& expression,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records
) -> std::optional<syntax::TypeSyntax>;

auto infer_constructor_argument_type(
    syntax::ExpressionSyntax const& expression,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::vector<syntax::RecordSyntax> const& records,
    GenericLayoutFunctionDeclarations const& functions,
    std::unordered_map<std::string, syntax::TypeSyntax> const& local_source_types
) -> std::optional<syntax::TypeSyntax>;

auto infer_source_method_call_type(
    syntax::ExpressionSyntax const& call,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::vector<syntax::RecordSyntax> const& records,
    GenericLayoutFunctionDeclarations const& functions,
    std::unordered_map<std::string, syntax::TypeSyntax> const& local_source_types
) -> std::optional<syntax::TypeSyntax> {
    if (call.left == nullptr ||
        call.left->kind != syntax::ExpressionKind::member_access ||
        call.left->left == nullptr) {
        return std::nullopt;
    }

    auto receiver_type = infer_constructor_argument_type(
        *call.left->left,
        generic_records,
        records,
        functions,
        local_source_types
    );
    if (!receiver_type.has_value()) {
        return std::nullopt;
    }

    auto inferred_return_type = std::optional<syntax::TypeSyntax> {};
    for (auto const& candidate : functions.methods) {
        if (candidate.receiver_type == nullptr ||
            candidate.method == nullptr ||
            candidate.method->name != call.left->text ||
            candidate.method->parameters.empty() ||
            candidate.method->parameters.front().name != "this" ||
            call.arguments.size() + 1 != candidate.method->parameters.size()) {
            continue;
        }

        auto generic_parameters = generic_parameter_set(candidate.generic_parameters);
        auto substitutions = std::unordered_map<std::string, syntax::TypeSyntax> {};
        if (!unify_constructor_type(
                *candidate.receiver_type,
                *receiver_type,
                generic_parameters,
                substitutions
            )) {
            continue;
        }

        auto arguments_match = true;
        for (auto index = std::size_t {0}; index < call.arguments.size(); ++index) {
            auto argument_type = infer_constructor_argument_type(
                call.arguments[index],
                generic_records,
                records,
                functions,
                local_source_types
            );
            if (!argument_type.has_value() ||
                !unify_constructor_type(
                    candidate.method->parameters[index + 1].type,
                    *argument_type,
                    generic_parameters,
                    substitutions
                )) {
                arguments_match = false;
                break;
            }
        }
        if (!arguments_match ||
            std::ranges::any_of(
                candidate.generic_parameters,
                [&](std::string const& parameter) {
                    return !substitutions.contains(parameter);
                }
            )) {
            continue;
        }

        auto concrete_receiver_type = substitute_type(*candidate.receiver_type, substitutions);
        if (render_source_type_name(concrete_receiver_type) != render_source_type_name(*receiver_type)) {
            continue;
        }
        if (inferred_return_type.has_value()) {
            return std::nullopt;
        }
        inferred_return_type = substitute_type(candidate.method->return_type, substitutions);
    }
    return inferred_return_type;
}

auto infer_constructor_expression_type(
    syntax::ExpressionSyntax const& expression,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::vector<syntax::RecordSyntax> const& records,
    GenericLayoutFunctionDeclarations const& functions,
    std::unordered_map<std::string, syntax::TypeSyntax> const& local_source_types
) -> std::optional<syntax::TypeSyntax>;

auto generic_method_collection_substitutions(
    GenericMethodCandidate const& candidate,
    syntax::ExpressionSyntax const& call,
    std::vector<GenericMethodCandidate> const& generic_methods,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::unordered_map<std::string, syntax::TypeSyntax>> {
    if (candidate.receiver_type == nullptr ||
        candidate.method == nullptr ||
        call.left == nullptr ||
        call.left->left == nullptr ||
        call.arguments.size() + 1 != candidate.method->parameters.size()) {
        return std::nullopt;
    }

    auto actual_receiver_type =
        source_type_name_for_generic_method_collection_expression(*call.left->left, generic_methods, resolver);
    if (!actual_receiver_type.has_value()) {
        return std::nullopt;
    }

    auto generic_parameters = generic_parameter_set(candidate.generic_parameters);
    auto substitutions = std::unordered_map<std::string, syntax::TypeSyntax> {};
    if (!unify_constructor_type(
            *candidate.receiver_type,
            parse_source_type_name(*actual_receiver_type),
            generic_parameters,
            substitutions
        )) {
        return std::nullopt;
    }

    for (auto index = std::size_t {0}; index < call.arguments.size(); ++index) {
        auto source_type_name = source_type_name_for_generic_method_collection_expression(
            call.arguments[index],
            generic_methods,
            resolver
        );
        if (!source_type_name) {
            return std::nullopt;
        }
        auto actual = parse_source_type_name(*source_type_name);
        auto const& pattern = candidate.method->parameters[index + 1].type;
        resolve_array_argument(pattern, actual, resolver);
        if (!unify_constructor_type(
                pattern,
                actual,
                generic_parameters,
                substitutions
            )) {
            return std::nullopt;
        }
    }

    for (auto const& generic_parameter : candidate.generic_parameters) {
        if (!substitutions.contains(generic_parameter)) {
            return std::nullopt;
        }
    }
    return substitutions;
}

auto source_type_name_for_generic_method_collection_expression(
    syntax::ExpressionSyntax const& expression,
    std::vector<GenericMethodCandidate> const& generic_methods,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::string> {
    if (auto source_type = source_type_name_for_generic_call_argument(expression, resolver)) {
        return source_type;
    }

    if (expression.kind != syntax::ExpressionKind::call ||
        expression.left == nullptr ||
        expression.left->kind != syntax::ExpressionKind::member_access ||
        expression.left->left == nullptr) {
        return std::nullopt;
    }

    for (auto const& candidate : generic_methods) {
        if (candidate.method == nullptr || candidate.method->name != expression.left->text) {
            continue;
        }
        auto substitutions = generic_method_collection_substitutions(
            candidate,
            expression,
            generic_methods,
            resolver
        );
        if (!substitutions.has_value()) {
            continue;
        }
        return render_source_type_name(substitute_type(candidate.method->return_type, *substitutions));
    }

    return std::nullopt;
}

auto collect_generic_method_specializations(
    syntax::ModuleSyntax const& module,
    std::unordered_map<std::string, LoweredFunctionSignature> const& functions
) -> std::vector<GenericMethodSpecialization> {
    auto generic_functions = std::unordered_map<std::string, syntax::FunctionSyntax const*> {};
    for (auto const& function : module.functions) {
        if (!function.generic_parameters.empty()) {
            generic_functions.emplace(function.name, &function);
        }
    }
    auto generic_records = std::unordered_map<std::string, syntax::RecordSyntax const*> {};
    auto concrete_records = std::unordered_map<std::string, syntax::RecordSyntax const*> {};
    for (auto const& record : module.records) {
        if (!record.generic_parameters.empty()) {
            generic_records.emplace(record.name, &record);
        } else {
            concrete_records.emplace(record.name, &record);
        }
    }

    auto generic_methods = std::vector<GenericMethodCandidate> {};
    auto has_generic_method = false;
    for (auto const& implementation : module.implementations) {
        for (auto const& method : implementation.methods) {
            auto generic_parameters = generic_method_parameters(implementation.receiver_type, method, module);
            has_generic_method = has_generic_method || !generic_parameters.empty();
            generic_methods.push_back(GenericMethodCandidate {
                .receiver_type = &implementation.receiver_type,
                .method = &method,
                .generic_parameters = std::move(generic_parameters),
            });
        }
    }
    for (auto const& extension : module.extensions) {
        for (auto const& method : extension.methods) {
            auto generic_parameters = generic_method_parameters(extension.receiver_type, method, module);
            has_generic_method = has_generic_method || !generic_parameters.empty();
            generic_methods.push_back(GenericMethodCandidate {
                .receiver_type = &extension.receiver_type,
                .method = &method,
                .generic_parameters = std::move(generic_parameters),
            });
        }
    }
    if (!has_generic_method) {
        return {};
    }

    auto record_names = std::unordered_set<std::string> {};
    for (auto const& record : module.records) {
        if (record.generic_parameters.empty()) {
            record_names.insert(record.name);
        }
    }

    auto specializations = std::vector<GenericMethodSpecialization> {};
    auto collect_from_function = [&](syntax::FunctionSyntax const& function, std::string_view receiver_type_name = {}) {
        auto local_source_types = std::unordered_map<std::string, std::string> {};
        if (!receiver_type_name.empty()) {
            local_source_types["this"] = std::string {receiver_type_name};
        }
        for (auto const& parameter : function.parameters) {
            local_source_types[parameter.name] = render_source_type_name(parameter.type);
        }
        for (auto const& statement : function.body_statements) {
            collect_generic_method_calls_from_statement(
                statement,
                generic_methods,
                module,
                generic_functions,
                functions,
                local_source_types,
                concrete_records,
                generic_records,
                record_names,
                specializations
            );
        }
    };

    for (auto const& function : module.functions) {
        if (function.generic_parameters.empty()) {
            collect_from_function(function);
        }
    }
    for (auto const& implementation : module.implementations) {
        auto receiver_type_name = render_source_type_name(implementation.receiver_type);
        for (auto const& method : implementation.methods) {
            if (method.generic_parameters.empty()) {
                collect_from_function(method, receiver_type_name);
            }
        }
    }
    for (auto const& extension : module.extensions) {
        auto receiver_type_name = render_source_type_name(extension.receiver_type);
        for (auto const& method : extension.methods) {
            if (method.generic_parameters.empty()) {
                collect_from_function(method, receiver_type_name);
            }
        }
    }
    return specializations;
}

auto infer_constructor_argument_type(
    syntax::ExpressionSyntax const& expression,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::vector<syntax::RecordSyntax> const& records,
    GenericLayoutFunctionDeclarations const& functions,
    std::unordered_map<std::string, syntax::TypeSyntax> const& local_source_types
) -> std::optional<syntax::TypeSyntax> {
    if (expression.kind == syntax::ExpressionKind::name) {
        auto local = local_source_types.find(expression.text);
        return local != local_source_types.end()
            ? std::optional<syntax::TypeSyntax> {local->second}
            : std::nullopt;
    }
    if (expression.kind == syntax::ExpressionKind::cast && !expression.text.empty()) {
        return parse_source_type_name(expression.text);
    }
    if (expression.kind == syntax::ExpressionKind::ternary &&
        expression.right != nullptr &&
        expression.alternate != nullptr) {
        auto then_type = infer_constructor_argument_type(
            *expression.right,
            generic_records,
            records,
            functions,
            local_source_types
        );
        auto else_type = infer_constructor_argument_type(
            *expression.alternate,
            generic_records,
            records,
            functions,
            local_source_types
        );
        if (!then_type.has_value() ||
            !else_type.has_value() ||
            render_source_type_name(*then_type) != render_source_type_name(*else_type)) {
            return std::nullopt;
        }
        return then_type;
    }
    if (expression.kind == syntax::ExpressionKind::call) {
        if (auto constructor_type = infer_constructor_expression_type(
                expression,
                generic_records,
                records,
                functions,
                local_source_types
            )) {
            return constructor_type;
        }
        if (expression.left != nullptr &&
            expression.left->kind == syntax::ExpressionKind::member_access) {
            return infer_source_method_call_type(
                expression,
                generic_records,
                records,
                functions,
                local_source_types
            );
        }
        if (expression.left == nullptr || expression.left->kind != syntax::ExpressionKind::name) {
            return std::nullopt;
        }
        auto ordinary_function = functions.ordinary_functions.find(expression.left->text);
        if (ordinary_function != functions.ordinary_functions.end() &&
            ordinary_function->second->parameters.size() == expression.arguments.size()) {
            auto arguments_match = true;
            for (auto index = std::size_t {0}; index < expression.arguments.size(); ++index) {
                auto argument_type = infer_constructor_argument_type(
                    expression.arguments[index],
                    generic_records,
                    records,
                    functions,
                    local_source_types
                );
                if (!argument_type.has_value() ||
                    render_source_type_name(*argument_type) !=
                        render_source_type_name(ordinary_function->second->parameters[index].type)) {
                    arguments_match = false;
                    break;
                }
            }
            if (arguments_match) {
                return ordinary_function->second->return_type;
            }
        }
        auto local_type_names = std::unordered_map<std::string, std::string> {};
        local_type_names.reserve(local_source_types.size());
        for (auto const& [name, type] : local_source_types) {
            local_type_names.emplace(name, render_source_type_name(type));
        }
        auto source_type_name = source_type_name_for_generic_call_argument(
            expression,
            GenericCallSourceResolver {
                .generic_functions = &functions.generic_functions,
                .local_source_types = &local_type_names,
                .concrete_records = &functions.concrete_records,
                .generic_records = &generic_records,
                .record_names = &functions.record_names,
            }
        );
        return source_type_name.has_value()
            ? std::optional<syntax::TypeSyntax> {parse_source_type_name(*source_type_name)}
            : std::nullopt;
    }
    if (expression.kind == syntax::ExpressionKind::member_access && expression.left != nullptr) {
        auto base_type = infer_constructor_argument_type(
            *expression.left,
            generic_records,
            records,
            functions,
            local_source_types
        );
        if (!base_type.has_value()) {
            return std::nullopt;
        }
        auto record = std::ranges::find_if(
            records,
            [&](syntax::RecordSyntax const& candidate) {
                return candidate.name == base_type->name;
            }
        );
        if (record == records.end() ||
            record->generic_parameters.size() != base_type->generic_arguments.size()) {
            return std::nullopt;
        }
        auto substitutions = std::unordered_map<std::string, syntax::TypeSyntax> {};
        for (auto index = std::size_t {0}; index < record->generic_parameters.size(); ++index) {
            substitutions.emplace(record->generic_parameters[index], base_type->generic_arguments[index]);
        }
        for (auto const& field : record->fields) {
            if (field.name == expression.text) {
                return substitute_type(field.type, substitutions);
            }
        }
        return std::nullopt;
    }
    if (expression.kind == syntax::ExpressionKind::index_access &&
        expression.left != nullptr &&
        expression.arguments.size() == 1) {
        auto base_type = infer_constructor_argument_type(
            *expression.left,
            generic_records,
            records,
            functions,
            local_source_types
        );
        if (!base_type.has_value() || base_type->generic_arguments.empty()) {
            return std::nullopt;
        }
        if ((base_type->name == "Array" && base_type->generic_arguments.size() == 2) ||
            ((base_type->name == "DynamicArray" || base_type->name == "View" ||
              base_type->name == "shared.View" || base_type->name == "exclusive.View") &&
             base_type->generic_arguments.size() == 1)) {
            return base_type->generic_arguments.front();
        }
        return std::nullopt;
    }
    if (expression.kind == syntax::ExpressionKind::array_literal && !expression.arguments.empty()) {
        auto element_type = infer_constructor_argument_type(
            expression.arguments.front(),
            generic_records,
            records,
            functions,
            local_source_types
        );
        if (!element_type.has_value()) {
            return std::nullopt;
        }
        for (auto index = std::size_t {1}; index < expression.arguments.size(); ++index) {
            auto next_element_type = infer_constructor_argument_type(
                expression.arguments[index],
                generic_records,
                records,
                functions,
                local_source_types
            );
            if (!next_element_type.has_value() ||
                render_source_type_name(*next_element_type) != render_source_type_name(*element_type)) {
                return std::nullopt;
            }
        }
        return syntax::TypeSyntax {
            .name = "Array",
            .generic_arguments = {
                *element_type,
                syntax::TypeSyntax {.name = std::to_string(expression.arguments.size())},
            },
        };
    }
    return std::nullopt;
}

auto infer_constructor_expression_type(
    syntax::ExpressionSyntax const& expression,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::vector<syntax::RecordSyntax> const& records,
    GenericLayoutFunctionDeclarations const& functions,
    std::unordered_map<std::string, syntax::TypeSyntax> const& local_source_types
) -> std::optional<syntax::TypeSyntax> {
    if (expression.kind != syntax::ExpressionKind::call || expression.left == nullptr ||
        expression.left->kind != syntax::ExpressionKind::name) {
        return std::nullopt;
    }

    auto record = generic_records.find(expression.left->text);
    if (record == generic_records.end() || record->second->fields.size() != expression.arguments.size()) {
        return std::nullopt;
    }

    auto substitutions = std::unordered_map<std::string, syntax::TypeSyntax> {};
    auto parameters = generic_parameter_set(*record->second);
    for (auto index = std::size_t {0}; index < expression.arguments.size(); ++index) {
        auto argument_type = infer_constructor_argument_type(
            expression.arguments[index],
            generic_records,
            records,
            functions,
            local_source_types
        );
        if (!argument_type.has_value() ||
            !unify_constructor_type(
                record->second->fields[index].type,
                *argument_type,
                parameters,
                substitutions
            )) {
            return std::nullopt;
        }
    }

    auto concrete_type = syntax::TypeSyntax {.name = record->second->name};
    concrete_type.generic_arguments.reserve(record->second->generic_parameters.size());
    for (auto const& parameter : record->second->generic_parameters) {
        auto substitution = substitutions.find(parameter);
        if (substitution == substitutions.end()) {
            return std::nullopt;
        }
        concrete_type.generic_arguments.push_back(substitution->second);
    }
    return concrete_type;
}

auto infer_constructor_expression_type(
    syntax::ExpressionSyntax const& expression,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records
) -> std::optional<syntax::TypeSyntax> {
    return infer_constructor_expression_type(
        expression,
        generic_records,
        std::vector<syntax::RecordSyntax> {},
        GenericLayoutFunctionDeclarations {},
        std::unordered_map<std::string, syntax::TypeSyntax> {}
    );
}

void collect_expression_type_instantiations(
    syntax::ExpressionSyntax const& expression,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::unordered_map<std::string, syntax::ChoiceSyntax const*> const& generic_choices,
    std::vector<syntax::TypeSyntax>& pending,
    std::unordered_set<std::string>& seen,
    std::vector<syntax::RecordSyntax> const& records,
    GenericLayoutFunctionDeclarations const& functions,
    std::unordered_map<std::string, syntax::TypeSyntax> const& local_source_types
);

void collect_statement_type_instantiations(
    syntax::StatementSyntax const& statement,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::unordered_map<std::string, syntax::ChoiceSyntax const*> const& generic_choices,
    std::vector<syntax::TypeSyntax>& pending,
    std::unordered_set<std::string>& seen,
    std::vector<syntax::RecordSyntax> const& records,
    GenericLayoutFunctionDeclarations const& functions,
    std::unordered_map<std::string, syntax::TypeSyntax>& local_source_types
);

void collect_statement_block_type_instantiations(
    std::vector<syntax::StatementSyntax> const& statements,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::unordered_map<std::string, syntax::ChoiceSyntax const*> const& generic_choices,
    std::vector<syntax::TypeSyntax>& pending,
    std::unordered_set<std::string>& seen,
    std::vector<syntax::RecordSyntax> const& records,
    GenericLayoutFunctionDeclarations const& functions,
    std::unordered_map<std::string, syntax::TypeSyntax>& local_source_types
);

void collect_type_instantiations(
    syntax::TypeSyntax const& type,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::unordered_map<std::string, syntax::ChoiceSyntax const*> const& generic_choices,
    std::vector<syntax::TypeSyntax>& pending,
    std::unordered_set<std::string>& seen
) {
    for (auto const& argument : type.generic_arguments) {
        collect_type_instantiations(argument, generic_records, generic_choices, pending, seen);
    }

    auto record = generic_records.find(type.name);
    auto choice = generic_choices.find(type.name);
    auto const expected_argument_count = record != generic_records.end()
        ? record->second->generic_parameters.size()
        : choice != generic_choices.end()
            ? choice->second->generic_parameters.size()
            : std::size_t {0};
    if (record == generic_records.end() && choice == generic_choices.end()) {
        return;
    }
    if (type.generic_arguments.size() != expected_argument_count) {
        return;
    }
    auto const generic_parameters = record != generic_records.end()
        ? generic_parameter_set(*record->second)
        : generic_parameter_set(*choice->second);
    if (contains_generic_parameter_reference(type, generic_parameters)) {
        return;
    }

    auto source_type_name = render_record_type_name(type);
    if (seen.insert(source_type_name).second) {
        pending.push_back(type);
    }
}

void collect_expression_type_instantiations(
    syntax::ExpressionSyntax const& expression,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::unordered_map<std::string, syntax::ChoiceSyntax const*> const& generic_choices,
    std::vector<syntax::TypeSyntax>& pending,
    std::unordered_set<std::string>& seen,
    std::vector<syntax::RecordSyntax> const& records,
    GenericLayoutFunctionDeclarations const& functions,
    std::unordered_map<std::string, syntax::TypeSyntax> const& local_source_types
) {
    if (auto inferred_type = infer_constructor_expression_type(
            expression,
            generic_records,
            records,
            functions,
            local_source_types
        )) {
        collect_type_instantiations(*inferred_type, generic_records, generic_choices, pending, seen);
    }

    for (auto const& argument : expression.arguments) {
        collect_expression_type_instantiations(
            argument,
            generic_records,
            generic_choices,
            pending,
            seen,
            records,
            functions,
            local_source_types
        );
    }
    if (expression.left != nullptr) {
        collect_expression_type_instantiations(
            *expression.left,
            generic_records,
            generic_choices,
            pending,
            seen,
            records,
            functions,
            local_source_types
        );
    }
    if (expression.right != nullptr) {
        collect_expression_type_instantiations(
            *expression.right,
            generic_records,
            generic_choices,
            pending,
            seen,
            records,
            functions,
            local_source_types
        );
    }
    if (expression.alternate != nullptr) {
        collect_expression_type_instantiations(
            *expression.alternate,
            generic_records,
            generic_choices,
            pending,
            seen,
            records,
            functions,
            local_source_types
        );
    }
    auto nested_source_types = local_source_types;
    for (auto const& statement : expression.nested_statements) {
        if (statement != nullptr) {
            collect_statement_type_instantiations(
                *statement,
                generic_records,
                generic_choices,
                pending,
                seen,
                records,
                functions,
                nested_source_types
            );
        }
    }
}

void collect_statement_type_instantiations(
    syntax::StatementSyntax const& statement,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::unordered_map<std::string, syntax::ChoiceSyntax const*> const& generic_choices,
    std::vector<syntax::TypeSyntax>& pending,
    std::unordered_set<std::string>& seen,
    std::vector<syntax::RecordSyntax> const& records,
    GenericLayoutFunctionDeclarations const& functions,
    std::unordered_map<std::string, syntax::TypeSyntax>& local_source_types
) {
    if (!statement.annotated_type.name.empty()) {
        collect_type_instantiations(statement.annotated_type, generic_records, generic_choices, pending, seen);
    }
    collect_expression_type_instantiations(
        statement.assignment_target,
        generic_records,
        generic_choices,
        pending,
        seen,
        records,
        functions,
        local_source_types
    );
    collect_expression_type_instantiations(
        statement.expression,
        generic_records,
        generic_choices,
        pending,
        seen,
        records,
        functions,
        local_source_types
    );
    auto nested_source_types = local_source_types;
    if (statement.kind == syntax::StatementKind::for_statement && !statement.name.empty()) {
        if (auto iterable_source_type = infer_constructor_argument_type(
                statement.expression,
                generic_records,
                records,
                functions,
                local_source_types
            )) {
            if (auto element_source_type = iterable_element_source_type(*iterable_source_type)) {
                nested_source_types[statement.name] = std::move(*element_source_type);
            }
        }
    }
    collect_statement_block_type_instantiations(
        statement.nested_statements,
        generic_records,
        generic_choices,
        pending,
        seen,
        records,
        functions,
        nested_source_types
    );
    auto alternate_source_types = local_source_types;
    collect_statement_block_type_instantiations(
        statement.alternate_statements,
        generic_records,
        generic_choices,
        pending,
        seen,
        records,
        functions,
        alternate_source_types
    );
    for (auto const& switch_case : statement.switch_cases) {
        collect_expression_type_instantiations(
            switch_case.pattern,
            generic_records,
            generic_choices,
            pending,
            seen,
            records,
            functions,
            local_source_types
        );
        auto case_source_types = local_source_types;
        if (functions.choices != nullptr) {
            seed_choice_case_payload_source_types(
                switch_case,
                *functions.choices,
                case_source_types
            );
        }
        for (auto const& case_statement : switch_case.statements) {
            if (case_statement != nullptr) {
                collect_statement_type_instantiations(
                    *case_statement,
                    generic_records,
                    generic_choices,
                    pending,
                    seen,
                    records,
                    functions,
                    case_source_types
                );
            }
        }
    }

    if (statement.kind != syntax::StatementKind::let_binding &&
        statement.kind != syntax::StatementKind::var_binding) {
        return;
    }
    if (!statement.annotated_type.name.empty()) {
        local_source_types[statement.name] = statement.annotated_type;
        return;
    }
    if (auto inferred_type = infer_constructor_argument_type(
            statement.expression,
            generic_records,
            records,
            functions,
            local_source_types
        )) {
        local_source_types[statement.name] = std::move(*inferred_type);
    }
}

void collect_statement_block_type_instantiations(
    std::vector<syntax::StatementSyntax> const& statements,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::unordered_map<std::string, syntax::ChoiceSyntax const*> const& generic_choices,
    std::vector<syntax::TypeSyntax>& pending,
    std::unordered_set<std::string>& seen,
    std::vector<syntax::RecordSyntax> const& records,
    GenericLayoutFunctionDeclarations const& functions,
    std::unordered_map<std::string, syntax::TypeSyntax>& local_source_types
) {
    for (auto const& statement : statements) {
        collect_statement_type_instantiations(
            statement,
            generic_records,
            generic_choices,
            pending,
            seen,
            records,
            functions,
            local_source_types
        );
    }
}

void collect_function_type_instantiations(
    syntax::FunctionSyntax const& function,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::unordered_map<std::string, syntax::ChoiceSyntax const*> const& generic_choices,
    std::vector<syntax::TypeSyntax>& pending,
    std::unordered_set<std::string>& seen,
    std::vector<syntax::RecordSyntax> const& records,
    GenericLayoutFunctionDeclarations const& functions
) {
    collect_type_instantiations(function.return_type, generic_records, generic_choices, pending, seen);
    for (auto const& parameter : function.parameters) {
        collect_type_instantiations(parameter.type, generic_records, generic_choices, pending, seen);
    }
    for (auto const& constraint : function.where_constraints) {
        for (auto const& requirement : constraint.requirements) {
            collect_type_instantiations(requirement, generic_records, generic_choices, pending, seen);
        }
    }
    auto local_source_types = std::unordered_map<std::string, syntax::TypeSyntax> {};
    for (auto const& parameter : function.parameters) {
        local_source_types.emplace(parameter.name, parameter.type);
    }
    collect_statement_block_type_instantiations(
        function.body_statements,
        generic_records,
        generic_choices,
        pending,
        seen,
        records,
        functions,
        local_source_types
    );
}

auto collect_generic_type_instantiations(
    syntax::ModuleSyntax const& module,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::unordered_map<std::string, syntax::ChoiceSyntax const*> const& generic_choices,
    std::vector<semantics::ImportedTypeDeclarationMetadata> const& imported_types
) -> std::vector<syntax::TypeSyntax> {
    auto pending = std::vector<syntax::TypeSyntax> {};
    auto seen = std::unordered_set<std::string> {};
    auto functions = GenericLayoutFunctionDeclarations {
        .choices = &module.choices,
    };
    for (auto const& function : module.functions) {
        auto& declarations = function.generic_parameters.empty()
            ? functions.ordinary_functions
            : functions.generic_functions;
        declarations.emplace(function.name, &function);
    }
    for (auto const& record : module.records) {
        if (record.generic_parameters.empty()) {
            functions.concrete_records.emplace(record.name, &record);
            functions.record_names.insert(record.name);
        }
    }
    auto collect_methods = [&](syntax::TypeSyntax const& receiver_type, auto const& methods) {
        for (auto const& method : methods) {
            functions.methods.push_back(GenericMethodCandidate {
                .receiver_type = &receiver_type,
                .method = &method,
                .generic_parameters = generic_method_parameters(receiver_type, method, module),
            });
        }
    };
    for (auto const& implementation : module.implementations) {
        collect_methods(implementation.receiver_type, implementation.methods);
    }
    for (auto const& extension : module.extensions) {
        collect_methods(extension.receiver_type, extension.methods);
    }

    for (auto const& alias : module.type_aliases) {
        collect_type_instantiations(alias.aliased_type, generic_records, generic_choices, pending, seen);
    }
    for (auto const& imported_type : imported_types) {
        if (imported_type.lowering_alias_target.has_value()) {
            collect_type_instantiations(
                *imported_type.lowering_alias_target,
                generic_records,
                generic_choices,
                pending,
                seen
            );
        }
    }
    for (auto const& constant : module.constants) {
        collect_type_instantiations(constant.type, generic_records, generic_choices, pending, seen);
    }
    for (auto const& record : module.records) {
        for (auto const& field : record.fields) {
            collect_type_instantiations(field.type, generic_records, generic_choices, pending, seen);
        }
    }
    for (auto const& choice : module.choices) {
        for (auto const& variant : choice.variants) {
            for (auto const& payload : variant.payloads) {
                collect_type_instantiations(payload.type, generic_records, generic_choices, pending, seen);
            }
        }
    }
    for (auto const& interface : module.interfaces) {
        for (auto const& method : interface.methods) {
            collect_type_instantiations(method.return_type, generic_records, generic_choices, pending, seen);
            for (auto const& parameter : method.parameters) {
                collect_type_instantiations(parameter.type, generic_records, generic_choices, pending, seen);
            }
            for (auto const& constraint : method.where_constraints) {
                for (auto const& requirement : constraint.requirements) {
                    collect_type_instantiations(requirement, generic_records, generic_choices, pending, seen);
                }
            }
        }
    }
    for (auto const& foreign_import : module.foreign_imports) {
        for (auto const& function : foreign_import.functions) {
            collect_type_instantiations(function.return_type, generic_records, generic_choices, pending, seen);
            for (auto const& parameter : function.parameters) {
                collect_type_instantiations(parameter.type, generic_records, generic_choices, pending, seen);
            }
        }
    }
    for (auto const& foreign_export : module.foreign_exports) {
        collect_function_type_instantiations(
            foreign_export.function,
            generic_records,
            generic_choices,
            pending,
            seen,
            module.records,
            functions
        );
    }
    for (auto const& implementation : module.implementations) {
        collect_type_instantiations(implementation.interface_type, generic_records, generic_choices, pending, seen);
        collect_type_instantiations(implementation.receiver_type, generic_records, generic_choices, pending, seen);
        for (auto const& method : implementation.methods) {
            collect_function_type_instantiations(
                method,
                generic_records,
                generic_choices,
                pending,
                seen,
                module.records,
                functions
            );
        }
    }
    for (auto const& extension : module.extensions) {
        collect_type_instantiations(extension.receiver_type, generic_records, generic_choices, pending, seen);
        for (auto const& method : extension.methods) {
            collect_function_type_instantiations(
                method,
                generic_records,
                generic_choices,
                pending,
                seen,
                module.records,
                functions
            );
        }
    }
    for (auto const& function : module.functions) {
        collect_function_type_instantiations(
            function,
            generic_records,
            generic_choices,
            pending,
            seen,
            module.records,
            functions
        );
    }

    for (auto index = std::size_t {0}; index < pending.size(); ++index) {
        auto record = generic_records.find(pending[index].name);
        auto choice = generic_choices.find(pending[index].name);
        if (record != generic_records.end()) {
            auto substitutions = std::unordered_map<std::string, syntax::TypeSyntax> {};
            for (auto argument_index = std::size_t {0}; argument_index < pending[index].generic_arguments.size();
                 ++argument_index) {
                substitutions.emplace(
                    record->second->generic_parameters[argument_index],
                    pending[index].generic_arguments[argument_index]
                );
            }
            for (auto const& field : record->second->fields) {
                collect_type_instantiations(
                    substitute_type(field.type, substitutions),
                    generic_records,
                    generic_choices,
                    pending,
                    seen
                );
            }
        }
        if (choice != generic_choices.end()) {
            auto substitutions = std::unordered_map<std::string, syntax::TypeSyntax> {};
            for (auto argument_index = std::size_t {0}; argument_index < pending[index].generic_arguments.size();
                 ++argument_index) {
                substitutions.emplace(
                    choice->second->generic_parameters[argument_index],
                    pending[index].generic_arguments[argument_index]
                );
            }
            for (auto const& variant : choice->second->variants) {
                for (auto const& payload : variant.payloads) {
                    collect_type_instantiations(
                        substitute_type(payload.type, substitutions),
                        generic_records,
                        generic_choices,
                        pending,
                        seen
                    );
                }
            }
        }
    }

    return pending;
}

auto contextual_record_type_for(
    syntax::TypeSyntax const& type,
    std::unordered_set<std::string> const& record_names
) -> std::optional<std::string> {
    auto source_type_name = render_record_type_name(type);
    if (record_names.contains(source_type_name)) {
        return lowered_record_type_name(source_type_name);
    }
    return std::nullopt;
}

auto contextual_choice_type_for(
    syntax::TypeSyntax const& type,
    std::unordered_map<std::string, LoweredChoiceLayout> const& choices
) -> std::optional<std::string> {
    auto choice = choices.find(render_source_type_name(type));
    if (choice == choices.end() || choice->second.llvm_type_name.empty()) {
        return std::nullopt;
    }
    return choice->second.llvm_type_name;
}

auto is_decimal_integer_text(std::string_view text) -> bool;

auto contextual_type_for(
    syntax::TypeSyntax const& type,
    std::unordered_set<std::string> const& record_names,
    std::unordered_map<std::string, LoweredChoiceLayout> const& choices,
    std::unordered_map<std::string, std::string> const& type_aliases,
    bool allow_owned_dynamic_array,
    std::unordered_set<std::string> alias_path = {}
) -> std::optional<std::string> {
    auto alias = type_aliases.find(render_source_type_name(type));
    if (alias != type_aliases.end()) {
        if (!alias_path.insert(alias->first).second) {
            return std::nullopt;
        }
        return contextual_type_for(
            parse_source_type_name(alias->second),
            record_names,
            choices,
            type_aliases,
            allow_owned_dynamic_array,
            std::move(alias_path)
        );
    }
    if (auto direct_type = llvm_type_for(type); direct_type.has_value()) {
        return std::string {*direct_type};
    }
    if (auto record_type = contextual_record_type_for(type, record_names)) {
        return record_type;
    }
    if (auto choice_type = contextual_choice_type_for(type, choices)) {
        return choice_type;
    }
    if (type.name == "DynamicArray" && type.generic_arguments.size() == 1) {
        auto const element_source_type = render_source_type_name(type.generic_arguments.front());
        if (allow_owned_dynamic_array || is_scalar_or_nonowning_source_type(element_source_type)) {
            return std::string {dynamic_array_descriptor_llvm_type()};
        }
    }
    if (type.name == "Maybe" && type.generic_arguments.size() == 1) {
        auto payload_type = contextual_type_for(
            type.generic_arguments.front(),
            record_names,
            choices,
            type_aliases,
            allow_owned_dynamic_array
        );
        if (payload_type == "void") {
            return "i1";
        }
        if (payload_type.has_value()) {
            return "{ i1, " + *payload_type + " }";
        }
    }
    if (type.name == "Array" && type.generic_arguments.size() == 2 &&
        is_decimal_integer_text(type.generic_arguments[1].name)) {
        auto element_type = contextual_type_for(
            type.generic_arguments[0],
            record_names,
            choices,
            type_aliases,
            allow_owned_dynamic_array
        );
        if (element_type.has_value() && *element_type != "void") {
            return "[" + type.generic_arguments[1].name + " x " + *element_type + "]";
        }
    }
    return std::nullopt;
}

auto resolve_contextual_alias_type(
    syntax::TypeSyntax type,
    std::unordered_map<std::string, std::string> const& type_aliases
) -> syntax::TypeSyntax {
    auto alias_path = std::unordered_set<std::string> {};
    while (true) {
        auto const source_name = render_source_type_name(type);
        auto alias = type_aliases.find(source_name);
        if (alias == type_aliases.end() || !alias_path.insert(source_name).second) {
            return type;
        }
        type = parse_source_type_name(alias->second);
    }
}

auto lower_contextual_function_signature(
    syntax::TypeSyntax const& return_type,
    std::vector<syntax::ParameterSyntax> const& parameters,
    std::string symbol_name,
    std::unordered_set<std::string> const& record_names,
    std::unordered_map<std::string, LoweredChoiceLayout> const& choices,
    std::unordered_map<std::string, std::string> const& type_aliases
) -> LoweredFunctionSignature {
    auto resolved_return_type = resolve_contextual_alias_type(return_type, type_aliases);
    auto resolved_parameters = parameters;
    for (auto& parameter : resolved_parameters) {
        parameter.type = resolve_contextual_alias_type(parameter.type, type_aliases);
    }
    auto signature = lower_function_signature(
        resolved_return_type,
        resolved_parameters,
        std::move(symbol_name)
    );
    signature.source_return_type_name = render_source_type_name(return_type);
    for (auto index = std::size_t {0}; index < parameters.size(); ++index) {
        signature.parameter_source_type_names[index] = render_source_type_name(parameters[index].type);
    }
    if (signature.return_type.empty()) {
        if (auto contextual_type = contextual_type_for(
                resolved_return_type, record_names, choices, type_aliases, true
            )) {
            signature.return_type = std::move(*contextual_type);
            signature.return_signedness = IntegerSignedness::not_integer;
        }
    }

    auto choice_return = choices.find(render_source_type_name(resolved_return_type));
    if (choice_return != choices.end()) {
        signature.returns_via_sret = choice_return->second.abi_size_bytes > 16;
    }

    for (auto index = std::size_t {0}; index < parameters.size(); ++index) {
        if (!signature.parameter_types[index].empty()) {
            continue;
        }
        if (auto contextual_type = contextual_type_for(
                resolved_parameters[index].type, record_names, choices, type_aliases, false
            )) {
            signature.parameter_types[index] = std::move(*contextual_type);
            signature.parameter_signedness[index] = IntegerSignedness::not_integer;
        }
    }
    return signature;
}

auto lower_method_signature(
    syntax::TypeSyntax const& receiver_type,
    syntax::FunctionSyntax const& method,
    std::string symbol_name,
    std::unordered_set<std::string> const& record_names,
    std::unordered_map<std::string, LoweredChoiceLayout> const& choices,
    std::unordered_map<std::string, std::string> const& type_aliases
) -> LoweredFunctionSignature {
    auto parameters = method.parameters;
    for (auto& parameter : parameters) {
        if (parameter.name == "this" && is_receiver_self_type(parameter.type)) {
            parameter.type = receiver_type;
        }
    }
    auto signature = lower_contextual_function_signature(
        method.return_type,
        parameters,
        std::move(symbol_name),
        record_names,
        choices,
        type_aliases
    );
    lower_addressable_receiver_pointer(receiver_type, method, signature);
    return signature;
}

auto collect_method_signature(
    std::string_view package_name,
    syntax::TypeSyntax const& receiver_type,
    std::string receiver_type_name,
    syntax::FunctionSyntax const& method,
    std::unordered_set<std::string> const& record_names,
    std::unordered_map<std::string, LoweredChoiceLayout> const& choices,
    std::unordered_map<std::string, std::string> const& type_aliases
) -> LoweredMethodSignature {
    auto symbol_name = lowered_package_method_symbol_name(
        package_name,
        lowered_method_symbol_name(receiver_type_name, method.name)
    );
    return LoweredMethodSignature {
        .receiver_type_name = receiver_type_name,
        .method_name = method.name,
        .source_method = &method,
        .signature = lower_method_signature(
            receiver_type, method, std::move(symbol_name), record_names, choices, type_aliases
        ),
    };
}

void collect_interface_dispatch_tables(
    syntax::ModuleSyntax const& module,
    LoweringContext& context
) {
    for (auto const& implementation : module.implementations) {
        if (!implementation.interface_type.generic_arguments.empty() ||
            is_generic_receiver_pattern(implementation.receiver_type, module)) {
            continue;
        }

        auto interface_declaration = std::ranges::find_if(
            module.interfaces,
            [&](syntax::InterfaceSyntax const& candidate) {
                return candidate.name == implementation.interface_type.name &&
                    candidate.generic_parameters.empty();
            }
        );
        if (interface_declaration == module.interfaces.end()) {
            continue;
        }

        auto table = LoweredInterfaceDispatchTable {
            .interface_type_name = render_source_type_name(implementation.interface_type),
            .receiver_type_name = render_source_type_name(implementation.receiver_type),
        };
        table.symbol_name = lowered_interface_dispatch_table_symbol_name(
            module.package_name,
            table.interface_type_name,
            table.receiver_type_name
        );

        auto supported = true;
        for (auto const& interface_method : interface_declaration->methods) {
            if (!interface_method.generic_parameters.empty() ||
                interface_method.parameters.empty() ||
                interface_method.parameters.front().name != "this") {
                supported = false;
                break;
            }
            auto receiver_access = LoweredInterfaceReceiverAccess::shared;
            if (interface_method.parameters.front().type.name == "exclusive.This") {
                receiver_access = LoweredInterfaceReceiverAccess::exclusive;
            } else if (interface_method.parameters.front().type.name != "shared.This") {
                supported = false;
                break;
            }
            auto implementation_method = std::ranges::find_if(
                implementation.methods,
                [&](syntax::FunctionSyntax const& candidate) {
                    return candidate.name == interface_method.name;
                }
            );
            if (implementation_method == implementation.methods.end() ||
                !implementation_method->generic_parameters.empty()) {
                supported = false;
                break;
            }
            auto lowered_method = std::ranges::find_if(
                context.methods,
                [&](LoweredMethodSignature const& candidate) {
                    return candidate.source_method == &*implementation_method;
                }
            );
            if (lowered_method == context.methods.end() ||
                !has_supported_function_signature_types(lowered_method->signature)) {
                supported = false;
                break;
            }
            auto thunk_signature = lowered_method->signature;
            thunk_signature.symbol_name = lowered_interface_dispatch_thunk_symbol_name(
                module.package_name,
                table.interface_type_name,
                table.receiver_type_name,
                interface_method.name
            );
            thunk_signature.parameter_types.front() = "ptr";
            thunk_signature.parameter_source_type_names.front().clear();
            thunk_signature.parameter_signedness.front() = IntegerSignedness::not_integer;
            table.slots.push_back(LoweredInterfaceDispatchSlot {
                .index = table.slots.size(),
                .method_name = interface_method.name,
                .receiver_access = receiver_access,
                .thunk_symbol_name = thunk_signature.symbol_name,
                .thunk_signature = std::move(thunk_signature),
                .concrete_method_signature = lowered_method->signature,
            });
        }
        if (supported) {
            context.interface_dispatch_tables.push_back(std::move(table));
        }
    }
}

auto is_decimal_integer_text(std::string_view text) -> bool {
    if (text.empty()) {
        return false;
    }
    for (auto character : text) {
        if (character < '0' || character > '9') {
            return false;
        }
    }
    return true;
}

auto llvm_field_type_for(
    syntax::TypeSyntax const& type,
    std::unordered_set<std::string> const& record_names,
    std::unordered_map<std::string, LoweredChoiceLayout> const* choices = nullptr,
    std::unordered_map<std::string, std::string> const* type_aliases = nullptr,
    std::unordered_set<std::string> alias_path = {}
) -> std::string {
    if (type_aliases != nullptr) {
        auto alias = type_aliases->find(render_source_type_name(type));
        if (alias != type_aliases->end()) {
            if (!alias_path.insert(alias->first).second) {
                return {};
            }
            return llvm_field_type_for(
                parse_source_type_name(alias->second),
                record_names,
                choices,
                type_aliases,
                std::move(alias_path)
            );
        }
    }
    if (auto lowered_type = llvm_type_for(type); lowered_type.has_value()) {
        return std::string {*lowered_type};
    }
    if (type.name == "DynamicArray" && type.generic_arguments.size() == 1) {
        return std::string {dynamic_array_descriptor_llvm_type()};
    }
    if (type.generic_arguments.size() == 1 && view_element_source_type_name(render_source_type_name(type))) {
        return std::string {view_descriptor_llvm_type()};
    }
    auto source_type_name = render_record_type_name(type);
    if (record_names.contains(source_type_name)) {
        return lowered_record_type_name(source_type_name);
    }
    if (choices != nullptr) {
        auto choice = choices->find(render_source_type_name(type));
        if (choice != choices->end() && !choice->second.llvm_type_name.empty()) {
            return choice->second.llvm_type_name;
        }
    }
    if (type.name == "Array" && type.generic_arguments.size() == 2 &&
        is_decimal_integer_text(type.generic_arguments[1].name)) {
        auto element_type = llvm_field_type_for(
            type.generic_arguments[0], record_names, choices, type_aliases
        );
        if (!element_type.empty() && element_type != "void") {
            return "[" + type.generic_arguments[1].name + " x " + element_type + "]";
        }
    }
    if (type.name == "Maybe" && type.generic_arguments.size() == 1) {
        auto payload_type = llvm_field_type_for(
            type.generic_arguments[0], record_names, choices, type_aliases
        );
        if (payload_type == "void") {
            return "i1";
        }
        if (!payload_type.empty() && payload_type != "void") {
            return "{ i1, " + payload_type + " }";
        }
    }
    return {};
}

auto is_supported_choice_payload_llvm_type(std::string_view type) -> bool {
    return !type.empty() && type != "void";
}

auto choice_payload_storage_type(std::size_t size_bytes) -> std::string {
    return "[" + std::to_string(std::max<std::size_t>(size_bytes, 1)) + " x i8]";
}

auto choice_variant_payload_type(std::vector<LoweredChoicePayload> const& payloads) -> std::string {
    if (payloads.empty()) {
        return {};
    }
    if (payloads.size() == 1) {
        return payloads.front().llvm_type;
    }

    auto payload_type = std::string {"{ "};
    for (auto index = std::size_t {0}; index < payloads.size(); ++index) {
        if (index > 0) {
            payload_type += ", ";
        }
        payload_type += payloads[index].llvm_type;
    }
    payload_type += " }";
    return payload_type;
}

auto collect_record_layout(
    syntax::RecordSyntax const& record,
    std::unordered_set<std::string> const& record_names,
    std::unordered_map<std::string, LoweredChoiceLayout> const& choices,
    std::unordered_map<std::string, std::string> const& type_aliases
) -> LoweredRecordLayout {
    auto layout = LoweredRecordLayout {
        .name = record.name,
        .llvm_type_name = lowered_record_type_name(record.name),
    };
    layout.fields.reserve(record.fields.size());
    for (auto index = std::size_t {0}; index < record.fields.size(); ++index) {
        auto const& field = record.fields[index];
        layout.fields.push_back(LoweredRecordField {
            .name = field.name,
            .source_type_name = render_source_type_name(field.type),
            .llvm_type = llvm_field_type_for(field.type, record_names, &choices, &type_aliases),
            .index = index,
        });
    }
    return layout;
}

auto collect_instantiated_record_layout(
    syntax::TypeSyntax const& concrete_type,
    syntax::RecordSyntax const& record,
    std::unordered_set<std::string> const& record_names,
    std::unordered_map<std::string, LoweredChoiceLayout> const& choices,
    std::unordered_map<std::string, std::string> const& type_aliases
) -> LoweredRecordLayout {
    auto source_type_name = render_record_type_name(concrete_type);
    auto layout = LoweredRecordLayout {
        .name = source_type_name,
        .llvm_type_name = lowered_record_type_name(source_type_name),
    };
    auto substitutions = std::unordered_map<std::string, syntax::TypeSyntax> {};
    for (auto index = std::size_t {0}; index < record.generic_parameters.size(); ++index) {
        substitutions.emplace(record.generic_parameters[index], concrete_type.generic_arguments[index]);
    }

    layout.fields.reserve(record.fields.size());
    for (auto index = std::size_t {0}; index < record.fields.size(); ++index) {
        auto const& field = record.fields[index];
        auto substituted_type = substitute_type(field.type, substitutions);
        layout.fields.push_back(LoweredRecordField {
            .name = field.name,
            .source_type_name = render_source_type_name(substituted_type),
            .llvm_type = llvm_field_type_for(
                substituted_type, record_names, &choices, &type_aliases
            ),
            .index = index,
        });
    }
    return layout;
}

auto collect_choice_layout(
    syntax::ChoiceSyntax const& choice,
    std::unordered_set<std::string> const& record_names,
    std::unordered_map<std::string, LoweredChoiceLayout> const& choices,
    std::unordered_map<std::string, std::string> const& type_aliases,
    syntax::TypeSyntax concrete_type = {},
    LoweringContext const* sizing_context = nullptr
) -> LoweredChoiceLayout {
    auto const is_template_layout = concrete_type.name.empty();
    auto choice_type = concrete_type.name.empty()
        ? syntax::TypeSyntax {.name = choice.name}
        : std::move(concrete_type);
    if (choice_type.generic_arguments.empty()) {
        for (auto const& generic_parameter : choice.generic_parameters) {
            choice_type.generic_arguments.push_back(syntax::TypeSyntax {
                .name = generic_parameter,
            });
        }
    }
    auto substitutions = std::unordered_map<std::string, syntax::TypeSyntax> {};
    if (choice_type.generic_arguments.size() == choice.generic_parameters.size()) {
        for (auto index = std::size_t {0}; index < choice.generic_parameters.size(); ++index) {
            substitutions.emplace(choice.generic_parameters[index], choice_type.generic_arguments[index]);
        }
    }

    auto layout = LoweredChoiceLayout {
        .name = is_template_layout ? choice.name : render_source_type_name(choice_type),
        .source_type_name = render_source_type_name(choice_type),
        .generic_parameters = choice.generic_parameters,
    };
    layout.variants.reserve(choice.variants.size());
    auto payload_llvm_type = std::optional<std::string> {};
    auto max_payload_size_bytes = std::size_t {0};
    auto has_distinct_payload_types = false;
    auto missing_distinct_payload_size = std::optional<std::string> {};
    auto has_payload = false;
    auto const is_concrete_instantiation = choice.generic_parameters.empty() ||
        generic_parameter_set(choice).empty() ||
        choice_type.generic_arguments.size() == choice.generic_parameters.size();
    auto supports_payload_abi = choice.generic_parameters.empty() || is_concrete_instantiation;
    if (!supports_payload_abi) {
        layout.unsupported_abi_reason = "generic choices do not yet have a lowered choice ABI";
    }
    for (auto variant_index = std::size_t {0}; variant_index < choice.variants.size(); ++variant_index) {
        auto const& variant = choice.variants[variant_index];
        auto lowered_variant = LoweredChoiceVariant {
            .name = variant.name,
            .tag = variant_index,
        };
        lowered_variant.payloads.reserve(variant.payloads.size());
        for (auto payload_index = std::size_t {0}; payload_index < variant.payloads.size(); ++payload_index) {
            has_payload = true;
            auto const& payload = variant.payloads[payload_index];
            auto substituted_payload_type = substitute_type(payload.type, substitutions);
            auto payload_llvm = llvm_field_type_for(
                substituted_payload_type, record_names, &choices, &type_aliases
            );
            if (!is_supported_choice_payload_llvm_type(payload_llvm)) {
                supports_payload_abi = false;
                if (layout.unsupported_abi_reason.empty()) {
                    layout.unsupported_abi_reason =
                        "choice payload type '" + render_source_type_name(substituted_payload_type) +
                        "' does not yet have a lowered choice ABI";
                }
            }
            lowered_variant.payloads.push_back(LoweredChoicePayload {
                .name = payload.name,
                .source_type_name = render_source_type_name(substituted_payload_type),
                .llvm_type = std::move(payload_llvm),
                .index = payload_index,
            });
        }
        lowered_variant.lowered_payload_type = choice_variant_payload_type(lowered_variant.payloads);
        if (!lowered_variant.lowered_payload_type.empty()) {
            if (!payload_llvm_type.has_value()) {
                payload_llvm_type = lowered_variant.lowered_payload_type;
            } else if (*payload_llvm_type != lowered_variant.lowered_payload_type) {
                has_distinct_payload_types = true;
            }

            auto payload_size = sizing_context == nullptr
                ? lowered_type_size_bytes(lowered_variant.lowered_payload_type)
                : lowered_type_size_bytes(lowered_variant.lowered_payload_type, *sizing_context);
            if (!payload_size.has_value()) {
                payload_size = lowered_type_size_bytes(lowered_variant.lowered_payload_type);
            }
            if (!payload_size.has_value()) {
                missing_distinct_payload_size = lowered_variant.name;
            } else {
                max_payload_size_bytes = std::max(max_payload_size_bytes, *payload_size);
            }
        }
        layout.variants.push_back(std::move(lowered_variant));
    }
    if (supports_payload_abi && has_distinct_payload_types && missing_distinct_payload_size.has_value()) {
        supports_payload_abi = false;
        layout.unsupported_abi_reason =
            "choice variant '" + *missing_distinct_payload_size +
            "' does not yet have a finite lowered choice ABI size";
    }
    if (supports_payload_abi) {
        layout.llvm_type_name = has_payload
            ? "{ i32, " +
                (has_distinct_payload_types
                    ? choice_payload_storage_type(max_payload_size_bytes)
                    : *payload_llvm_type) +
                " }"
            : "i32";
        auto abi_size = sizing_context == nullptr
            ? lowered_type_size_bytes(layout.llvm_type_name)
            : lowered_type_size_bytes(layout.llvm_type_name, *sizing_context);
        layout.abi_size_bytes = abi_size.value_or(0);
        layout.unsupported_abi_reason.clear();
    }
    return layout;
}

void collect_all_choice_layouts(
    syntax::ModuleSyntax const& module,
    std::vector<syntax::ChoiceSyntax> const& imported_choices,
    std::vector<syntax::TypeSyntax> const& instantiated_types,
    std::unordered_map<std::string, syntax::ChoiceSyntax const*> const& generic_choices,
    std::unordered_set<std::string> const& record_names,
    LoweringContext& context,
    LoweringContext const* sizing_context = nullptr
) {
    context.choices.clear();
    for (auto const& choice : module.choices) {
        context.choices.emplace(
            choice.name,
            collect_choice_layout(
                choice, record_names, context.choices, context.type_aliases, {}, sizing_context
            )
        );
    }
    for (auto const& choice : imported_choices) {
        context.choices.emplace(
            choice.name,
            collect_choice_layout(
                choice, record_names, context.choices, context.type_aliases, {}, sizing_context
            )
        );
    }
    for (auto const& type : instantiated_types) {
        auto choice = generic_choices.find(type.name);
        if (choice == generic_choices.end()) {
            continue;
        }
        auto source_type_name = render_source_type_name(type);
        context.choices.emplace(
            source_type_name,
            collect_choice_layout(
                *choice->second,
                record_names,
                context.choices,
                context.type_aliases,
                type,
                sizing_context
            )
        );
    }
}

void collect_all_record_layouts(
    syntax::ModuleSyntax const& module,
    std::vector<syntax::RecordSyntax> const& imported_records,
    std::vector<syntax::TypeSyntax> const& instantiated_types,
    std::unordered_map<std::string, syntax::RecordSyntax const*> const& generic_records,
    std::unordered_set<std::string> const& record_names,
    LoweringContext& context
) {
    context.records.clear();
    for (auto const& record : module.records) {
        if (!record.generic_parameters.empty()) {
            continue;
        }
        context.records.emplace(
            record.name,
            collect_record_layout(record, record_names, context.choices, context.type_aliases)
        );
    }
    for (auto const& record : imported_records) {
        if (!record.generic_parameters.empty()) {
            continue;
        }
        context.records.emplace(
            record.name,
            collect_record_layout(record, record_names, context.choices, context.type_aliases)
        );
    }
    for (auto const& type : instantiated_types) {
        auto record = generic_records.find(type.name);
        if (record == generic_records.end()) {
            continue;
        }
        auto source_type_name = render_record_type_name(type);
        context.records.emplace(
            source_type_name,
            collect_instantiated_record_layout(
                type, *record->second, record_names, context.choices, context.type_aliases
            )
        );
    }
}

void project_local_aggregate_alias_layouts(
    syntax::ModuleSyntax const& module,
    LoweringContext& context
) {
    for (auto pass = std::size_t {0}; pass < module.type_aliases.size(); ++pass) {
        auto added_layout = false;
        for (auto const& alias : module.type_aliases) {
            auto const target_name = render_source_type_name(alias.aliased_type);
            if (!context.records.contains(alias.name)) {
                auto target = context.records.find(target_name);
                if (target != context.records.end()) {
                    auto layout = target->second;
                    layout.name = alias.name;
                    context.records.emplace(alias.name, std::move(layout));
                    added_layout = true;
                }
            }
            if (!context.choices.contains(alias.name)) {
                auto target = context.choices.find(target_name);
                if (target != context.choices.end()) {
                    auto layout = target->second;
                    layout.name = alias.name;
                    layout.source_type_name = alias.name;
                    context.choices.emplace(alias.name, std::move(layout));
                    added_layout = true;
                }
            }
        }
        if (!added_layout) {
            return;
        }
    }
}

}  // namespace

auto specialization_symbol_name(semantics::GenericFunctionSpecializationRequest const& request) -> std::string {
    return lowered_package_function_symbol_name(
        request.package_name,
        request.declaration_name + specialization_type_suffix(request)
    );
}

auto specialization_display_name(semantics::GenericFunctionSpecializationRequest const& request) -> std::string {
    auto name = request.declaration_name + "<";
    for (auto index = std::size_t {0}; index < request.type_arguments.size(); ++index) {
        if (index != 0) {
            name += ", ";
        }
        name += specialization_identity_text(request_type_identity(request, index), request.package_name);
    }
    return name + ">";
}

auto build_lowering_context(
    syntax::ModuleSyntax const& module,
    semantics::SemanticModuleSummary const& semantic_module,
    diagnostics::DiagnosticBag& diagnostics,
    std::vector<semantics::GenericFunctionSpecializationRequest> const& specialization_requests,
    std::vector<syntax::RecordSyntax> const& imported_records,
    std::vector<syntax::ChoiceSyntax> const& imported_choices,
    std::vector<semantics::ImportedTypeDeclarationMetadata> const& imported_types,
    std::vector<semantics::ImportedConstantDeclaration> const& imported_constants
) -> LoweringContext {
    auto context = LoweringContext {};
    context.package_name = module.package_name;
    for (auto const& fact : semantic_module.ownership_facts) {
        if (fact.origin_kind == semantics::SemanticOwnershipOriginKind::borrowed_iteration_item) {
            context.borrowed_iteration_items.push_back(fact);
        }
    }
    for (auto const& alias : module.type_aliases) {
        context.type_aliases.emplace(alias.name, render_source_type_name(alias.aliased_type));
    }
    for (auto const& imported_type : imported_types) {
        if (imported_type.lowering_alias_target.has_value()) {
            context.type_aliases.emplace(
                imported_type.local_name,
                render_source_type_name(*imported_type.lowering_alias_target)
            );
        }
    }
    auto record_names = std::unordered_set<std::string> {};
    auto generic_records = std::unordered_map<std::string, syntax::RecordSyntax const*> {};
    auto generic_choices = std::unordered_map<std::string, syntax::ChoiceSyntax const*> {};
    for (auto const& record : module.records) {
        if (!record.generic_parameters.empty()) {
            generic_records.emplace(record.name, &record);
            context.generic_record_parameters.emplace(record.name, record.generic_parameters);
            continue;
        }
        record_names.insert(record.name);
    }
    for (auto const& record : imported_records) {
        if (!record.generic_parameters.empty()) {
            generic_records.emplace(record.name, &record);
            context.generic_record_parameters.emplace(record.name, record.generic_parameters);
            continue;
        }
        record_names.insert(record.name);
    }
    for (auto const& choice : module.choices) {
        if (!choice.generic_parameters.empty() && choice.name != "Maybe") {
            generic_choices.emplace(choice.name, &choice);
        }
    }
    for (auto const& choice : imported_choices) {
        if (!choice.generic_parameters.empty() && choice.name != "Maybe") {
            generic_choices.emplace(choice.name, &choice);
        }
    }
    auto instantiated_types = collect_generic_type_instantiations(
        module,
        generic_records,
        generic_choices,
        imported_types
    );
    auto symbol_registry = ModuleSymbolRegistry {};
    for (auto const& type : instantiated_types) {
        if (generic_records.contains(type.name)) {
            record_names.insert(render_record_type_name(type));
        }
    }
    collect_all_choice_layouts(
        module, imported_choices, instantiated_types, generic_choices, record_names, context
    );
    collect_all_record_layouts(
        module, imported_records, instantiated_types, generic_records, record_names, context
    );
    project_local_aggregate_alias_layouts(module, context);
    collect_all_choice_layouts(
        module, imported_choices, instantiated_types, generic_choices, record_names, context, &context
    );
    collect_all_record_layouts(
        module, imported_records, instantiated_types, generic_records, record_names, context
    );
    project_local_aggregate_alias_layouts(module, context);
    collect_module_constants(module, imported_constants, context);

    for (auto const& function : module.functions) {
        auto symbol_name = function.name;
        if (function.visibility == syntax::Visibility::public_visibility && function.name != "main") {
            symbol_name = lowered_package_function_symbol_name(module.package_name, function.name);
        }
        auto signature = lower_contextual_function_signature(
            function.return_type,
            function.parameters,
            std::move(symbol_name),
            record_names,
            context.choices,
            context.type_aliases
        );
        signature.generic_parameters = function.generic_parameters;
        symbol_registry.register_symbol(signature.symbol_name, "source function symbol", function.line, diagnostics);
        context.functions.emplace(function.name, std::move(signature));
        context.source_functions.emplace(function.name, &function);
    }

    for (auto const& foreign_export : module.foreign_exports) {
        if (unquoted_text(foreign_export.abi) != "c") {
            continue;
        }
        auto const& function = foreign_export.function;
        if (!function.generic_parameters.empty()) {
            diagnostics.error(function.line, "generic foreign exports are not supported by lowering");
            continue;
        }
        auto symbol_name = foreign_export.external_name.empty()
            ? function.name
            : std::string {unquoted_text(foreign_export.external_name)};
        auto signature = lower_contextual_function_signature(
            function.return_type,
            function.parameters,
            std::move(symbol_name),
            record_names,
            context.choices,
            context.type_aliases
        );
        if (!has_supported_function_signature_types(signature)) {
            diagnostics.error(function.line, "foreign export function signature is not supported by lowering");
            continue;
        }
        if (!symbol_registry.register_symbol(
                signature.symbol_name,
                "foreign export",
                function.line,
                diagnostics
            )) {
            continue;
        }
        context.functions.emplace(function.name, std::move(signature));
        context.source_functions.emplace(function.name, &function);
    }

    for (auto const& function : semantic_module.functions) {
        if (function.kind != semantics::SemanticFunctionKind::imported_source_function) {
            continue;
        }
        auto parameters = std::vector<syntax::ParameterSyntax> {};
        parameters.reserve(function.parameters.size());
        for (auto const& parameter : function.parameters) {
            parameters.push_back(syntax::ParameterSyntax {
                .name = parameter.name,
                .type = parse_source_type_name(parameter.type_name),
            });
        }
        auto signature = lower_contextual_function_signature(
            parse_source_type_name(function.return_type_name),
            parameters,
            lowered_package_function_symbol_name(
                function.source_package_name,
                function.source_declaration_name
            ),
            record_names,
            context.choices,
            context.type_aliases
        );
        signature.generic_parameters = function.generic_parameters;
        if (!function.generic_parameters.empty()) {
            context.functions.emplace(function.name, std::move(signature));
            continue;
        }
        if (!has_supported_function_signature_types(signature)) {
            diagnostics.error(
                function.line == 0 ? 1 : function.line,
                "imported function '" + function.name + "' has a signature that is not supported by lowering"
            );
            continue;
        }
        if (!symbol_registry.register_symbol(
                signature.symbol_name,
                "imported function declaration",
                function.line == 0 ? 1 : function.line,
                diagnostics
            )) {
            continue;
        }
        context.functions.emplace(function.name, signature);
        context.imported_declarations.push_back(std::move(signature));
    }

    context.generic_function_specializations = collect_generic_function_specializations(
        module,
        semantic_module,
        context
    );
    append_requested_generic_function_specializations(
        module,
        specialization_requests,
        imported_types,
        context.generic_function_specializations,
        diagnostics
    );
    for (auto const& specialization_ptr : context.generic_function_specializations) {
        auto const& specialization = *specialization_ptr;
        auto symbol_name = specialization.name;
        auto const base_name = generic_specialization_base_name(specialization.name);
        auto const imported_function = base_name.has_value()
            ? std::ranges::find_if(
                  semantic_module.functions,
                  [&](semantics::SemanticFunctionSummary const& function) {
                      return function.kind == semantics::SemanticFunctionKind::imported_source_function &&
                          !function.generic_parameters.empty() &&
                          function.name == *base_name;
                  }
              )
            : semantic_module.functions.end();
        auto imported_specialization_request = std::optional<semantics::GenericFunctionSpecializationRequest> {};
        if (imported_function != semantic_module.functions.end()) {
            imported_specialization_request = specialization_request_for_imported_function(
                *imported_function,
                specialization,
                imported_types,
                module
            );
            symbol_name = imported_specialization_request
                ? specialization_symbol_name(*imported_specialization_request)
                : lowered_package_function_symbol_name(
                      imported_function->source_package_name,
                      imported_function->source_declaration_name + specialization.name.substr(base_name->size())
                  );
        } else if (
            specialization.visibility == syntax::Visibility::public_visibility &&
            specialization.name != "main"
        ) {
            symbol_name = lowered_package_function_symbol_name(module.package_name, specialization.name);
        }
        auto signature = lower_contextual_function_signature(
            specialization.return_type,
            specialization.parameters,
            std::move(symbol_name),
            record_names,
            context.choices,
            context.type_aliases
        );
        signature.generic_parameters = specialization.generic_parameters;
        record_dynamic_array_descriptor_parameter_types(specialization, signature, true);
        if (!has_supported_function_signature_types(signature)) {
            if (imported_function != semantic_module.functions.end()) {
                diagnostics.error(
                    specialization.line == 0 ? 1 : specialization.line,
                    "imported generic function '" + *base_name +
                        "' specialization has a signature that is not supported by lowering"
                );
            }
            continue;
        }
        if (!symbol_registry.register_symbol(
                signature.symbol_name,
                "generated generic function specialization",
                specialization.line,
                diagnostics
            )) {
            continue;
        }
        context.functions[specialization.name] = signature;
        if (imported_function != semantic_module.functions.end()) {
            context.imported_declarations.push_back(signature);
            context.imported_generic_function_specialization_names.insert(specialization.name);
            if (imported_specialization_request.has_value() &&
                !std::ranges::any_of(
                    context.generic_function_specialization_requests,
                    [&](semantics::GenericFunctionSpecializationRequest const& existing) {
                        return same_specialization_request(existing, *imported_specialization_request);
                    }
                )) {
                context.generic_function_specialization_requests.push_back(
                    std::move(*imported_specialization_request)
                );
            }
        }
    }

    for (auto const& implementation : module.implementations) {
        auto receiver_type_name = render_source_type_name(implementation.receiver_type);
        for (auto const& method : implementation.methods) {
            auto lowered_method = collect_method_signature(
                    module.package_name,
                    implementation.receiver_type,
                    receiver_type_name,
                    method,
                    record_names,
                    context.choices,
                    context.type_aliases
            );
            if (!is_uninstantiated_generic_function(method) &&
                !is_generic_receiver_pattern(implementation.receiver_type, module)) {
                symbol_registry.register_symbol(
                    lowered_method.signature.symbol_name,
                    "generated method symbol",
                    method.line,
                    diagnostics
                );
            }
            context.methods.push_back(std::move(lowered_method));
        }
    }

    for (auto const& extension : module.extensions) {
        auto receiver_type_name = render_source_type_name(extension.receiver_type);
        for (auto const& method : extension.methods) {
            auto lowered_method = collect_method_signature(
                    module.package_name,
                    extension.receiver_type,
                    receiver_type_name,
                    method,
                    record_names,
                    context.choices,
                    context.type_aliases
            );
            if (!is_uninstantiated_generic_function(method) &&
                !is_generic_receiver_pattern(extension.receiver_type, module)) {
                symbol_registry.register_symbol(
                    lowered_method.signature.symbol_name,
                    "generated method symbol",
                    method.line,
                    diagnostics
                );
            }
            context.methods.push_back(std::move(lowered_method));
        }
    }

    collect_interface_dispatch_tables(module, context);

    auto generic_method_specializations = collect_generic_method_specializations(module, context.functions);
    for (auto& specialization : generic_method_specializations) {
        if (specialization.method == nullptr) {
            continue;
        }
        specialization.symbol_name = lowered_package_method_symbol_name(
            module.package_name,
            specialization.symbol_name
        );
        auto receiver_type = parse_source_type_name(specialization.receiver_type_name);
        auto signature = lower_method_signature(
            receiver_type,
            *specialization.method,
            specialization.symbol_name,
            record_names,
            context.choices,
            context.type_aliases
        );
        record_dynamic_array_descriptor_parameter_types(*specialization.method, signature);
        if (!has_supported_function_signature_types(signature)) {
            continue;
        }
        if (!symbol_registry.register_symbol(
                signature.symbol_name,
                "generated method symbol",
                specialization.method->line,
                diagnostics
            )) {
            continue;
        }
        context.methods.push_back(LoweredMethodSignature {
            .receiver_type_name = specialization.receiver_type_name,
            .method_name = specialization.method_name,
            .source_method = specialization.source_method,
            .signature = std::move(signature),
        });
        context.generic_method_specializations.push_back(std::move(specialization));
    }

    for (auto const& foreign_import : module.foreign_imports) {
        if (unquoted_text(foreign_import.abi) != "c") {
            continue;
        }
        for (auto const& function : foreign_import.functions) {
            auto symbol_name = function.external_name.empty()
                ? function.name
                : std::string(unquoted_text(function.external_name));
            if (!symbol_registry.validate_foreign_declaration(symbol_name, function.line, diagnostics)) {
                continue;
            }
            auto const* adapter = find_c_abi_adapter(symbol_name);
            auto signature = lower_contextual_function_signature(
                function.return_type,
                function.parameters,
                std::move(symbol_name),
                record_names,
                context.choices,
                context.type_aliases
            );
            if (adapter != nullptr) {
                auto validation = apply_c_abi_adapter(signature, *adapter);
                if (validation.error == CAbiAdapterValidationError::invalid_fixed_prefix) {
                    diagnostics.error(
                        1,
                        "foreign symbol '" + signature.symbol_name +
                            "' does not match the required fixed C ABI prefix"
                    );
                    continue;
                }
                if (validation.error == CAbiAdapterValidationError::unsupported_trailing_parameter) {
                    diagnostics.error(
                        1,
                        "foreign symbol '" + signature.symbol_name + "' parameter '" +
                            function.parameters[validation.parameter_index].name +
                            "' has no supported C variadic ABI representation"
                    );
                    continue;
                }
            }
            if (!has_supported_function_signature_types(signature)) {
                continue;
            }
            context.functions.emplace(function.name, signature);
            context.foreign_declarations.push_back(std::move(signature));
        }
    }

    return context;
}

auto build_lowering_context(
    syntax::ModuleSyntax const& module,
    diagnostics::DiagnosticBag& diagnostics
) -> LoweringContext {
    return build_lowering_context(module, semantics::SemanticModuleSummary {}, diagnostics);
}

auto find_lowered_method_signature(
    LoweringContext const& context,
    std::string_view receiver_type_name,
    std::string_view method_name
) -> LoweredMethodLookup {
    auto const* match = static_cast<LoweredMethodSignature const*>(nullptr);
    for (auto const& method : context.methods) {
        if (method.receiver_type_name != receiver_type_name || method.method_name != method_name) {
            continue;
        }
        if (match != nullptr) {
            return LoweredMethodLookup {
                .result = LoweredMethodLookupResult::ambiguous,
            };
        }
        match = &method;
    }

    if (match == nullptr) {
        return {};
    }
    return LoweredMethodLookup {
        .result = LoweredMethodLookupResult::found,
        .method = match,
    };
}

auto lowered_method_symbol_name(
    std::string_view receiver_type_name,
    std::string_view method_name
) -> std::string {
    auto symbol = std::string {"method."};
    auto append_sanitized = [&symbol](std::string_view text) {
        for (auto character : text) {
            if ((character >= 'a' && character <= 'z') ||
                (character >= 'A' && character <= 'Z') ||
                (character >= '0' && character <= '9') ||
                character == '_') {
                symbol.push_back(character);
                continue;
            }
            symbol.push_back('_');
        }
    };
    append_sanitized(receiver_type_name);
    symbol += ".";
    append_sanitized(method_name);
    return symbol;
}

auto lowered_package_method_symbol_name(
    std::string_view package_name,
    std::string_view method_symbol_name
) -> std::string {
    if (package_name.empty()) {
        return std::string {method_symbol_name};
    }
    auto symbol = "__orison_method." + std::string {package_name} + ".";
    constexpr auto method_prefix = std::string_view {"method."};
    symbol += method_symbol_name.starts_with(method_prefix)
        ? method_symbol_name.substr(method_prefix.size())
        : method_symbol_name;
    return symbol;
}

auto lowered_interface_dispatch_table_symbol_name(
    std::string_view package_name,
    std::string_view interface_type_name,
    std::string_view receiver_type_name
) -> std::string {
    auto symbol = std::string {"__orison_interface_dispatch."};
    auto append_sanitized = [&symbol](std::string_view text) {
        for (auto character : text) {
            if ((character >= 'a' && character <= 'z') ||
                (character >= 'A' && character <= 'Z') ||
                (character >= '0' && character <= '9') ||
                character == '_') {
                symbol.push_back(character);
                continue;
            }
            symbol.push_back('_');
        }
    };
    if (!package_name.empty()) {
        append_sanitized(package_name);
        symbol += ".";
    }
    append_sanitized(interface_type_name);
    symbol += ".for.";
    append_sanitized(receiver_type_name);
    return symbol;
}

auto lowered_interface_dispatch_thunk_symbol_name(
    std::string_view package_name,
    std::string_view interface_type_name,
    std::string_view receiver_type_name,
    std::string_view method_name
) -> std::string {
    auto symbol = lowered_interface_dispatch_table_symbol_name(
        package_name,
        interface_type_name,
        receiver_type_name
    );
    symbol += ".";
    for (auto character : method_name) {
        if ((character >= 'a' && character <= 'z') ||
            (character >= 'A' && character <= 'Z') ||
            (character >= '0' && character <= '9') ||
            character == '_') {
            symbol.push_back(character);
            continue;
        }
        symbol.push_back('_');
    }
    return symbol;
}

auto lowered_record_type_name(std::string_view record_name) -> std::string {
    auto type_name = std::string {"%record."};
    for (auto character : record_name) {
        if ((character >= 'a' && character <= 'z') ||
            (character >= 'A' && character <= 'Z') ||
            (character >= '0' && character <= '9') ||
            character == '_') {
            type_name.push_back(character);
            continue;
        }
        type_name.push_back('_');
    }
    return type_name;
}

auto find_lowered_choice_layout_by_llvm_type(
    LoweringContext const& context,
    std::string_view llvm_type
) -> LoweredChoiceLayout const* {
    auto const* match = static_cast<LoweredChoiceLayout const*>(nullptr);
    for (auto const& [choice_name, layout] : context.choices) {
        (void)choice_name;
        if (layout.llvm_type_name != llvm_type) {
            continue;
        }
        if (match != nullptr) {
            return nullptr;
        }
        match = &layout;
    }
    return match;
}

}  // namespace orison::lowering
