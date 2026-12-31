#include "orison/lowering/generic_call_resolution.hpp"

#include "orison/lowering/member_call_receiver.hpp"
#include "orison/lowering/source_type_queries.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace orison::lowering {
namespace {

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

auto generic_parameter_set(std::vector<std::string> const& generic_parameters) -> std::unordered_set<std::string> {
    auto parameters = std::unordered_set<std::string> {};
    for (auto const& parameter : generic_parameters) {
        parameters.insert(parameter);
    }
    return parameters;
}

void collect_leaf_type_names(syntax::TypeSyntax const& type, std::vector<std::string>& names) {
    if (type.generic_arguments.empty()) {
        if (!type.name.empty() && !std::ranges::contains(names, type.name)) {
            names.push_back(type.name);
        }
        return;
    }
    for (auto const& argument : type.generic_arguments) {
        collect_leaf_type_names(argument, names);
    }
}

auto generic_method_parameter_set(
    syntax::TypeSyntax const& receiver_type,
    syntax::FunctionSyntax const& method
) -> std::unordered_set<std::string> {
    auto parameters = method.generic_parameters;
    collect_leaf_type_names(receiver_type, parameters);
    return generic_parameter_set(parameters);
}

auto unify_generic_type(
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
        if (!unify_generic_type(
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

auto infer_generic_record_constructor_source_type(
    syntax::ExpressionSyntax const& expression,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::string> {
    if (resolver.generic_records == nullptr ||
        expression.kind != syntax::ExpressionKind::call ||
        expression.left == nullptr ||
        expression.left->kind != syntax::ExpressionKind::name) {
        return std::nullopt;
    }

    auto record = resolver.generic_records->find(expression.left->text);
    if (record == resolver.generic_records->end() ||
        record->second->fields.size() != expression.arguments.size()) {
        return std::nullopt;
    }

    auto substitutions = std::unordered_map<std::string, syntax::TypeSyntax> {};
    auto parameters = generic_parameter_set(record->second->generic_parameters);
    for (auto index = std::size_t {0}; index < expression.arguments.size(); ++index) {
        auto argument_source_type = source_type_name_for_generic_call_argument(expression.arguments[index], resolver);
        if (!argument_source_type.has_value() ||
            !unify_generic_type(
                record->second->fields[index].type,
                parse_source_type_name(*argument_source_type),
                parameters,
                substitutions
            )) {
            return std::nullopt;
        }
    }

    auto concrete = syntax::TypeSyntax {.name = record->second->name};
    concrete.generic_arguments.reserve(record->second->generic_parameters.size());
    for (auto const& parameter : record->second->generic_parameters) {
        auto substitution = substitutions.find(parameter);
        if (substitution == substitutions.end()) {
            return std::nullopt;
        }
        concrete.generic_arguments.push_back(substitution->second);
    }
    return render_source_type_name(concrete);
}

auto infer_generic_record_constructor_source_type_from_lowering_context(
    syntax::ExpressionSyntax const& expression,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::string> {
    if (resolver.lowering_context == nullptr ||
        expression.kind != syntax::ExpressionKind::call ||
        expression.left == nullptr ||
        expression.left->kind != syntax::ExpressionKind::name) {
        return std::nullopt;
    }

    auto generic_record = resolver.lowering_context->generic_record_parameters.find(expression.left->text);
    if (generic_record == resolver.lowering_context->generic_record_parameters.end() ||
        generic_record->second.size() != expression.arguments.size()) {
        return std::nullopt;
    }

    auto concrete = syntax::TypeSyntax {.name = expression.left->text};
    concrete.generic_arguments.reserve(expression.arguments.size());
    for (auto const& argument : expression.arguments) {
        auto argument_source_type = source_type_name_for_generic_call_argument(argument, resolver);
        if (!argument_source_type.has_value()) {
            return std::nullopt;
        }
        concrete.generic_arguments.push_back(parse_source_type_name(*argument_source_type));
    }
    return render_source_type_name(concrete);
}

auto infer_concrete_record_member_source_type(
    syntax::ExpressionSyntax const& expression,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::string> {
    if (resolver.concrete_records == nullptr ||
        expression.kind != syntax::ExpressionKind::member_access ||
        expression.left == nullptr) {
        return std::nullopt;
    }

    auto base_source_type = source_type_name_for_generic_call_argument(*expression.left, resolver);
    if (!base_source_type.has_value()) {
        return std::nullopt;
    }

    auto record = resolver.concrete_records->find(*base_source_type);
    if (record == resolver.concrete_records->end()) {
        return std::nullopt;
    }
    for (auto const& field : record->second->fields) {
        if (field.name == expression.text) {
            return render_source_type_name(field.type);
        }
    }
    return std::nullopt;
}

auto infer_indexed_sequence_source_type(
    syntax::ExpressionSyntax const& expression,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::string> {
    if (expression.kind != syntax::ExpressionKind::index_access ||
        expression.left == nullptr ||
        expression.arguments.size() != 1) {
        return std::nullopt;
    }

    auto base_source_type = source_type_name_for_generic_call_argument(*expression.left, resolver);
    if (!base_source_type.has_value()) {
        return std::nullopt;
    }

    if (auto element_source_type = array_element_source_type_name(*base_source_type)) {
        return element_source_type;
    }
    if (auto element_source_type = dynamic_array_element_source_type_name(*base_source_type)) {
        return element_source_type;
    }
    return std::nullopt;
}

struct GenericBindingConflict {
    std::string parameter_name;
    std::string expected_source_type;
    std::string actual_source_type;
};

auto unify_generic_type_with_conflict(
    syntax::TypeSyntax const& pattern,
    syntax::TypeSyntax const& actual,
    std::unordered_set<std::string> const& generic_parameters,
    std::unordered_map<std::string, syntax::TypeSyntax>& substitutions,
    GenericBindingConflict& conflict
) -> bool {
    if (pattern.generic_arguments.empty() && generic_parameters.contains(pattern.name)) {
        auto existing = substitutions.find(pattern.name);
        if (existing == substitutions.end()) {
            substitutions.emplace(pattern.name, actual);
            return true;
        }
        auto existing_name = render_source_type_name(existing->second);
        auto actual_name = render_source_type_name(actual);
        if (existing_name == actual_name) {
            return true;
        }
        conflict = GenericBindingConflict {
            .parameter_name = pattern.name,
            .expected_source_type = std::move(existing_name),
            .actual_source_type = std::move(actual_name),
        };
        return false;
    }

    if (pattern.name != actual.name || pattern.generic_arguments.size() != actual.generic_arguments.size()) {
        return false;
    }
    for (auto index = std::size_t {0}; index < pattern.generic_arguments.size(); ++index) {
        if (!unify_generic_type_with_conflict(
                pattern.generic_arguments[index],
                actual.generic_arguments[index],
                generic_parameters,
                substitutions,
                conflict
            )) {
            return false;
        }
    }
    return true;
}

auto generic_binding_conflict_detail(
    std::string_view function_name,
    std::vector<std::string_view> parameter_type_names,
    std::vector<std::string> const& generic_parameter_names,
    syntax::ExpressionSyntax const& expression,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::string> {
    if (generic_parameter_names.empty() || parameter_type_names.size() != expression.arguments.size()) {
        return std::nullopt;
    }

    auto generic_parameters = generic_parameter_set(generic_parameter_names);
    auto substitutions = std::unordered_map<std::string, syntax::TypeSyntax> {};
    for (auto index = std::size_t {0}; index < expression.arguments.size(); ++index) {
        auto source_type_name = source_type_name_for_generic_call_argument(expression.arguments[index], resolver);
        if (!source_type_name.has_value()) {
            continue;
        }

        auto conflict = GenericBindingConflict {};
        if (!unify_generic_type_with_conflict(
                parse_source_type_name(parameter_type_names[index]),
                parse_source_type_name(*source_type_name),
                generic_parameters,
                substitutions,
                conflict
            )) {
            if (conflict.parameter_name.empty()) {
                continue;
            }
            return std::string {function_name} + " argument " + std::to_string(index + 1) +
                " conflicts with generic parameter '" + conflict.parameter_name + "': expected " +
                conflict.expected_source_type + ", got " + conflict.actual_source_type;
        }
    }

    return std::nullopt;
}

auto generic_binding_conflict_detail(
    syntax::FunctionSyntax const& function,
    syntax::ExpressionSyntax const& expression,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::string> {
    auto rendered_parameter_types = std::vector<std::string> {};
    auto parameter_type_names = std::vector<std::string_view> {};
    rendered_parameter_types.reserve(function.parameters.size());
    parameter_type_names.reserve(function.parameters.size());
    for (auto const& parameter : function.parameters) {
        rendered_parameter_types.push_back(render_source_type_name(parameter.type));
        parameter_type_names.push_back(rendered_parameter_types.back());
    }
    return generic_binding_conflict_detail(
        function.name,
        parameter_type_names,
        function.generic_parameters,
        expression,
        resolver
    );
}

auto generic_binding_conflict_detail(
    LoweredFunctionSignature const& signature,
    syntax::ExpressionSyntax const& expression,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::string> {
    auto parameter_type_names = std::vector<std::string_view> {};
    parameter_type_names.reserve(signature.parameter_source_type_names.size());
    for (auto const& parameter_type_name : signature.parameter_source_type_names) {
        parameter_type_names.push_back(parameter_type_name);
    }
    return generic_binding_conflict_detail(
        signature.symbol_name,
        parameter_type_names,
        signature.generic_parameters,
        expression,
        resolver
    );
}

auto join_candidate_symbols(std::vector<std::string> const& symbols) -> std::string {
    auto joined = std::string {};
    for (auto index = std::size_t {0}; index < symbols.size(); ++index) {
        if (index > 0) {
            joined += ", ";
        }
        joined += symbols[index];
    }
    return joined;
}

}  // namespace

// Expand only dimensions requested by the pattern. A bare T retains its alias.
void resolve_array_argument(
    syntax::TypeSyntax const& pattern,
    syntax::TypeSyntax& actual,
    GenericCallSourceResolver const& resolver
) {
    if (pattern.name != "Array" || pattern.generic_arguments.size() != 2) {
        return;
    }
    if (actual.generic_arguments.empty()) {
        if (resolver.lowering_context) {
            auto resolved = resolved_source_type_alias_name(actual.name, *resolver.lowering_context);
            if (resolved) {
                actual = parse_source_type_name(*resolved);
            }
        } else if (resolver.module) {
            auto const& aliases = resolver.module->type_aliases;
            for (auto remaining = aliases.size(); remaining && actual.generic_arguments.empty(); --remaining) {
                auto alias = std::ranges::find(aliases, actual.name, &syntax::TypeAliasSyntax::name);
                if (alias == aliases.end()) {
                    break;
                }
                actual = alias->aliased_type;
            }
        }
    }
    if (actual.name == "Array" && actual.generic_arguments.size() == 2) {
        resolve_array_argument(pattern.generic_arguments.front(), actual.generic_arguments.front(), resolver);
    }
}

auto generic_specialization_base_name(std::string_view symbol_name) -> std::optional<std::string> {
    auto delimiter = symbol_name.find("__");
    if (delimiter == std::string_view::npos) {
        return std::nullopt;
    }
    return std::string {symbol_name.substr(0, delimiter)};
}

auto source_type_name_for_generic_call_argument(
    syntax::ExpressionSyntax const& expression,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::string> {
    if (resolver.lowering_context != nullptr && resolver.state != nullptr) {
        if (auto source_type = source_type_name_for_expression(expression, *resolver.lowering_context, *resolver.state)) {
            return source_type;
        }
    }

    if (expression.kind == syntax::ExpressionKind::name) {
        if (resolver.local_source_types == nullptr) {
            return std::nullopt;
        }
        auto source_type = resolver.local_source_types->find(expression.text);
        if (source_type != resolver.local_source_types->end()) {
            return source_type->second;
        }
        return std::nullopt;
    }

    if (expression.kind == syntax::ExpressionKind::cast && !expression.text.empty()) {
        return expression.text;
    }

    if (expression.kind == syntax::ExpressionKind::boolean_literal) {
        return "Bool";
    }

    if (expression.kind == syntax::ExpressionKind::string_literal) {
        return "Text";
    }

    if (auto member_source_type = infer_concrete_record_member_source_type(expression, resolver)) {
        return member_source_type;
    }

    if (auto indexed_source_type = infer_indexed_sequence_source_type(expression, resolver)) {
        return indexed_source_type;
    }

    if (expression.kind == syntax::ExpressionKind::ternary &&
        expression.right != nullptr &&
        expression.alternate != nullptr) {
        auto then_source_type = source_type_name_for_generic_call_argument(*expression.right, resolver);
        auto else_source_type = source_type_name_for_generic_call_argument(*expression.alternate, resolver);
        if (!then_source_type.has_value() || !else_source_type.has_value() ||
            *then_source_type != *else_source_type) {
            return std::nullopt;
        }
        return then_source_type;
    }

    if (expression.kind != syntax::ExpressionKind::call ||
        expression.left == nullptr ||
        expression.left->kind != syntax::ExpressionKind::name) {
        return std::nullopt;
    }

    if (resolver.record_names != nullptr &&
        resolver.record_names->contains(expression.left->text)) {
        return expression.left->text;
    }

    if (auto record_constructor_type = infer_generic_record_constructor_source_type(expression, resolver)) {
        return record_constructor_type;
    }

    if (auto record_constructor_type =
            infer_generic_record_constructor_source_type_from_lowering_context(expression, resolver)) {
        return record_constructor_type;
    }

    if (resolver.generic_functions != nullptr) {
        auto generic_function = resolver.generic_functions->find(expression.left->text);
        if (generic_function != resolver.generic_functions->end()) {
            auto substitutions = bind_generic_function_call_substitutions(
                *generic_function->second,
                expression,
                resolver
            );
            if (!substitutions.has_value()) {
                return std::nullopt;
            }
            return render_source_type_name(substitute_type(generic_function->second->return_type, *substitutions));
        }
    }

    if (resolver.functions != nullptr) {
        auto source_function = resolver.functions->find(expression.left->text);
        if (source_function != resolver.functions->end() &&
            !source_function->second.source_return_type_name.empty()) {
            return source_function->second.source_return_type_name;
        }
    }
    return std::nullopt;
}

auto generic_call_argument_inference_failure_detail(
    syntax::ExpressionSyntax const& expression,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::string> {
    if (expression.kind != syntax::ExpressionKind::call ||
        expression.left == nullptr ||
        expression.left->kind != syntax::ExpressionKind::name) {
        return std::nullopt;
    }

    for (auto index = std::size_t {0}; index < expression.arguments.size(); ++index) {
        auto const& argument = expression.arguments[index];
        if (argument.kind != syntax::ExpressionKind::ternary ||
            argument.right == nullptr ||
            argument.alternate == nullptr) {
            continue;
        }

        auto then_source_type = source_type_name_for_generic_call_argument(*argument.right, resolver);
        auto else_source_type = source_type_name_for_generic_call_argument(*argument.alternate, resolver);
        if (then_source_type.has_value() &&
            else_source_type.has_value() &&
            *then_source_type != *else_source_type) {
            return expression.left->text + " argument " + std::to_string(index + 1) +
                " has incompatible ternary arm source types: " +
                *then_source_type + " and " + *else_source_type;
        }
    }

    if (resolver.generic_functions != nullptr) {
        auto generic_function = resolver.generic_functions->find(expression.left->text);
        if (generic_function != resolver.generic_functions->end()) {
            if (auto detail = generic_binding_conflict_detail(*generic_function->second, expression, resolver)) {
                return detail;
            }
        }
    }

    if (resolver.functions != nullptr) {
        auto function = resolver.functions->find(expression.left->text);
        if (function != resolver.functions->end()) {
            if (auto detail = generic_binding_conflict_detail(function->second, expression, resolver)) {
                return detail;
            }
        }
    }

    if (resolver.lowering_context != nullptr) {
        auto function = resolver.lowering_context->functions.find(expression.left->text);
        if (function != resolver.lowering_context->functions.end()) {
            if (auto detail = generic_binding_conflict_detail(function->second, expression, resolver)) {
                return detail;
            }
        }
    }

    return std::nullopt;
}

auto bind_generic_function_call_substitutions(
    syntax::FunctionSyntax const& function,
    syntax::ExpressionSyntax const& call,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::unordered_map<std::string, syntax::TypeSyntax>> {
    if (function.generic_parameters.empty() || call.arguments.size() != function.parameters.size()) {
        return std::nullopt;
    }

    auto generic_parameters = generic_parameter_set(function.generic_parameters);
    auto substitutions = std::unordered_map<std::string, syntax::TypeSyntax> {};
    for (auto index = std::size_t {0}; index < call.arguments.size(); ++index) {
        auto source_type_name = source_type_name_for_generic_call_argument(call.arguments[index], resolver);
        if (!source_type_name.has_value()) {
            return std::nullopt;
        }
        auto actual = parse_source_type_name(*source_type_name);
        resolve_array_argument(function.parameters[index].type, actual, resolver);
        if (!unify_generic_type(
                function.parameters[index].type,
                actual,
                generic_parameters,
                substitutions
            )) {
            return std::nullopt;
        }
    }

    for (auto const& generic_parameter : function.generic_parameters) {
        if (!substitutions.contains(generic_parameter)) {
            return std::nullopt;
        }
    }
    return substitutions;
}

auto bind_generic_method_call_substitutions(
    syntax::TypeSyntax const& receiver_type,
    syntax::FunctionSyntax const& method,
    syntax::ExpressionSyntax const& call,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::unordered_map<std::string, syntax::TypeSyntax>> {
    auto generic_parameters = generic_method_parameter_set(receiver_type, method);
    if (generic_parameters.empty() ||
        call.left == nullptr ||
        call.left->left == nullptr ||
        call.arguments.size() + 1 != method.parameters.size()) {
        return std::nullopt;
    }

    auto actual_receiver_type = source_type_name_for_generic_call_argument(*call.left->left, resolver);
    if (!actual_receiver_type.has_value()) {
        return std::nullopt;
    }

    auto substitutions = std::unordered_map<std::string, syntax::TypeSyntax> {};
    if (!unify_generic_type(
            receiver_type,
            parse_source_type_name(*actual_receiver_type),
            generic_parameters,
            substitutions
        )) {
        return std::nullopt;
    }

    for (auto index = std::size_t {0}; index < call.arguments.size(); ++index) {
        auto source_type_name = source_type_name_for_generic_call_argument(call.arguments[index], resolver);
        if (!source_type_name.has_value()) {
            return std::nullopt;
        }
        auto actual = parse_source_type_name(*source_type_name);
        resolve_array_argument(method.parameters[index + 1].type, actual, resolver);
        if (!unify_generic_type(
                method.parameters[index + 1].type,
                actual,
                generic_parameters,
                substitutions
            )) {
            return std::nullopt;
        }
    }

    for (auto const& generic_parameter : method.generic_parameters) {
        if (!substitutions.contains(generic_parameter)) {
            return std::nullopt;
        }
    }
    return substitutions;
}

auto call_arguments_match_source_types(
    syntax::ExpressionSyntax const& expression,
    LoweredFunctionSignature const& signature,
    GenericCallSourceResolver const& resolver
) -> bool {
    if (signature.parameter_source_type_names.size() != expression.arguments.size()) {
        return false;
    }

    for (auto index = std::size_t {0}; index < expression.arguments.size(); ++index) {
        auto const& expected_source_type = signature.parameter_source_type_names[index];
        if (expected_source_type.empty()) {
            return false;
        }
        auto actual_source_type = source_type_name_for_generic_call_argument(expression.arguments[index], resolver);
        if (!actual_source_type) {
            return false;
        }
        if (*actual_source_type != expected_source_type) {
            if (!resolver.lowering_context || !expression.left || !expected_source_type.starts_with("Array<")) {
                return false;
            }
            auto const& functions = resolver.lowering_context->functions;
            auto function = functions.find(expression.left->text);
            if (function == functions.end() || index >= function->second.parameter_source_type_names.size()) {
                return false;
            }
            auto actual = parse_source_type_name(*actual_source_type);
            auto pattern = parse_source_type_name(function->second.parameter_source_type_names[index]);
            resolve_array_argument(pattern, actual, resolver);
            if (render_source_type_name(actual) != expected_source_type) {
                return false;
            }
        }
    }
    return true;
}

auto method_call_arguments_match_source_types(
    syntax::ExpressionSyntax const& expression,
    LoweredMethodSignature const& method,
    GenericCallSourceResolver const& resolver
) -> bool {
    auto const& signature = method.signature;
    if (signature.parameter_source_type_names.size() != expression.arguments.size() + 1) {
        return false;
    }

    for (auto index = std::size_t {0}; index < expression.arguments.size(); ++index) {
        auto const& expected_source_type = signature.parameter_source_type_names[index + 1];
        if (expected_source_type.empty()) {
            return false;
        }
        auto actual_source_type = source_type_name_for_generic_call_argument(expression.arguments[index], resolver);
        if (!actual_source_type) {
            return false;
        }
        if (*actual_source_type != expected_source_type) {
            if (!method.source_method || index + 1 >= method.source_method->parameters.size() ||
                !expected_source_type.starts_with("Array<")) {
                return false;
            }
            auto actual = parse_source_type_name(*actual_source_type);
            resolve_array_argument(method.source_method->parameters[index + 1].type, actual, resolver);
            if (render_source_type_name(actual) != expected_source_type) {
                return false;
            }
        }
    }
    return true;
}

auto find_matching_generic_specialization(
    std::string_view function_name,
    syntax::ExpressionSyntax const& expression,
    std::string_view expected_llvm_type,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> LoweredFunctionSignature const* {
    auto resolver = GenericCallSourceResolver {
        .lowering_context = &context,
        .state = &state,
    };
    auto const* match = static_cast<LoweredFunctionSignature const*>(nullptr);
    for (auto const& specialization : context.generic_function_specializations) {
        auto base_name = generic_specialization_base_name(specialization->name);
        if (!base_name.has_value() || *base_name != function_name) {
            continue;
        }
        auto signature = context.functions.find(specialization->name);
        if (signature == context.functions.end() ||
            signature->second.return_type != expected_llvm_type ||
            signature->second.parameter_types.size() != expression.arguments.size() ||
            !call_arguments_match_source_types(expression, signature->second, resolver)) {
            continue;
        }
        if (match != nullptr) {
            return nullptr;
        }
        match = &signature->second;
    }
    return match;
}

auto infer_generic_function_specialization(
    std::string_view function_name,
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> LoweredFunctionSignature const* {
    auto resolver = GenericCallSourceResolver {
        .lowering_context = &context,
        .state = &state,
    };
    auto const* match = static_cast<LoweredFunctionSignature const*>(nullptr);
    for (auto const& specialization : context.generic_function_specializations) {
        auto base_name = generic_specialization_base_name(specialization->name);
        if (!base_name.has_value() || *base_name != function_name) {
            continue;
        }
        auto signature = context.functions.find(specialization->name);
        if (signature == context.functions.end() ||
            signature->second.parameter_types.size() != expression.arguments.size() ||
            !has_supported_function_signature_types(signature->second) ||
            !call_arguments_match_source_types(expression, signature->second, resolver)) {
            continue;
        }
        if (match != nullptr) {
            return nullptr;
        }
        match = &signature->second;
    }
    return match;
}

auto generic_specialization_source_ambiguity_detail(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> std::optional<std::string> {
    auto resolver = GenericCallSourceResolver {
        .lowering_context = &context,
        .state = &state,
    };
    auto candidates = std::vector<std::string> {};
    if (expression.kind == syntax::ExpressionKind::call &&
        expression.left != nullptr &&
        expression.left->kind == syntax::ExpressionKind::name) {
        auto const& function_name = expression.left->text;
        for (auto const& specialization : context.generic_function_specializations) {
            auto base_name = generic_specialization_base_name(specialization->name);
            if (!base_name.has_value() || *base_name != function_name) {
                continue;
            }
            auto signature = context.functions.find(specialization->name);
            if (signature == context.functions.end() ||
                signature->second.parameter_types.size() != expression.arguments.size() ||
                !has_supported_function_signature_types(signature->second) ||
                !call_arguments_match_source_types(expression, signature->second, resolver)) {
                continue;
            }
            candidates.push_back(signature->second.symbol_name);
        }
        if (candidates.size() >= 2) {
            return function_name + " matches multiple generic specializations: " +
                join_candidate_symbols(candidates);
        }
    }

    if (expression.kind == syntax::ExpressionKind::call &&
        expression.left != nullptr &&
        expression.left->kind == syntax::ExpressionKind::member_access) {
        auto receiver = infer_member_call_receiver(expression, context, state);
        if (receiver.result == MemberCallReceiverInferenceResult::found) {
            for (auto const& method : context.methods) {
                if (method.receiver_type_name != receiver.receiver_type_name ||
                    method.method_name != receiver.method_name ||
                    method.signature.parameter_types.size() != expression.arguments.size() + 1 ||
                    method.signature.parameter_source_type_names.empty() ||
                    method.signature.parameter_source_type_names.front() != receiver.receiver_type_name ||
                    !has_supported_function_signature_types(method.signature) ||
                    !method_call_arguments_match_source_types(expression, method, resolver)) {
                    continue;
                }
                candidates.push_back(method.signature.symbol_name);
            }
            if (candidates.size() >= 2) {
                return receiver.receiver_type_name + "." + receiver.method_name +
                    " matches multiple generic method specializations: " +
                    join_candidate_symbols(candidates);
            }
        }
    }

    if (expression.left != nullptr) {
        if (auto detail = generic_specialization_source_ambiguity_detail(*expression.left, context, state)) {
            return detail;
        }
    }
    for (auto const& argument : expression.arguments) {
        if (auto detail = generic_specialization_source_ambiguity_detail(argument, context, state)) {
            return detail;
        }
    }
    if (expression.right != nullptr) {
        if (auto detail = generic_specialization_source_ambiguity_detail(*expression.right, context, state)) {
            return detail;
        }
    }
    if (expression.alternate != nullptr) {
        if (auto detail = generic_specialization_source_ambiguity_detail(*expression.alternate, context, state)) {
            return detail;
        }
    }
    return std::nullopt;
}

auto generic_specialization_ambiguity_detail(
    std::string_view function_name,
    syntax::ExpressionSyntax const& expression,
    std::string_view expected_llvm_type,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> std::optional<std::string> {
    auto resolver = GenericCallSourceResolver {
        .lowering_context = &context,
        .state = &state,
    };
    auto candidates = std::vector<std::string> {};
    for (auto const& specialization : context.generic_function_specializations) {
        auto base_name = generic_specialization_base_name(specialization->name);
        if (!base_name.has_value() || *base_name != function_name) {
            continue;
        }
        auto signature = context.functions.find(specialization->name);
        if (signature == context.functions.end() ||
            signature->second.return_type != expected_llvm_type ||
            signature->second.parameter_types.size() != expression.arguments.size() ||
            !call_arguments_match_source_types(expression, signature->second, resolver)) {
            continue;
        }
        candidates.push_back(signature->second.symbol_name);
    }
    if (candidates.size() < 2) {
        return std::nullopt;
    }
    return std::string {function_name} + " matches multiple generic specializations: " +
        join_candidate_symbols(candidates);
}

auto find_matching_generic_method_specialization(
    std::string_view receiver_type_name,
    std::string_view method_name,
    syntax::ExpressionSyntax const& expression,
    std::string_view expected_llvm_type,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> LoweredFunctionSignature const* {
    auto resolver = GenericCallSourceResolver {
        .lowering_context = &context,
        .state = &state,
    };
    auto const* match = static_cast<LoweredFunctionSignature const*>(nullptr);
    for (auto const& method : context.methods) {
        if (method.receiver_type_name != receiver_type_name ||
            method.method_name != method_name ||
            method.signature.return_type != expected_llvm_type ||
            method.signature.parameter_types.size() != expression.arguments.size() + 1 ||
            method.signature.parameter_source_type_names.empty() ||
            method.signature.parameter_source_type_names.front() != receiver_type_name ||
            !method_call_arguments_match_source_types(expression, method, resolver)) {
            continue;
        }
        if (match != nullptr) {
            return nullptr;
        }
        match = &method.signature;
    }
    return match;
}

auto infer_generic_method_specialization(
    std::string_view receiver_type_name,
    std::string_view method_name,
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> LoweredFunctionSignature const* {
    auto resolver = GenericCallSourceResolver {
        .lowering_context = &context,
        .state = &state,
    };
    auto const* match = static_cast<LoweredFunctionSignature const*>(nullptr);
    for (auto const& method : context.methods) {
        if (method.receiver_type_name != receiver_type_name ||
            method.method_name != method_name ||
            method.signature.parameter_types.size() != expression.arguments.size() + 1 ||
            method.signature.parameter_source_type_names.empty() ||
            method.signature.parameter_source_type_names.front() != receiver_type_name ||
            !has_supported_function_signature_types(method.signature) ||
            !method_call_arguments_match_source_types(expression, method, resolver)) {
            continue;
        }
        if (match != nullptr) {
            return nullptr;
        }
        match = &method.signature;
    }
    return match;
}

auto generic_method_specialization_ambiguity_detail(
    std::string_view receiver_type_name,
    std::string_view method_name,
    syntax::ExpressionSyntax const& expression,
    std::string_view expected_llvm_type,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> std::optional<std::string> {
    auto resolver = GenericCallSourceResolver {
        .lowering_context = &context,
        .state = &state,
    };
    auto candidates = std::vector<std::string> {};
    for (auto const& method : context.methods) {
        if (method.receiver_type_name != receiver_type_name ||
            method.method_name != method_name ||
            method.signature.return_type != expected_llvm_type ||
            method.signature.parameter_types.size() != expression.arguments.size() + 1 ||
            method.signature.parameter_source_type_names.empty() ||
            method.signature.parameter_source_type_names.front() != receiver_type_name ||
            !method_call_arguments_match_source_types(expression, method, resolver)) {
            continue;
        }
        candidates.push_back(method.signature.symbol_name);
    }
    if (candidates.size() < 2) {
        return std::nullopt;
    }
    return std::string {receiver_type_name} + "." + std::string {method_name} +
        " matches multiple generic method specializations: " + join_candidate_symbols(candidates);
}

}  // namespace orison::lowering
