#include "orison/semantics/module_semantic_analyzer.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace orison::semantics {
namespace {

enum class ConcurrencyMarkerKind {
    transferable,
    shareable,
};

enum class ValueOriginKind {
    none,
    borrowed_iteration_item,
    function_call,
    task,
    thread,
    async_call,
};

enum class SwitchPatternKind {
    value,
    constructor,
    invalid,
};

struct AsyncMethodSignature {
    syntax::TypeSyntax receiver_type;
    std::string method_name;
};

struct UnsafeMethodSignature {
    syntax::TypeSyntax receiver_type;
    std::string method_name;
};

struct MethodReturnSignature {
    syntax::TypeSyntax receiver_type;
    std::string method_name;
    std::vector<std::string> generic_parameters;
    std::vector<syntax::ParameterSyntax> parameters;
    std::vector<syntax::WhereConstraintSyntax> where_constraints;
    syntax::TypeSyntax return_type;
};

struct TopLevelNameBinding {
    std::string category;
};

auto unquoted_text(std::string_view text) -> std::string_view {
    if (text.size() >= 2 && text.front() == '"' && text.back() == '"') {
        return text.substr(1, text.size() - 2);
    }
    return text;
}

auto is_compiler_prelude_symbol_name(std::string_view name) -> bool {
    return name.rfind("__orison_", 0) == 0;
}

struct CallableSignature {
    std::string name;
    std::string source_package_name;
    std::string source_declaration_name;
    std::vector<std::string> generic_parameters;
    std::vector<syntax::ParameterSyntax> parameters;
    std::vector<syntax::WhereConstraintSyntax> where_constraints;
    syntax::TypeSyntax return_type;
    bool foreign = false;
};

struct RecordFieldSignature {
    syntax::TypeSyntax record_type;
    std::vector<std::string> generic_parameters;
    std::string field_name;
    syntax::TypeSyntax field_type;
};

struct ChoiceVariantSignature {
    syntax::TypeSyntax choice_type;
    std::vector<std::string> generic_parameters;
    std::string variant_name;
    std::vector<syntax::NamedTypeSyntax> payloads;
};

struct PayloadConstructorPatternKey {
    std::string constructor_name;
    std::vector<std::string> payloads;
};

class Analyzer {
public:
    Analyzer(syntax::ModuleSyntax const& module, SemanticAnalysisOptions const& options)
        : module_(module), options_(options) {}

    auto analyze() -> SemanticAnalysisResult {
        validate_duplicate_import_bindings();
        validate_duplicate_type_declarations();
        validate_duplicate_type_members();
        validate_duplicate_top_level_functions();
        validate_top_level_name_collisions();
        validate_reserved_compiler_prelude_symbols();
        validate_duplicate_foreign_import_functions();
        validate_duplicate_interface_methods();
        validate_duplicate_implementation_methods();
        validate_interface_implementations();
        validate_duplicate_extension_methods();
        validate_duplicate_callable_parameters();
        validate_duplicate_generic_parameters_and_constraints();
        validate_type_alias_and_constant_types();
        validate_aggregate_member_types();
        validate_extension_receiver_types();
        validate_callable_signature_types();
        validate_where_constraint_declarations();
        collect_async_callable_names();
        collect_unsafe_callable_names();
        collect_callable_return_types();
        collect_record_field_types();
        collect_concurrency_marker_implementations();
        collect_choice_variant_metadata();
        collect_semantic_module_summary();
        collect_constant_bindings();
        analyze_constant_dependencies();
        analyze_constants();

        for (auto const& function : module_.functions) {
            analyze_function(function);
        }

        for (auto const& implementation : module_.implementations) {
            auto receiver_type_name = render_type_name(implementation.receiver_type);
            auto receiver_generic_scope = std::unordered_set<std::string> {};
            collect_receiver_generic_placeholder_names(implementation.receiver_type, receiver_generic_scope);
            for (auto const& method : implementation.methods) {
                analyze_function(method, receiver_type_name, receiver_generic_scope);
            }
        }

        for (auto const& extension : module_.extensions) {
            auto receiver_type_name = render_type_name(extension.receiver_type);
            auto receiver_generic_scope = std::unordered_set<std::string> {};
            collect_receiver_generic_placeholder_names(extension.receiver_type, receiver_generic_scope);
            for (auto const& method : extension.methods) {
                analyze_function(method, receiver_type_name, receiver_generic_scope);
            }
        }

        for (auto const& foreign_export : module_.foreign_exports) {
            analyze_function(foreign_export.function);
        }

        return SemanticAnalysisResult {
            .diagnostics = std::move(diagnostics_),
            .semantic_module = std::move(semantic_module_),
            .concurrency_captures = std::move(concurrency_captures),
            .concurrency_expressions = std::move(concurrency_expressions_),
        };
    }

private:
    using IterationPath = std::vector<SemanticAggregatePathSegment>;

    struct Binding {
        std::string name;
        std::string type_name;
        ValueOriginKind value_origin = ValueOriginKind::none;
        bool mutable_binding = false;
        bool receiver_binding = false;
        bool parameter_binding = false;
        bool module_constant = false;
        std::vector<IterationPath> borrowed_iteration_sources;
        std::optional<std::uint64_t> known_index;
        std::size_t scope_depth = 0;
        std::size_t declaration_line = 0;
    };

    struct ConcurrencyCaptureContext {
        std::size_t scope_depth = 0;
        ConcurrencyExpressionKind expression_kind = ConcurrencyExpressionKind::task;
        std::size_t expression_line = 0;
    };

    struct ConcurrencyReturnContext {
        std::vector<syntax::StatementSyntax const*> statements;
    };

    struct FixedArraySourceType {
        std::string element_type_name;
        std::size_t length = 0;
    };

    using ScopeSnapshot = std::vector<std::vector<Binding>>;

    struct ConstantReference {
        std::string name;
        std::size_t line = 0;
    };

    struct SwitchChoiceCoverage {
        std::optional<std::vector<std::string>> zero_payload_variants;
        std::unordered_set<std::string> zero_payload_variant_lookup;
        std::optional<std::unordered_set<std::string>> remaining_zero_payload_variants;
        std::optional<std::vector<std::string>> payload_bearing_variants;
        std::unordered_set<std::string> payload_bearing_variant_lookup;
        std::optional<std::unordered_set<std::string>> remaining_payload_bearing_variants;

        void set_zero_payload_variants(std::vector<std::string> const& variants) {
            zero_payload_variants = variants;
            zero_payload_variant_lookup = std::unordered_set<std::string>(variants.begin(), variants.end());
            remaining_zero_payload_variants = zero_payload_variant_lookup;
        }

        void set_payload_bearing_variants(std::vector<std::string> const& variants) {
            payload_bearing_variants = variants;
            payload_bearing_variant_lookup = std::unordered_set<std::string>(variants.begin(), variants.end());
            remaining_payload_bearing_variants = payload_bearing_variant_lookup;
        }

        auto is_zero_payload_variant(std::string const& variant_name) const -> bool {
            return zero_payload_variants.has_value() && zero_payload_variant_lookup.contains(variant_name);
        }

        auto tracks_payload_bearing_variant(std::string const& variant_name) const -> bool {
            return remaining_payload_bearing_variants.has_value() &&
                   payload_bearing_variant_lookup.contains(variant_name);
        }

        void cover_zero_payload_variant(std::string const& variant_name) {
            if (remaining_zero_payload_variants.has_value()) {
                remaining_zero_payload_variants->erase(variant_name);
            }
            cover_payload_bearing_variant(variant_name);
        }

        void cover_payload_bearing_variant(std::string const& variant_name) {
            if (tracks_payload_bearing_variant(variant_name)) {
                remaining_payload_bearing_variants->erase(variant_name);
            }
        }

        auto all_zero_payload_variants_covered() const -> bool {
            return remaining_zero_payload_variants.has_value() && remaining_zero_payload_variants->empty();
        }

        auto all_payload_bearing_variants_covered() const -> bool {
            return remaining_payload_bearing_variants.has_value() && remaining_payload_bearing_variants->empty();
        }

        auto first_missing_zero_payload_variant() const -> std::optional<std::string> {
            if (!zero_payload_variants.has_value() || !remaining_zero_payload_variants.has_value() ||
                remaining_zero_payload_variants->empty()) {
                return std::nullopt;
            }

            for (auto const& variant_name : *zero_payload_variants) {
                if (remaining_zero_payload_variants->contains(variant_name)) {
                    return variant_name;
                }
            }

            return std::nullopt;
        }

        auto first_missing_payload_bearing_variant() const -> std::optional<std::string> {
            if (!payload_bearing_variants.has_value() || !remaining_payload_bearing_variants.has_value() ||
                remaining_payload_bearing_variants->empty()) {
                return std::nullopt;
            }

            for (auto const& variant_name : *payload_bearing_variants) {
                if (remaining_payload_bearing_variants->contains(variant_name)) {
                    return variant_name;
                }
            }

            return std::nullopt;
        }
    };

    auto render_type_name(syntax::TypeSyntax const& type) const -> std::string {
        std::string rendered = type.name;
        if (type.generic_arguments.empty()) {
            return rendered;
        }

        rendered += "<";
        for (std::size_t index = 0; index < type.generic_arguments.size(); ++index) {
            if (index > 0) {
                rendered += ", ";
            }
            rendered += render_type_name(type.generic_arguments[index]);
        }
        rendered += ">";
        return rendered;
    }

    auto is_pointer_type(syntax::TypeSyntax const& type) const -> bool {
        auto resolved_type = resolve_type_alias_target(type);
        return resolved_type.has_value() && resolved_type->name == "Pointer";
    }

    auto is_address_type(syntax::TypeSyntax const& type) const -> bool {
        auto resolved_type = resolve_type_alias_target(type);
        return resolved_type.has_value() && resolved_type->name == "Address";
    }

    auto is_pointer_type_name(std::string const& type_name) const -> bool {
        auto resolved_type_name = resolve_type_alias_target_name(type_name);
        return resolved_type_name.has_value() &&
            (*resolved_type_name == "Pointer" || resolved_type_name->rfind("Pointer<", 0) == 0);
    }

    auto is_address_type_name(std::string const& type_name) const -> bool {
        auto resolved_type_name = resolve_type_alias_target_name(type_name);
        return resolved_type_name.has_value() && *resolved_type_name == "Address";
    }

    auto is_integer_type_name(std::string const& type_name) const -> bool {
        static constexpr char const* integer_types[] = {
            "Int8",    "Int16",   "Int32",   "Int64",   "Int128",  "IntSize",
            "UInt8",   "UInt16",  "UInt32",  "UInt64",  "UInt128", "UIntSize",
            "Byte",    "Char",
        };

        for (auto const* integer_type : integer_types) {
            if (type_name == integer_type) {
                return true;
            }
        }

        return false;
    }

    auto is_signed_integer_type_name(std::string const& type_name) const -> bool {
        return type_name == "Int8" || type_name == "Int16" || type_name == "Int32" ||
               type_name == "Int64" || type_name == "Int128" || type_name == "IntSize";
    }

    auto is_float_type_name(std::string const& type_name) const -> bool {
        return type_name == "Float32" || type_name == "Float64";
    }

    auto is_primitive_scalar_type_name(std::string const& type_name) const -> bool {
        return is_integer_type_name(type_name) || is_float_type_name(type_name) || type_name == "Bool" ||
               type_name == "Text" || type_name == "Unit" || is_address_type_name(type_name);
    }

    struct IntegerTypeInfo {
        int bit_width = 0;
        bool is_fixed_width = false;
    };

    auto integer_type_info(std::string const& type_name) const -> std::optional<IntegerTypeInfo> {
        if (type_name == "Int8" || type_name == "UInt8") {
            return IntegerTypeInfo {.bit_width = 8, .is_fixed_width = true};
        }
        if (type_name == "Int16" || type_name == "UInt16") {
            return IntegerTypeInfo {.bit_width = 16, .is_fixed_width = true};
        }
        if (type_name == "Int32" || type_name == "UInt32") {
            return IntegerTypeInfo {.bit_width = 32, .is_fixed_width = true};
        }
        if (type_name == "Int64" || type_name == "UInt64") {
            return IntegerTypeInfo {.bit_width = 64, .is_fixed_width = true};
        }
        if (type_name == "Int128" || type_name == "UInt128") {
            return IntegerTypeInfo {.bit_width = 128, .is_fixed_width = true};
        }

        if (type_name == "IntSize" || type_name == "UIntSize" || type_name == "Byte" || type_name == "Char") {
            return IntegerTypeInfo {.bit_width = 0, .is_fixed_width = false};
        }

        return std::nullopt;
    }

    auto is_integer_literal_compatible_with_pointee(
        std::string const& pointee_type_name,
        syntax::ExpressionSyntax const& value_expression
    ) const -> bool {
        auto resolved_pointee_type_name = resolve_type_alias_target_name(pointee_type_name);
        return value_expression.kind == syntax::ExpressionKind::integer_literal &&
               resolved_pointee_type_name.has_value() && is_integer_type_name(*resolved_pointee_type_name);
    }

    auto is_integer_cast_compatible_with_pointee(
        std::string const& pointee_type_name,
        syntax::ExpressionSyntax const& value_expression
    ) const -> bool {
        auto resolved_pointee_type_name = resolve_type_alias_target_name(pointee_type_name);
        auto resolved_cast_type_name = resolve_type_alias_target_name(value_expression.text);
        if (value_expression.kind != syntax::ExpressionKind::cast || !value_expression.left ||
            !resolved_pointee_type_name.has_value() || !resolved_cast_type_name.has_value() ||
            !is_integer_type_name(*resolved_pointee_type_name) || !is_integer_type_name(*resolved_cast_type_name)) {
            return false;
        }

        auto source_type_name = infer_expression_type_name(*value_expression.left);
        auto resolved_source_type_name = resolve_type_alias_target_name(source_type_name);
        if (source_type_name.empty() || !resolved_source_type_name.has_value() ||
            !is_integer_type_name(*resolved_source_type_name)) {
            return false;
        }

        if (*resolved_cast_type_name == *resolved_pointee_type_name) {
            return true;
        }

        auto cast_target_info = integer_type_info(*resolved_cast_type_name);
        auto pointee_info = integer_type_info(*resolved_pointee_type_name);
        return cast_target_info.has_value() && pointee_info.has_value() && cast_target_info->is_fixed_width &&
               pointee_info->is_fixed_width && cast_target_info->bit_width == pointee_info->bit_width;
    }

    auto are_low_level_write_types_compatible(
        std::string const& pointee_type_name,
        syntax::ExpressionSyntax const& value_expression
    ) const -> bool {
        auto value_type_name = infer_expression_type_name(value_expression);
        if (value_type_name.empty()) {
            return true;
        }

        if (are_resolved_low_level_read_types_compatible(value_type_name, pointee_type_name)) {
            return true;
        }

        return is_integer_literal_compatible_with_pointee(pointee_type_name, value_expression) ||
               is_integer_cast_compatible_with_pointee(pointee_type_name, value_expression);
    }

    auto are_low_level_read_types_compatible(
        std::string const& inferred_type_name,
        std::string const& expected_type_name
    ) const -> bool {
        if (inferred_type_name == expected_type_name) {
            return true;
        }

        auto inferred_info = integer_type_info(inferred_type_name);
        auto expected_info = integer_type_info(expected_type_name);
        return inferred_info.has_value() && expected_info.has_value() && inferred_info->is_fixed_width &&
               expected_info->is_fixed_width && inferred_info->bit_width == expected_info->bit_width;
    }

    auto are_resolved_low_level_read_types_compatible(
        std::string const& inferred_type_name,
        std::string const& expected_type_name
    ) const -> bool {
        auto resolved_inferred_type_name = resolve_type_alias_target_name(inferred_type_name);
        auto resolved_expected_type_name = resolve_type_alias_target_name(expected_type_name);
        return resolved_inferred_type_name.has_value() && resolved_expected_type_name.has_value() &&
            are_low_level_read_types_compatible(*resolved_inferred_type_name, *resolved_expected_type_name);
    }

    auto merge_compatible_integer_type_names(
        std::string const& left_type_name,
        std::string const& right_type_name
    ) const -> std::string {
        auto resolved_left_type_name = resolve_type_alias_target_name(left_type_name);
        auto resolved_right_type_name = resolve_type_alias_target_name(right_type_name);
        if (!resolved_left_type_name.has_value() || !resolved_right_type_name.has_value() ||
            !is_integer_type_name(*resolved_left_type_name) ||
            !is_integer_type_name(*resolved_right_type_name)) {
            return {};
        }

        if (*resolved_left_type_name == "Int64" && *resolved_right_type_name != "Int64") {
            return right_type_name;
        }

        if (*resolved_right_type_name == "Int64" && *resolved_left_type_name != "Int64") {
            return left_type_name;
        }

        if (are_low_level_read_types_compatible(*resolved_left_type_name, *resolved_right_type_name)) {
            return left_type_name;
        }

        return {};
    }

    auto merge_compatible_float_type_names(
        std::string const& left_type_name,
        std::string const& right_type_name,
        bool left_is_literal,
        bool right_is_literal
    ) const -> std::string {
        auto resolved_left_type_name = resolve_type_alias_target_name(left_type_name);
        auto resolved_right_type_name = resolve_type_alias_target_name(right_type_name);
        if (!resolved_left_type_name.has_value() || !resolved_right_type_name.has_value() ||
            !is_float_type_name(*resolved_left_type_name) ||
            !is_float_type_name(*resolved_right_type_name)) {
            return {};
        }

        if (*resolved_left_type_name == *resolved_right_type_name) {
            return left_is_literal && !right_is_literal ? right_type_name : left_type_name;
        }
        if (left_is_literal) {
            return right_type_name;
        }
        if (right_is_literal) {
            return left_type_name;
        }
        return {};
    }

    auto pointer_pointee_type_name(std::string const& type_name) const -> std::string {
        auto resolved_type_name = resolve_type_alias_target_name(type_name);
        if (!resolved_type_name.has_value() ||
            (*resolved_type_name != "Pointer" && resolved_type_name->rfind("Pointer<", 0) != 0)) {
            return {};
        }

        constexpr std::string_view prefix = "Pointer<";
        if (resolved_type_name->rfind(prefix, 0) != 0 || resolved_type_name->size() <= prefix.size() ||
            resolved_type_name->back() != '>') {
            return {};
        }

        return resolved_type_name->substr(prefix.size(), resolved_type_name->size() - prefix.size() - 1);
    }

    auto first_generic_argument_type_name(std::string const& type_name) const -> std::string {
        auto open_angle = type_name.find('<');
        if (open_angle == std::string::npos || type_name.empty() || type_name.back() != '>') {
            return {};
        }

        auto depth = 0;
        std::string argument;
        for (std::size_t index = open_angle + 1; index + 1 < type_name.size(); ++index) {
            auto const character = type_name[index];
            if (character == '<') {
                ++depth;
                argument += character;
                continue;
            }
            if (character == '>') {
                --depth;
                argument += character;
                continue;
            }
            if (character == ',' && depth == 0) {
                break;
            }
            argument += character;
        }

        while (!argument.empty() && argument.front() == ' ') {
            argument.erase(argument.begin());
        }
        while (!argument.empty() && argument.back() == ' ') {
            argument.pop_back();
        }
        return argument;
    }

    auto container_element_type_name(std::string const& type_name) const -> std::string {
        if (type_name.rfind("Array<", 0) == 0 || type_name.rfind("View<", 0) == 0 ||
            type_name.rfind("DynamicArray<", 0) == 0 || type_name.rfind("shared.View<", 0) == 0 ||
            type_name.rfind("exclusive.View<", 0) == 0 || type_name.rfind("shared.DynamicArray<", 0) == 0 ||
            type_name.rfind("exclusive.DynamicArray<", 0) == 0) {
            return first_generic_argument_type_name(type_name);
        }

        return {};
    }

    auto is_indexable_type_name(std::string const& type_name) const -> bool {
        return is_pointer_type_name(type_name) || !container_element_type_name(type_name).empty();
    }

    auto is_receiver_self_type_name(std::string const& type_name) const -> bool {
        return type_name == "This" || type_name == "shared.This" || type_name == "exclusive.This";
    }

    auto is_obviously_safe_capture_type(std::string const& type_name) const -> bool {
        if (type_name.empty()) {
            return false;
        }

        if (type_name.rfind("shared.", 0) == 0) {
            return true;
        }

        static constexpr char const* safe_types[] = {
            "Int8",   "Int16",  "Int32",   "Int64",   "Int128", "IntSize", "UInt8",  "UInt16",
            "UInt32", "UInt64", "UInt128", "UIntSize", "Float32", "Float64", "Bool",   "Byte",
            "Char",   "Text",   "Address", "Unit",
        };

        for (auto const* safe_type : safe_types) {
            if (type_name == safe_type) {
                return true;
            }
        }

        return false;
    }

    auto has_marker_type(
        std::vector<std::string> const& marker_types,
        std::string const& type_name
    ) const -> bool {
        for (auto const& constrained_type : marker_types) {
            if (constrained_type == type_name) {
                return true;
            }
        }
        return false;
    }

    auto has_async_callable_name(std::string const& name) const -> bool {
        for (auto const& async_callable_name : async_callable_names_) {
            if (async_callable_name == name) {
                return true;
            }
        }
        return false;
    }

    auto has_async_method_signature(
        std::string const& receiver_type,
        std::string const& method_name
    ) const -> bool {
        auto parsed_receiver_type = parse_rendered_type_name(receiver_type);
        if (!parsed_receiver_type.has_value()) {
            return false;
        }

        for (auto const& signature : async_method_signatures_) {
            if (signature.method_name == method_name &&
                receiver_matches_signature(signature.receiver_type, *parsed_receiver_type)) {
                return true;
            }
        }
        return false;
    }

    auto has_unsafe_callable_name(std::string const& name) const -> bool {
        for (auto const& unsafe_callable_name : unsafe_callable_names_) {
            if (unsafe_callable_name == name) {
                return true;
            }
        }
        return false;
    }

    auto has_unsafe_method_signature(
        std::string const& receiver_type,
        std::string const& method_name
    ) const -> bool {
        auto parsed_receiver_type = parse_rendered_type_name(receiver_type);
        if (!parsed_receiver_type.has_value()) {
            return false;
        }

        for (auto const& signature : unsafe_method_signatures_) {
            if (signature.method_name == method_name &&
                receiver_matches_signature(signature.receiver_type, *parsed_receiver_type)) {
                return true;
            }
        }
        return false;
    }

    auto parse_rendered_type_name(
        std::string const& type_name,
        std::size_t& index
    ) const -> std::optional<syntax::TypeSyntax> {
        while (index < type_name.size() && type_name[index] == ' ') {
            ++index;
        }

        if (index >= type_name.size()) {
            return std::nullopt;
        }

        syntax::TypeSyntax parsed_type;
        while (index < type_name.size() && type_name[index] != '<' && type_name[index] != '>' &&
               type_name[index] != ',') {
            parsed_type.name += type_name[index];
            ++index;
        }

        while (!parsed_type.name.empty() && parsed_type.name.back() == ' ') {
            parsed_type.name.pop_back();
        }

        if (parsed_type.name.empty()) {
            return std::nullopt;
        }

        if (index < type_name.size() && type_name[index] == '<') {
            ++index;
            while (index < type_name.size()) {
                auto argument = parse_rendered_type_name(type_name, index);
                if (!argument.has_value()) {
                    return std::nullopt;
                }
                parsed_type.generic_arguments.push_back(*argument);

                while (index < type_name.size() && type_name[index] == ' ') {
                    ++index;
                }

                if (index >= type_name.size()) {
                    return std::nullopt;
                }

                if (type_name[index] == ',') {
                    ++index;
                    continue;
                }

                if (type_name[index] == '>') {
                    ++index;
                    break;
                }

                return std::nullopt;
            }
        }

        return parsed_type;
    }

    auto parse_rendered_type_name(std::string const& type_name) const -> std::optional<syntax::TypeSyntax> {
        std::size_t index = 0;
        auto parsed_type = parse_rendered_type_name(type_name, index);
        if (!parsed_type.has_value()) {
            return std::nullopt;
        }

        while (index < type_name.size() && type_name[index] == ' ') {
            ++index;
        }

        return index == type_name.size() ? parsed_type : std::nullopt;
    }

    auto are_type_syntaxes_compatible(
        syntax::TypeSyntax const& inferred_type,
        syntax::TypeSyntax const& expected_type
    ) const -> bool {
        if (inferred_type.generic_arguments.empty() && expected_type.generic_arguments.empty()) {
            return are_low_level_read_types_compatible(inferred_type.name, expected_type.name);
        }

        if (inferred_type.name != expected_type.name ||
            inferred_type.generic_arguments.size() != expected_type.generic_arguments.size()) {
            return false;
        }

        for (std::size_t index = 0; index < inferred_type.generic_arguments.size(); ++index) {
            if (!are_type_syntaxes_compatible(
                    inferred_type.generic_arguments[index],
                    expected_type.generic_arguments[index]
                )) {
                return false;
            }
        }

        return true;
    }

    auto fixed_array_types_compatible(
        syntax::TypeSyntax actual,
        syntax::TypeSyntax expected
    ) const -> bool {
        // An alias can refer back to itself through an array element.
        std::unordered_set<std::string> actual_aliases;
        std::unordered_set<std::string> expected_aliases;
        while (true) {
            if (are_type_syntaxes_compatible(actual, expected)) {
                return true;
            }
            if ((actual.generic_arguments.empty() && !actual_aliases.insert(actual.name).second) ||
                (expected.generic_arguments.empty() && !expected_aliases.insert(expected.name).second)) {
                return false;
            }
            auto left = resolve_type_alias_target(std::move(actual));
            auto right = resolve_type_alias_target(std::move(expected));
            if (!left || !right || left->name != "Array" || right->name != "Array" ||
                left->generic_arguments.size() != 2 || right->generic_arguments.size() != 2 ||
                left->generic_arguments[1].name != right->generic_arguments[1].name) {
                return false;
            }
            actual = std::move(left->generic_arguments.front());
            expected = std::move(right->generic_arguments.front());
        }
    }

    auto are_type_names_compatible(
        std::string const& inferred_type_name,
        std::string const& expected_type_name
    ) const -> bool {
        if (are_low_level_read_types_compatible(inferred_type_name, expected_type_name)) {
            return true;
        }

        auto inferred_type = parse_rendered_type_name(inferred_type_name);
        auto expected_type = parse_rendered_type_name(expected_type_name);
        if (!inferred_type.has_value() || !expected_type.has_value()) {
            return false;
        }

        return are_type_syntaxes_compatible(*inferred_type, *expected_type);
    }

    auto match_generic_type_pattern(
        syntax::TypeSyntax const& pattern,
        syntax::TypeSyntax const& actual,
        std::vector<std::string> const& generic_parameters,
        std::unordered_map<std::string, syntax::TypeSyntax>& bindings
    ) const -> bool {
        if (pattern.generic_arguments.empty()) {
            for (auto const& generic_parameter : generic_parameters) {
                if (pattern.name == generic_parameter) {
                    auto found = bindings.find(pattern.name);
                    if (found == bindings.end()) {
                        bindings.emplace(pattern.name, actual);
                        return true;
                    }

                    return are_type_syntaxes_compatible(actual, found->second);
                }
            }
        }

        if (pattern.name == "Array" && pattern.generic_arguments.size() == 2 && actual.generic_arguments.empty()) {
            auto resolved = resolve_type_alias_target(actual);
            return resolved && resolved->name == "Array" && resolved->generic_arguments.size() == 2 &&
                match_generic_type_pattern(pattern, *resolved, generic_parameters, bindings);
        }
        if (pattern.name != actual.name || pattern.generic_arguments.size() != actual.generic_arguments.size()) {
            return false;
        }

        for (std::size_t index = 0; index < pattern.generic_arguments.size(); ++index) {
            if (!match_generic_type_pattern(
                    pattern.generic_arguments[index],
                    actual.generic_arguments[index],
                    generic_parameters,
                    bindings
                )) {
                return false;
            }
        }

        return true;
    }

    auto substitute_generic_type_bindings(
        syntax::TypeSyntax const& type,
        std::unordered_map<std::string, syntax::TypeSyntax> const& bindings
    ) const -> syntax::TypeSyntax {
        auto found = bindings.find(type.name);
        if (type.generic_arguments.empty() && found != bindings.end()) {
            return found->second;
        }

        syntax::TypeSyntax substituted {.name = type.name};
        for (auto const& argument : type.generic_arguments) {
            substituted.generic_arguments.push_back(substitute_generic_type_bindings(argument, bindings));
        }
        return substituted;
    }

    auto contains_generic_parameter(
        syntax::TypeSyntax const& type,
        std::vector<std::string> const& generic_parameters
    ) const -> bool {
        if (type.generic_arguments.empty() &&
            std::find(generic_parameters.begin(), generic_parameters.end(), type.name) != generic_parameters.end()) {
            return true;
        }

        return std::any_of(
            type.generic_arguments.begin(),
            type.generic_arguments.end(),
            [&](syntax::TypeSyntax const& argument) {
                return contains_generic_parameter(argument, generic_parameters);
            }
        );
    }

    void collect_receiver_generic_placeholder_names(
        syntax::TypeSyntax const& type,
        std::unordered_set<std::string>& placeholders
    ) const {
        for (auto const& argument : type.generic_arguments) {
            if (argument.generic_arguments.empty() && !is_primitive_scalar_type_name(argument.name) &&
                !is_source_declared_nominal_type(argument.name)) {
                placeholders.insert(argument.name);
            }

            collect_receiver_generic_placeholder_names(argument, placeholders);
        }
    }

    auto type_satisfies_where_requirement(
        syntax::TypeSyntax const& concrete_type,
        syntax::TypeSyntax const& requirement
    ) const -> bool {
        for (auto const& implementation : module_.implementations) {
            std::unordered_set<std::string> receiver_placeholder_set;
            collect_receiver_generic_placeholder_names(
                implementation.receiver_type,
                receiver_placeholder_set
            );
            std::vector<std::string> receiver_placeholders(
                receiver_placeholder_set.begin(),
                receiver_placeholder_set.end()
            );
            std::unordered_map<std::string, syntax::TypeSyntax> bindings;
            if (!match_generic_type_pattern(
                    implementation.receiver_type,
                    concrete_type,
                    receiver_placeholders,
                    bindings
                )) {
                continue;
            }

            auto implemented_interface =
                substitute_generic_type_bindings(implementation.interface_type, bindings);
            if (are_type_syntaxes_compatible(implemented_interface, requirement)) {
                return true;
            }
        }

        return false;
    }

    void validate_where_constraint_bindings(
        std::vector<syntax::WhereConstraintSyntax> const& where_constraints,
        std::unordered_map<std::string, syntax::TypeSyntax> const& bindings,
        std::string_view callable_kind,
        std::string_view callable_name,
        std::size_t line
    ) {
        for (auto const& constraint : where_constraints) {
            auto binding = bindings.find(constraint.parameter_name);
            if (binding == bindings.end()) {
                continue;
            }

            for (auto const& requirement : constraint.requirements) {
                auto concrete_requirement = substitute_generic_type_bindings(requirement, bindings);
                if (type_satisfies_where_requirement(binding->second, concrete_requirement)) {
                    continue;
                }

                diagnostics_.error(
                    line,
                    std::string(callable_kind) + " '" + std::string(callable_name) +
                        "' type argument '" + render_type_name(binding->second) + "' for '" +
                        constraint.parameter_name + "' does not satisfy constraint '" +
                        render_type_name(concrete_requirement) + "'"
                );
            }
        }
    }

    auto receiver_matches_signature(
        syntax::TypeSyntax const& receiver_pattern,
        syntax::TypeSyntax const& actual_receiver_type
    ) const -> bool {
        std::unordered_set<std::string> receiver_placeholder_set;
        collect_receiver_generic_placeholder_names(receiver_pattern, receiver_placeholder_set);
        std::vector<std::string> receiver_placeholders(
            receiver_placeholder_set.begin(),
            receiver_placeholder_set.end()
        );

        std::unordered_map<std::string, syntax::TypeSyntax> bindings;
        return match_generic_type_pattern(receiver_pattern, actual_receiver_type, receiver_placeholders, bindings);
    }

    auto type_references_any_generic_parameter(
        syntax::TypeSyntax const& type,
        std::vector<std::string> const& generic_parameters
    ) const -> bool {
        for (auto const& generic_parameter : generic_parameters) {
            if (type.name == generic_parameter) {
                return true;
            }
        }

        for (auto const& argument : type.generic_arguments) {
            if (type_references_any_generic_parameter(argument, generic_parameters)) {
                return true;
            }
        }

        return false;
    }

    auto method_argument_offset(std::vector<syntax::ParameterSyntax> const& parameters) const -> std::size_t {
        if (parameters.empty()) {
            return 0;
        }

        return parameters.front().name == "this" || is_receiver_self_type_name(parameters.front().type.name) ? 1 : 0;
    }

    auto expression_constructor_name(syntax::ExpressionSyntax const& expression) const -> std::string {
        if (expression.kind == syntax::ExpressionKind::name) {
            return expression.text;
        }

        if (expression.kind == syntax::ExpressionKind::call && expression.left &&
            expression.left->kind == syntax::ExpressionKind::name) {
            return expression.left->text;
        }

        return {};
    }

    auto should_defer_constant_payload_conflict(
        syntax::ExpressionSyntax const& expression,
        syntax::TypeSyntax const& expected_type
    ) const -> bool {
        auto constructor_name = expression_constructor_name(expression);
        if (!constructor_name.empty() &&
            (is_choice_type(expected_type) || find_choice_variant_signature(constructor_name, expected_type) != nullptr)) {
            return true;
        }

        return expression.kind == syntax::ExpressionKind::array_literal && expected_type.name == "Array";
    }

    auto collect_generic_binding_conflicts(
        std::vector<syntax::TypeSyntax> const& patterns,
        std::vector<syntax::ExpressionSyntax> const& arguments,
        std::vector<std::string> const& generic_parameters,
        std::unordered_map<std::string, syntax::TypeSyntax>& bindings,
        bool allow_constant_initializer_compatibility = false,
        bool defer_nested_constant_payloads = false
    ) const -> std::vector<std::size_t> {
        std::vector<std::size_t> conflicting_indices;
        for (std::size_t index = 0; index < arguments.size(); ++index) {
            auto argument_type_name = infer_expression_type_name(arguments[index]);
            if (argument_type_name.empty()) {
                continue;
            }

            auto parsed_argument_type = parse_rendered_type_name(argument_type_name);
            if (!parsed_argument_type.has_value()) {
                continue;
            }

            if (!match_generic_type_pattern(
                    patterns[index],
                    *parsed_argument_type,
                    generic_parameters,
                    bindings
                )) {
                auto expected_type = substitute_generic_type_bindings(patterns[index], bindings);
                if (defer_nested_constant_payloads && should_defer_constant_payload_conflict(arguments[index], expected_type)) {
                    continue;
                }

                if (allow_constant_initializer_compatibility &&
                    is_constant_initializer_type_compatible(
                        arguments[index],
                        argument_type_name,
                        render_type_name(expected_type)
                    )) {
                    continue;
                }

                conflicting_indices.push_back(index);
            }
        }

        return conflicting_indices;
    }

    auto bind_argument_generic_types(
        std::vector<syntax::ParameterSyntax> const& parameters,
        std::vector<syntax::ExpressionSyntax> const& arguments,
        std::vector<std::string> const& generic_parameters,
        std::unordered_map<std::string, syntax::TypeSyntax>& bindings,
        std::size_t parameter_offset = 0
    ) const -> std::vector<std::size_t> {
        std::vector<syntax::TypeSyntax> patterns;
        for (std::size_t index = 0; index < arguments.size(); ++index) {
            patterns.push_back(parameters[index + parameter_offset].type);
        }

        return collect_generic_binding_conflicts(patterns, arguments, generic_parameters, bindings);
    }

    auto validate_generic_binding_conflicts(
        std::vector<syntax::ParameterSyntax> const& parameters,
        std::vector<syntax::ExpressionSyntax> const& arguments,
        std::vector<std::string> const& generic_parameters,
        std::unordered_map<std::string, syntax::TypeSyntax> const& bindings,
        std::vector<std::size_t> const& conflicting_argument_indices,
        std::string_view call_context,
        std::size_t parameter_offset = 0
    ) -> std::unordered_set<std::size_t> {
        std::unordered_set<std::size_t> diagnosed_indices;
        for (auto index : conflicting_argument_indices) {
            auto const& parameter = parameters[index + parameter_offset];
            auto parameter_type = substitute_generic_type_bindings(parameter.type, bindings);
            if (type_references_any_generic_parameter(parameter_type, generic_parameters)) {
                continue;
            }

            if (validate_typed_expression_compatibility(
                    arguments[index],
                    render_type_name(parameter_type),
                    arguments[index].line,
                    std::string(call_context) + " argument '" + parameter.name + "'"
                )) {
                diagnosed_indices.insert(index);
            }
        }

        return diagnosed_indices;
    }

    void validate_bound_argument_types(
        std::vector<syntax::ParameterSyntax> const& parameters,
        std::vector<syntax::ExpressionSyntax> const& arguments,
        std::vector<std::string> const& generic_parameters,
        std::unordered_map<std::string, syntax::TypeSyntax> const& bindings,
        std::unordered_set<std::size_t> const& diagnosed_indices,
        std::string_view call_context,
        std::size_t parameter_offset = 0,
        bool allow_string_pointer = false
    ) {
        for (std::size_t index = 0; index < arguments.size(); ++index) {
            if (diagnosed_indices.contains(index)) {
                continue;
            }

            auto const& parameter = parameters[index + parameter_offset];
            auto parameter_type = substitute_generic_type_bindings(parameter.type, bindings);
            if (type_references_any_generic_parameter(parameter_type, generic_parameters)) {
                continue;
            }

            auto parameter_type_name = render_type_name(parameter_type);
            auto resolved_parameter_type_name = resolve_type_alias_target_name(parameter_type_name);
            if (allow_string_pointer && resolved_parameter_type_name.has_value() &&
                *resolved_parameter_type_name == "Pointer<Byte>" &&
                arguments[index].kind == syntax::ExpressionKind::string_literal) {
                continue;
            }
            auto saved_expected_pointer_type_name = expected_pointer_type_name_;
            if (is_pointer_type_name(parameter_type_name)) {
                expected_pointer_type_name_ = parameter_type_name;
            }
            auto read_result_type_mismatch = validate_read_result_type(
                arguments[index],
                parameter_type_name,
                arguments[index].line,
                std::string(call_context) + " argument '" + parameter.name + "'"
            );
            auto argument_type_mismatch = false;
            if (is_pointer_type_name(parameter_type_name) && !read_result_type_mismatch) {
                auto diagnostic_count_before_pointer = diagnostics_.entries().size();
                validate_pointer_typed_expression(
                    arguments[index],
                    arguments[index].line,
                    std::string(call_context) + " pointer argument '" + parameter.name + "'"
                );
                argument_type_mismatch =
                    diagnostics_.entries().size() != diagnostic_count_before_pointer;
            }
            if (is_address_type_name(parameter_type_name) && !read_result_type_mismatch) {
                auto diagnostic_count_before_address = diagnostics_.entries().size();
                validate_address_typed_expression(
                    arguments[index],
                    arguments[index].line,
                    std::string(call_context) + " address argument '" + parameter.name + "'"
                );
                argument_type_mismatch =
                    argument_type_mismatch ||
                    diagnostics_.entries().size() != diagnostic_count_before_address;
            }
            if (!read_result_type_mismatch && !argument_type_mismatch) {
                validate_typed_expression_compatibility(
                    arguments[index],
                    parameter_type_name,
                    arguments[index].line,
                    std::string(call_context) + " argument '" + parameter.name + "'"
                );
            }
            expected_pointer_type_name_ = saved_expected_pointer_type_name;
        }
    }

    auto infer_specialized_return_type_name(
        std::vector<std::string> const& generic_parameters,
        std::vector<syntax::ParameterSyntax> const& parameters,
        syntax::TypeSyntax const& return_type,
        std::vector<syntax::ExpressionSyntax> const& arguments
    ) const -> std::string {
        if (generic_parameters.empty()) {
            return render_type_name(return_type);
        }

        if (parameters.size() != arguments.size()) {
            return render_type_name(return_type);
        }

        std::unordered_map<std::string, syntax::TypeSyntax> bindings;
        for (std::size_t index = 0; index < parameters.size(); ++index) {
            auto argument_type_name = infer_expression_type_name(arguments[index]);
            if (argument_type_name.empty()) {
                return render_type_name(return_type);
            }

            auto parsed_argument_type = parse_rendered_type_name(argument_type_name);
            if (!parsed_argument_type.has_value() ||
                !match_generic_type_pattern(parameters[index].type, *parsed_argument_type, generic_parameters, bindings)) {
                return render_type_name(return_type);
            }
        }

        return render_type_name(substitute_generic_type_bindings(return_type, bindings));
    }

    auto infer_specialized_method_return_type_name(
        MethodReturnSignature const& signature,
        syntax::TypeSyntax const& actual_receiver_type,
        std::vector<syntax::ExpressionSyntax> const& arguments
    ) const -> std::string {
        std::unordered_set<std::string> receiver_placeholder_set;
        collect_receiver_generic_placeholder_names(signature.receiver_type, receiver_placeholder_set);
        std::vector<std::string> receiver_placeholders(
            receiver_placeholder_set.begin(),
            receiver_placeholder_set.end()
        );

        std::unordered_map<std::string, syntax::TypeSyntax> bindings;
        if (!match_generic_type_pattern(signature.receiver_type, actual_receiver_type, receiver_placeholders, bindings)) {
            return {};
        }

        auto argument_offset = method_argument_offset(signature.parameters);
        if (signature.parameters.size() != arguments.size() + argument_offset) {
            return render_type_name(substitute_generic_type_bindings(signature.return_type, bindings));
        }

        auto all_generic_parameters = signature.generic_parameters;
        all_generic_parameters.insert(
            all_generic_parameters.end(),
            receiver_placeholders.begin(),
            receiver_placeholders.end()
        );

        for (std::size_t index = 0; index < arguments.size(); ++index) {
            auto argument_type_name = infer_expression_type_name(arguments[index]);
            if (argument_type_name.empty()) {
                return render_type_name(substitute_generic_type_bindings(signature.return_type, bindings));
            }

            auto parsed_argument_type = parse_rendered_type_name(argument_type_name);
            if (!parsed_argument_type.has_value() ||
                !match_generic_type_pattern(
                    signature.parameters[index + argument_offset].type,
                    *parsed_argument_type,
                    all_generic_parameters,
                    bindings
                )) {
                return render_type_name(substitute_generic_type_bindings(signature.return_type, bindings));
            }
        }

        return render_type_name(substitute_generic_type_bindings(signature.return_type, bindings));
    }

    auto find_callable_return_type_name(
        std::string const& name,
        std::vector<syntax::ExpressionSyntax> const& arguments
    ) const -> std::string {
        for (auto const& signature : callable_signatures_) {
            if (signature.name == name) {
                return infer_specialized_return_type_name(
                    signature.generic_parameters,
                    signature.parameters,
                    signature.return_type,
                    arguments
                );
            }
        }

        return {};
    }

    auto find_callable_signature(std::string const& name) const -> CallableSignature const* {
        for (auto const& signature : callable_signatures_) {
            if (signature.name == name) {
                return &signature;
            }
        }
        return nullptr;
    }

    auto find_method_return_type_name(
        std::string const& receiver_type,
        std::string const& method_name,
        std::vector<syntax::ExpressionSyntax> const& arguments
    ) const -> std::string {
        auto parsed_receiver_type = parse_rendered_type_name(receiver_type);
        if (!parsed_receiver_type.has_value()) {
            return {};
        }
        if (method_name == "length" && arguments.empty() &&
            (source_type_base_name(receiver_type) == "DynamicArray" ||
             source_type_base_name(receiver_type) == "View") &&
            parsed_receiver_type->generic_arguments.size() == 1) {
            return "IntSize";
        }

        for (auto const& signature : method_return_signatures_) {
            if (signature.method_name == method_name) {
                auto specialized_return_type_name =
                    infer_specialized_method_return_type_name(signature, *parsed_receiver_type, arguments);
                if (!specialized_return_type_name.empty()) {
                    return specialized_return_type_name;
                }
            }
        }
        return {};
    }

    auto expression_summary_text(syntax::ExpressionSyntax const& expression) const -> std::string {
        if (!expression.text.empty()) {
            return expression.text;
        }
        if (expression.kind == syntax::ExpressionKind::call && expression.left) {
            return expression_summary_text(*expression.left) + "(...)";
        }
        if (expression.kind == syntax::ExpressionKind::index_access && expression.left) {
            return expression_summary_text(*expression.left) + "[...]";
        }
        return {};
    }

    auto direct_call_target_kind(
        syntax::ExpressionSyntax const& expression,
        std::string const& callee_name
    ) const -> SemanticExpressionTargetKind {
        if (is_unsafe_intrinsic_name(callee_name)) {
            return SemanticExpressionTargetKind::unsafe_intrinsic;
        }
        if (!find_record_constructor_type_name(expression).empty()) {
            return SemanticExpressionTargetKind::record_constructor;
        }
        if (!find_choice_constructor_type_name(expression).empty()) {
            return SemanticExpressionTargetKind::choice_constructor;
        }
        if (find_callable_signature(callee_name) != nullptr) {
            return SemanticExpressionTargetKind::direct_function;
        }
        return SemanticExpressionTargetKind::none;
    }

    auto expression_summary_target(syntax::ExpressionSyntax const& expression) const -> SemanticExpressionSummary {
        auto summary = SemanticExpressionSummary {
            .line = expression.line,
            .text = expression_summary_text(expression),
            .type_name = infer_expression_type_name(expression),
        };

        if (expression.kind != syntax::ExpressionKind::call || !expression.left) {
            return summary;
        }

        if (expression.left->kind == syntax::ExpressionKind::member_access ||
            expression.left->kind == syntax::ExpressionKind::null_safe_member_access) {
            auto receiver_type_name = infer_receiver_type_name_for_member_call(*expression.left);
            if (receiver_type_name.empty()) {
                return summary;
            }
            summary.target_kind = SemanticExpressionTargetKind::method;
            summary.target_name = receiver_type_name + "." + expression.left->text;
            summary.receiver_type_name = receiver_type_name;
            return summary;
        }

        if (expression.left->kind != syntax::ExpressionKind::name) {
            return summary;
        }

        auto const& callee_name = expression.left->text;
        summary.target_kind = direct_call_target_kind(expression, callee_name);
        if (summary.target_kind == SemanticExpressionTargetKind::none) {
            return summary;
        }

        summary.target_name = callee_name;
        if (auto const* signature = find_callable_signature(callee_name)) {
            summary.foreign = signature->foreign;
            summary.target_package_name = signature->source_package_name;
            summary.target_declaration_name = signature->source_declaration_name;
        }
        return summary;
    }

    void record_expression_summary(syntax::ExpressionSyntax const& expression) {
        if (is_empty_expression(expression)) {
            return;
        }
        semantic_module_.expressions.push_back(expression_summary_target(expression));
        record_aggregate_path_summary(expression);
    }

    void record_aggregate_path_summary(syntax::ExpressionSyntax const& expression) {
        auto const* cursor = &expression;
        auto segments = std::vector<SemanticAggregatePathSegment> {};
        auto null_safe = false;
        auto computed_index = false;

        while (cursor != nullptr) {
            if ((cursor->kind == syntax::ExpressionKind::member_access ||
                 cursor->kind == syntax::ExpressionKind::null_safe_member_access) &&
                cursor->left) {
                segments.push_back(SemanticAggregatePathSegment {
                    .kind = SemanticAggregatePathSegmentKind::member,
                    .name = cursor->text,
                });
                null_safe = null_safe || cursor->kind == syntax::ExpressionKind::null_safe_member_access;
                cursor = cursor->left.get();
                continue;
            }

            if (cursor->kind == syntax::ExpressionKind::index_access && cursor->left &&
                cursor->arguments.size() == 1) {
                auto index_text = expression_summary_text(cursor->arguments.front());
                segments.push_back(SemanticAggregatePathSegment {
                    .kind = SemanticAggregatePathSegmentKind::index,
                    .name = index_text,
                });
                computed_index = computed_index ||
                                 cursor->arguments.front().kind != syntax::ExpressionKind::integer_literal;
                cursor = cursor->left.get();
                continue;
            }

            break;
        }

        if (segments.empty() || cursor == nullptr || cursor->kind != syntax::ExpressionKind::name) {
            return;
        }

        auto root_type_name = infer_expression_type_name(*cursor);
        auto result_type_name = infer_expression_type_name(expression);
        if (root_type_name.empty() || result_type_name.empty()) {
            return;
        }

        std::reverse(segments.begin(), segments.end());
        semantic_module_.aggregate_paths.push_back(SemanticAggregatePathSummary {
            .line = expression.line,
            .expression_text = expression_summary_text(expression),
            .root_owner_name = cursor->text,
            .root_type_name = root_type_name,
            .result_type_name = result_type_name,
            .segments = std::move(segments),
            .null_safe = null_safe,
            .computed_index = computed_index,
        });
    }

    auto find_record_field_type_name(
        std::string const& record_type,
        std::string const& field_name
    ) const -> std::string {
        auto parsed_record_type = parse_rendered_type_name(record_type);
        if (!parsed_record_type.has_value()) {
            return {};
        }

        for (auto const& signature : record_field_signatures_) {
            if (signature.field_name != field_name) {
                continue;
            }

            std::unordered_map<std::string, syntax::TypeSyntax> bindings;
            if (match_generic_type_pattern(
                    signature.record_type,
                    *parsed_record_type,
                    signature.generic_parameters,
                    bindings
                )) {
                return render_type_name(substitute_generic_type_bindings(signature.field_type, bindings));
            }
        }
        return {};
    }

    auto has_record_field(
        std::string const& record_type,
        std::string const& field_name
    ) const -> bool {
        return !find_record_field_type_name(record_type, field_name).empty();
    }

    auto record_type_for_declaration(syntax::RecordSyntax const& record) const -> syntax::TypeSyntax {
        syntax::TypeSyntax record_type {.name = record.name};
        for (auto const& generic_parameter : record.generic_parameters) {
            record_type.generic_arguments.push_back(syntax::TypeSyntax {.name = generic_parameter});
        }
        return record_type;
    }

    auto find_record_declaration(syntax::TypeSyntax const& record_type) const -> syntax::RecordSyntax const* {
        for (auto const& record : module_.records) {
            if (record.name != record_type.name) {
                continue;
            }

            std::unordered_map<std::string, syntax::TypeSyntax> bindings;
            if (match_generic_type_pattern(
                    record_type_for_declaration(record),
                    record_type,
                    record.generic_parameters,
                    bindings
                )) {
                return &record;
            }
        }

        return nullptr;
    }

    auto find_record_declaration_by_name(std::string const& record_name) const -> syntax::RecordSyntax const* {
        for (auto const& record : module_.records) {
            if (record.name == record_name) {
                return &record;
            }
        }

        return nullptr;
    }

    auto find_record_constructor_type_name(syntax::ExpressionSyntax const& expression) const -> std::string {
        if (expression.kind != syntax::ExpressionKind::call || !expression.left ||
            expression.left->kind != syntax::ExpressionKind::name) {
            return {};
        }

        auto const* record = find_record_declaration_by_name(expression.left->text);
        if (record == nullptr) {
            return {};
        }

        auto record_type = record_type_for_declaration(*record);
        if (record->generic_parameters.empty() || record->fields.size() != expression.arguments.size()) {
            return render_type_name(record_type);
        }

        std::unordered_map<std::string, syntax::TypeSyntax> bindings;
        for (std::size_t index = 0; index < record->fields.size(); ++index) {
            auto argument_type_name = infer_expression_type_name(expression.arguments[index]);
            if (argument_type_name.empty()) {
                continue;
            }

            auto parsed_argument_type = parse_rendered_type_name(argument_type_name);
            if (!parsed_argument_type.has_value()) {
                continue;
            }

            match_generic_type_pattern(
                record->fields[index].type,
                *parsed_argument_type,
                record->generic_parameters,
                bindings
            );
        }

        return render_type_name(substitute_generic_type_bindings(record_type, bindings));
    }

    auto resolve_type_alias_target(
        syntax::TypeSyntax type
    ) const -> std::optional<syntax::TypeSyntax> {
        auto alias_path = std::unordered_set<std::string> {};
        while (type.generic_arguments.empty()) {
            auto alias = std::ranges::find_if(
                module_.type_aliases,
                [&](syntax::TypeAliasSyntax const& candidate) { return candidate.name == type.name; }
            );
            if (alias != module_.type_aliases.end()) {
                if (!alias_path.insert(alias->name).second) {
                    return std::nullopt;
                }
                type = alias->aliased_type;
                continue;
            }

            auto imported_alias = std::ranges::find_if(
                options_.imported_type_declarations,
                [&](ImportedTypeDeclarationMetadata const& candidate) {
                    return candidate.local_name == type.name &&
                        candidate.lowering_alias_target.has_value();
                }
            );
            if (imported_alias == options_.imported_type_declarations.end()) {
                return type;
            }
            if (!alias_path.insert(imported_alias->local_name).second) {
                return std::nullopt;
            }
            type = *imported_alias->lowering_alias_target;
        }
        return type;
    }

    auto resolve_type_alias_target_name(std::string const& type_name) const
        -> std::optional<std::string> {
        auto parsed_type = parse_rendered_type_name(type_name);
        if (!parsed_type.has_value()) {
            return type_name;
        }
        auto resolved_type = resolve_type_alias_target(std::move(*parsed_type));
        if (!resolved_type.has_value()) {
            return std::nullopt;
        }
        return render_type_name(*resolved_type);
    }

    auto find_choice_variant_signature(
        std::string const& variant_name,
        syntax::TypeSyntax const& choice_type
    ) const -> ChoiceVariantSignature const* {
        auto resolved_choice_type = resolve_type_alias_target(choice_type);
        if (!resolved_choice_type.has_value()) {
            return nullptr;
        }
        for (auto const& signature : choice_variant_signatures_) {
            if (signature.variant_name != variant_name) {
                continue;
            }

            std::unordered_map<std::string, syntax::TypeSyntax> bindings;
            if (match_generic_type_pattern(
                    signature.choice_type,
                    *resolved_choice_type,
                    signature.generic_parameters,
                    bindings
                )) {
                return &signature;
            }
        }

        return nullptr;
    }

    auto is_choice_type(syntax::TypeSyntax const& choice_type) const -> bool {
        auto resolved_choice_type = resolve_type_alias_target(choice_type);
        if (!resolved_choice_type.has_value()) {
            return false;
        }
        for (auto const& signature : choice_variant_signatures_) {
            std::unordered_map<std::string, syntax::TypeSyntax> bindings;
            if (match_generic_type_pattern(
                    signature.choice_type,
                    *resolved_choice_type,
                    signature.generic_parameters,
                    bindings
                )) {
                return true;
            }
        }

        return false;
    }

    auto find_choice_variant_payload_arity(
        std::string const& variant_name,
        syntax::TypeSyntax const& choice_type
    ) const -> std::optional<std::size_t> {
        auto const* signature = find_choice_variant_signature(variant_name, choice_type);
        if (signature == nullptr) {
            return std::nullopt;
        }

        return signature->payloads.size();
    }

    auto find_unique_choice_variant_signature(
        std::string const& variant_name,
        std::size_t payload_count
    ) const -> ChoiceVariantSignature const* {
        auto const* matched_signature = static_cast<ChoiceVariantSignature const*>(nullptr);
        for (auto const& signature : choice_variant_signatures_) {
            if (signature.variant_name != variant_name || signature.payloads.size() != payload_count) {
                continue;
            }

            if (matched_signature != nullptr) {
                return nullptr;
            }
            matched_signature = &signature;
        }

        return matched_signature;
    }

    auto count_choice_variant_signatures(std::string const& variant_name, std::size_t payload_count) const
        -> std::size_t {
        auto count = std::size_t {0};
        for (auto const& signature : choice_variant_signatures_) {
            if (signature.variant_name == variant_name && signature.payloads.size() == payload_count) {
                ++count;
            }
        }

        return count;
    }

    auto find_choice_constructor_type_name(syntax::ExpressionSyntax const& expression) const -> std::string {
        auto constructor_name = std::string {};
        auto payload_count = std::size_t {0};
        if (expression.kind == syntax::ExpressionKind::name) {
            constructor_name = expression.text;
        } else if (expression.kind == syntax::ExpressionKind::call && expression.left &&
                   expression.left->kind == syntax::ExpressionKind::name) {
            constructor_name = expression.left->text;
            payload_count = expression.arguments.size();
        } else {
            return {};
        }

        auto const* signature = find_unique_choice_variant_signature(constructor_name, payload_count);
        if (signature == nullptr) {
            return {};
        }

        auto bindings = std::unordered_map<std::string, syntax::TypeSyntax> {};
        if (!signature->generic_parameters.empty()) {
            std::vector<syntax::TypeSyntax> payload_patterns;
            for (auto const& payload : signature->payloads) {
                payload_patterns.push_back(payload.type);
            }
            auto conflicts = collect_generic_binding_conflicts(
                payload_patterns,
                expression.arguments,
                signature->generic_parameters,
                bindings,
                true,
                true
            );
            if (!conflicts.empty()) {
                return {};
            }
        }

        auto choice_type = substitute_generic_type_bindings(signature->choice_type, bindings);
        if (type_references_any_generic_parameter(choice_type, signature->generic_parameters)) {
            return {};
        }

        return render_type_name(choice_type);
    }

    auto unresolved_choice_constructor_name(syntax::ExpressionSyntax const& expression) const -> std::string {
        auto constructor_name = expression_constructor_name(expression);
        if (constructor_name.empty()) {
            return {};
        }

        auto payload_count = std::size_t {0};
        if (expression.kind == syntax::ExpressionKind::call) {
            payload_count = expression.arguments.size();
        }

        if (count_choice_variant_signatures(constructor_name, payload_count) == 0 ||
            !find_choice_constructor_type_name(expression).empty()) {
            return {};
        }

        return constructor_name;
    }

    auto zero_payload_choice_variant_names_if_enum_like(
        syntax::TypeSyntax const& choice_type
    ) const -> std::optional<std::vector<std::string>> {
        auto resolved_choice_type = resolve_type_alias_target(choice_type);
        if (!resolved_choice_type.has_value()) {
            return std::nullopt;
        }
        std::vector<std::string> variants;
        auto matched_choice = false;
        for (auto const& signature : choice_variant_signatures_) {
            std::unordered_map<std::string, syntax::TypeSyntax> bindings;
            if (!match_generic_type_pattern(
                    signature.choice_type,
                    *resolved_choice_type,
                    signature.generic_parameters,
                    bindings
                )) {
                continue;
            }

            matched_choice = true;
            if (!signature.payloads.empty()) {
                return std::nullopt;
            }
            variants.push_back(signature.variant_name);
        }

        if (!matched_choice || variants.empty()) {
            return std::nullopt;
        }

        return variants;
    }

    auto choice_variant_names_if_payload_bearing(
        syntax::TypeSyntax const& choice_type
    ) const -> std::optional<std::vector<std::string>> {
        auto resolved_choice_type = resolve_type_alias_target(choice_type);
        if (!resolved_choice_type.has_value()) {
            return std::nullopt;
        }
        std::vector<std::string> variants;
        auto matched_choice = false;
        auto has_payload_variant = false;
        for (auto const& signature : choice_variant_signatures_) {
            std::unordered_map<std::string, syntax::TypeSyntax> bindings;
            if (!match_generic_type_pattern(
                    signature.choice_type,
                    *resolved_choice_type,
                    signature.generic_parameters,
                    bindings
                )) {
                continue;
            }

            matched_choice = true;
            has_payload_variant = has_payload_variant || !signature.payloads.empty();
            variants.push_back(signature.variant_name);
        }

        if (!matched_choice || !has_payload_variant || variants.empty()) {
            return std::nullopt;
        }

        return variants;
    }

    auto resolve_choice_pattern_subject_type(
        std::string const& variant_name,
        syntax::TypeSyntax const& subject_type
    ) const -> std::optional<syntax::TypeSyntax> {
        auto resolved_subject_type = resolve_type_alias_target(subject_type);
        if (resolved_subject_type.has_value() &&
            find_choice_variant_signature(variant_name, *resolved_subject_type) != nullptr) {
            return resolved_subject_type;
        }

        if (subject_type.name == "Box" && subject_type.generic_arguments.size() == 1) {
            auto wrapped_type = resolve_type_alias_target(subject_type.generic_arguments.front());
            if (wrapped_type.has_value() &&
                find_choice_variant_signature(variant_name, *wrapped_type) != nullptr) {
                return wrapped_type;
            }
        }

        return std::nullopt;
    }

    auto has_concurrency_marker_constraint(
        std::string const& type_name,
        ConcurrencyMarkerKind marker_kind
    ) const -> bool {
        if (marker_kind == ConcurrencyMarkerKind::transferable) {
            return has_marker_type(transferable_constraint_types_, type_name);
        }

        return has_marker_type(shareable_constraint_types_, type_name);
    }

    auto has_concrete_concurrency_marker(
        std::string const& type_name,
        ConcurrencyMarkerKind marker_kind
    ) const -> bool {
        if (marker_kind == ConcurrencyMarkerKind::transferable) {
            return has_marker_type(transferable_impl_types_, type_name);
        }

        return has_marker_type(shareable_impl_types_, type_name);
    }

    auto has_allowed_concurrency_marker(
        std::string const& type_name,
        ConcurrencyExpressionKind expression_kind
    ) const -> bool {
        if (has_concurrency_marker_constraint(type_name, ConcurrencyMarkerKind::transferable) ||
            has_concrete_concurrency_marker(type_name, ConcurrencyMarkerKind::transferable)) {
            return true;
        }

        if (expression_kind == ConcurrencyExpressionKind::task &&
            (has_concurrency_marker_constraint(type_name, ConcurrencyMarkerKind::shareable) ||
             has_concrete_concurrency_marker(type_name, ConcurrencyMarkerKind::shareable))) {
            return true;
        }

        return false;
    }

    auto validate_concurrency_value_type(
        std::size_t line,
        std::string const& type_name,
        ConcurrencyExpressionKind expression_kind,
        std::string_view value_role
    ) -> void {
        if (type_name.empty() || is_obviously_safe_capture_type(type_name) ||
            has_allowed_concurrency_marker(type_name, expression_kind)) {
            return;
        }

        if (expression_kind == ConcurrencyExpressionKind::thread) {
            diagnostics_.error(
                line,
                "thread " + std::string(value_role) + " type '" + type_name +
                    "' requires future Transferable analysis"
            );
            return;
        }

        diagnostics_.error(
            line,
            "task " + std::string(value_role) + " type '" + type_name +
                "' requires future Transferable/Shareable analysis"
        );
    }

    auto infer_expression_type_name(syntax::ExpressionSyntax const& expression) const -> std::string {
        switch (expression.kind) {
        case syntax::ExpressionKind::task:
        case syntax::ExpressionKind::thread: {
            auto expected_kind = expression.kind == syntax::ExpressionKind::thread
                                     ? ConcurrencyExpressionKind::thread
                                     : ConcurrencyExpressionKind::task;
            for (auto summary = concurrency_expressions_.rbegin();
                 summary != concurrency_expressions_.rend();
                 ++summary) {
                if (summary->line == expression.line && summary->expression_kind == expected_kind) {
                    return summary->result_type_name;
                }
            }
            return {};
        }
        case syntax::ExpressionKind::name: {
            if (expression.text == "unit") {
                return "Unit";
            }
            auto const* binding = find_binding(expression.text);
            if (binding != nullptr) {
                return binding->type_name;
            }
            return find_choice_constructor_type_name(expression);
        }
        case syntax::ExpressionKind::unary:
            if (!expression.left) {
                return {};
            }
            if (expression.text == "await" &&
                is_async_boundary_value_origin(infer_expression_value_origin(*expression.left))) {
                return infer_expression_type_name(*expression.left);
            }
            if (expression.text == "+" || expression.text == "-") {
                auto operand_type_name = infer_expression_type_name(*expression.left);
                auto resolved_operand_type_name = resolve_type_alias_target_name(operand_type_name);
                return resolved_operand_type_name.has_value() &&
                    (is_integer_type_name(*resolved_operand_type_name) ||
                     is_float_type_name(*resolved_operand_type_name))
                    ? operand_type_name
                    : std::string {};
            }
            if (expression.text == "bit_not") {
                auto operand_type_name = infer_expression_type_name(*expression.left);
                auto resolved_operand_type_name = resolve_type_alias_target_name(operand_type_name);
                return resolved_operand_type_name.has_value() &&
                    is_integer_type_name(*resolved_operand_type_name)
                    ? operand_type_name
                    : std::string {};
            }
            if (expression.text == "not") {
                auto operand_type_name = infer_expression_type_name(*expression.left);
                auto resolved_operand_type_name = resolve_type_alias_target_name(operand_type_name);
                return resolved_operand_type_name.has_value() && *resolved_operand_type_name == "Bool"
                    ? "Bool"
                    : std::string {};
            }
            return {};
        case syntax::ExpressionKind::cast:
            return expression.text;
        case syntax::ExpressionKind::string_literal:
            return "Text";
        case syntax::ExpressionKind::boolean_literal:
            return "Bool";
        case syntax::ExpressionKind::integer_literal:
            return "Int64";
        case syntax::ExpressionKind::float_literal:
            return "Float64";
        case syntax::ExpressionKind::array_literal:
            if (expression.arguments.empty()) {
                return {};
            }
            {
                auto element_type_name = infer_expression_type_name(expression.arguments.front());
                if (element_type_name.empty()) {
                    return {};
                }
                for (std::size_t index = 1; index < expression.arguments.size(); ++index) {
                    auto next_type = infer_expression_type_name(expression.arguments[index]);
                    // Nested literals still need the enclosing declaration's element type.
                    if (element_type_name == next_type &&
                        (is_source_declared_record_type_name(element_type_name) ||
                         is_float_type_name(element_type_name) || element_type_name == "Bool" ||
                         is_address_type_name(element_type_name))) {
                        continue;
                    }
                    element_type_name = merge_compatible_integer_type_names(
                        element_type_name,
                        next_type
                    );
                    if (element_type_name.empty()) {
                        return {};
                    }
                }
                return "Array<" + element_type_name + ", " + std::to_string(expression.arguments.size()) + ">";
            }
        case syntax::ExpressionKind::index_access:
            if (!expression.left) {
                return {};
            }
            {
                auto source_type_name = infer_expression_type_name(*expression.left);
                auto resolved_source_type_name = resolve_type_alias_target_name(source_type_name);
                if (!resolved_source_type_name.has_value()) {
                    return {};
                }
                auto pointee_type_name = pointer_pointee_type_name(*resolved_source_type_name);
                if (!pointee_type_name.empty()) {
                    return pointee_type_name;
                }
                return container_element_type_name(*resolved_source_type_name);
            }
        case syntax::ExpressionKind::member_access:
        case syntax::ExpressionKind::null_safe_member_access:
            if (!expression.left) {
                return {};
            }
            {
                auto receiver_type_name = infer_expression_type_name(*expression.left);
                auto record_layout_type_name =
                    record_layout_type_name_for_member_validation(expression.kind, receiver_type_name);
                if (record_layout_type_name.empty()) {
                    return {};
                }
                auto field_type_name = find_record_field_type_name(record_layout_type_name, expression.text);
                if (field_type_name.empty() || expression.kind != syntax::ExpressionKind::null_safe_member_access) {
                    return field_type_name;
                }
                return source_type_base_name(field_type_name) == "Maybe" ? field_type_name
                                                                         : "Maybe<" + field_type_name + ">";
            }
        case syntax::ExpressionKind::call:
            if (!expression.left) {
                return {};
            }
            if (expression.left->kind == syntax::ExpressionKind::member_access ||
                expression.left->kind == syntax::ExpressionKind::null_safe_member_access) {
                auto receiver_type_name = infer_receiver_type_name_for_member_call(*expression.left);
                if (receiver_type_name.empty()) {
                    return {};
                }

                auto return_type_name =
                    find_method_return_type_name(receiver_type_name, expression.left->text, expression.arguments);
                if (return_type_name.empty() ||
                    expression.left->kind != syntax::ExpressionKind::null_safe_member_access) {
                    return return_type_name;
                }
                return source_type_base_name(return_type_name) == "Maybe" ? return_type_name
                                                                           : "Maybe<" + return_type_name + ">";
            }
            if (expression.left->kind != syntax::ExpressionKind::name) {
                return {};
            }
            if (expression.left->text == "address_of") {
                return "Address";
            }
            if (expression.left->text == "Pointer") {
                if (expression.left->generic_arguments.size() == 1) {
                    return "Pointer<" + render_type_name(expression.left->generic_arguments.front()) + ">";
                }
                if (!expected_pointer_type_name_.empty()) {
                    return expected_pointer_type_name_;
                }
                return "Pointer";
            }
            if (expression.left->text == "raw_offset" && !expression.arguments.empty()) {
                auto source_type_name = infer_expression_type_name(expression.arguments.front());
                if (is_pointer_type_name(source_type_name) || is_address_type_name(source_type_name)) {
                    if (source_type_name == "Pointer") {
                        auto recovered_pointer_type_name =
                            recover_explicit_pointer_type_name(expression.arguments.front());
                        if (!recovered_pointer_type_name.empty()) {
                            return recovered_pointer_type_name;
                        }
                    }
                    return source_type_name;
                }
                return {};
            }
            if ((expression.left->text == "raw_read" || expression.left->text == "volatile_read") &&
                !expression.arguments.empty()) {
                auto source_pointer_type_name = infer_expression_type_name(expression.arguments.front());
                auto pointee_type_name = pointer_pointee_type_name(source_pointer_type_name);
                if (!pointee_type_name.empty()) {
                    return pointee_type_name;
                }
                return explicit_pointer_source_pointee_type_name(expression.arguments.front());
            }
            {
                auto record_constructor_type_name = find_record_constructor_type_name(expression);
                if (!record_constructor_type_name.empty()) {
                    return record_constructor_type_name;
                }
            }
            {
                auto choice_constructor_type_name = find_choice_constructor_type_name(expression);
                if (!choice_constructor_type_name.empty()) {
                    return choice_constructor_type_name;
                }
            }
            return find_callable_return_type_name(expression.left->text, expression.arguments);
        case syntax::ExpressionKind::binary:
            if (!expression.left || !expression.right) {
                return {};
            }
            if (expression.text == "==" || expression.text == "!=" || expression.text == "<" ||
                expression.text == "<=" || expression.text == ">" || expression.text == ">=" ||
                expression.text == "and" || expression.text == "or") {
                return "Bool";
            }
            if (expression.text == "+" || expression.text == "-" || expression.text == "*" ||
                expression.text == "/" || expression.text == "%" || expression.text == "bit_and" ||
                expression.text == "bit_or" || expression.text == "bit_xor") {
                if (expression.text != "%") {
                    auto merged_float_type_name = merge_compatible_float_type_names(
                        infer_expression_type_name(*expression.left),
                        infer_expression_type_name(*expression.right),
                        expression.left->kind == syntax::ExpressionKind::float_literal,
                        expression.right->kind == syntax::ExpressionKind::float_literal
                    );
                    if (!merged_float_type_name.empty()) {
                        return merged_float_type_name;
                    }
                }
                return merge_compatible_integer_type_names(
                    infer_expression_type_name(*expression.left),
                    infer_expression_type_name(*expression.right)
                );
            }
            if (expression.text == "shift_left" || expression.text == "shift_right") {
                auto left_type_name = infer_expression_type_name(*expression.left);
                auto right_type_name = infer_expression_type_name(*expression.right);
                auto resolved_left_type_name = resolve_type_alias_target_name(left_type_name);
                auto resolved_right_type_name = resolve_type_alias_target_name(right_type_name);
                return resolved_left_type_name.has_value() && resolved_right_type_name.has_value() &&
                    is_integer_type_name(*resolved_left_type_name) &&
                    is_integer_type_name(*resolved_right_type_name)
                           ? left_type_name
                           : std::string {};
            }
            return {};
        case syntax::ExpressionKind::ternary:
            if (!expression.right || !expression.alternate) {
                return {};
            }
            {
                auto consequence_type_name = infer_expression_type_name(*expression.right);
                auto alternate_type_name = infer_expression_type_name(*expression.alternate);
                if (consequence_type_name == alternate_type_name) {
                    return consequence_type_name;
                }

                return merge_compatible_integer_type_names(consequence_type_name, alternate_type_name);
            }
        default:
            return {};
        }
    }

    auto infer_receiver_type_name_for_member_call(syntax::ExpressionSyntax const& callee_expression) const
        -> std::string {
        if ((callee_expression.kind != syntax::ExpressionKind::member_access &&
             callee_expression.kind != syntax::ExpressionKind::null_safe_member_access) ||
            !callee_expression.left) {
            return {};
        }

        auto receiver_type_name = infer_expression_type_name(*callee_expression.left);
        if (callee_expression.kind == syntax::ExpressionKind::null_safe_member_access) {
            receiver_type_name = maybe_payload_type_name(receiver_type_name);
        }

        auto resolved_receiver_type_name = resolve_type_alias_target_name(receiver_type_name);
        return resolved_receiver_type_name.value_or(std::string {});
    }

    auto merge_value_origins(ValueOriginKind left, ValueOriginKind right) const -> ValueOriginKind {
        if (left == right) {
            return left;
        }

        return ValueOriginKind::none;
    }

    auto is_declared_function_call(syntax::ExpressionSyntax const& expression) const -> bool {
        if (expression.kind != syntax::ExpressionKind::call || !expression.left ||
            expression.left->kind != syntax::ExpressionKind::name) {
            return false;
        }

        auto const& callee_name = expression.left->text;
        if (callee_name == "address_of" || callee_name == "Pointer" || callee_name == "raw_offset" ||
            callee_name == "raw_read" || callee_name == "volatile_read") {
            return false;
        }
        if (!find_record_constructor_type_name(expression).empty() ||
            !find_choice_constructor_type_name(expression).empty()) {
            return false;
        }

        for (auto const& signature : callable_signatures_) {
            if (!signature.foreign && signature.name == callee_name &&
                signature.parameters.size() == expression.arguments.size()) {
                return true;
            }
        }
        return false;
    }

    auto snapshot_scope_stack() const -> ScopeSnapshot {
        return scope_stack_;
    }

    void restore_scope_stack(ScopeSnapshot snapshot) {
        scope_stack_ = std::move(snapshot);
    }

    auto merge_scope_snapshots(std::vector<ScopeSnapshot> const& snapshots) const -> ScopeSnapshot {
        if (snapshots.empty()) {
            return {};
        }

        auto merged = snapshots.front();
        for (std::size_t snapshot_index = 1; snapshot_index < snapshots.size(); ++snapshot_index) {
            auto const& snapshot = snapshots[snapshot_index];
            for (std::size_t scope_index = 0; scope_index < merged.size() && scope_index < snapshot.size(); ++scope_index) {
                for (std::size_t binding_index = 0;
                     binding_index < merged[scope_index].size() && binding_index < snapshot[scope_index].size();
                     ++binding_index) {
                    auto& merged_binding = merged[scope_index][binding_index];
                    auto const& snapshot_binding = snapshot[scope_index][binding_index];

                    merged_binding.value_origin =
                        merge_value_origins(merged_binding.value_origin, snapshot_binding.value_origin);
                    if (merged_binding.type_name != snapshot_binding.type_name) {
                        merged_binding.type_name.clear();
                    }
                }
            }
        }

        return merged;
    }

    auto infer_expression_value_origin(syntax::ExpressionSyntax const& expression) const -> ValueOriginKind {
        switch (expression.kind) {
        case syntax::ExpressionKind::task:
            return ValueOriginKind::task;
        case syntax::ExpressionKind::thread:
            return ValueOriginKind::thread;
        case syntax::ExpressionKind::unary:
            if (expression.text == "await") {
                return ValueOriginKind::none;
            }
            return expression.left ? infer_expression_value_origin(*expression.left) : ValueOriginKind::none;
        case syntax::ExpressionKind::call:
            if (expression.left && expression.left->kind == syntax::ExpressionKind::member_access &&
                expression.left->text == "join") {
                return ValueOriginKind::none;
            }
            if (is_declared_async_call(expression)) {
                return ValueOriginKind::async_call;
            }
            return is_declared_function_call(expression) ? ValueOriginKind::function_call : ValueOriginKind::none;
        case syntax::ExpressionKind::name: {
            auto const* binding = find_binding(expression.text);
            return binding == nullptr ? ValueOriginKind::none : binding->value_origin;
        }
        case syntax::ExpressionKind::ternary:
            if (!expression.right || !expression.alternate) {
                return ValueOriginKind::none;
            }
            return merge_value_origins(
                infer_expression_value_origin(*expression.right),
                infer_expression_value_origin(*expression.alternate)
            );
        case syntax::ExpressionKind::cast:
            return expression.left ? infer_expression_value_origin(*expression.left) : ValueOriginKind::none;
        default:
            return ValueOriginKind::none;
        }
    }

    auto is_literal_switch_subpattern(syntax::ExpressionSyntax const& pattern) const -> bool {
        return pattern.kind == syntax::ExpressionKind::integer_literal ||
               pattern.kind == syntax::ExpressionKind::string_literal ||
               pattern.kind == syntax::ExpressionKind::boolean_literal;
    }

    auto normalized_integer_literal_text(std::string const& text) const -> std::string {
        std::string normalized;
        for (auto const character : text) {
            if (character != '_') {
                normalized += character;
            }
        }
        return normalized;
    }

    auto switch_integer_constant_text(syntax::ExpressionSyntax const& pattern) const -> std::optional<std::string> {
        if (pattern.kind == syntax::ExpressionKind::integer_literal) {
            return normalized_integer_literal_text(pattern.text);
        }

        auto resolved_cast_type_name = resolve_type_alias_target_name(pattern.text);
        if (pattern.kind == syntax::ExpressionKind::cast && pattern.left &&
            pattern.left->kind == syntax::ExpressionKind::integer_literal && resolved_cast_type_name.has_value() &&
            is_integer_type_name(*resolved_cast_type_name)) {
            return normalized_integer_literal_text(pattern.left->text);
        }

        return std::nullopt;
    }

    auto switch_literal_pattern_key(syntax::ExpressionSyntax const& pattern) const -> std::optional<std::string> {
        auto integer_constant = switch_integer_constant_text(pattern);
        if (integer_constant.has_value()) {
            return "int:" + *integer_constant;
        }
        if (pattern.kind == syntax::ExpressionKind::boolean_literal) {
            return "bool:" + pattern.text;
        }
        if (pattern.kind == syntax::ExpressionKind::string_literal) {
            return "string:" + pattern.text;
        }
        return std::nullopt;
    }

    auto render_switch_literal_pattern(syntax::ExpressionSyntax const& pattern) const -> std::string {
        if (pattern.kind == syntax::ExpressionKind::string_literal) {
            if (pattern.text.size() >= 2 && pattern.text.front() == '"' && pattern.text.back() == '"') {
                return pattern.text;
            }
            return "\"" + pattern.text + "\"";
        }
        if (pattern.kind == syntax::ExpressionKind::cast && pattern.left &&
            pattern.left->kind == syntax::ExpressionKind::integer_literal) {
            return pattern.left->text + " as " + pattern.text;
        }
        return pattern.text;
    }

    auto is_switch_value_pattern_type_compatible(
        syntax::ExpressionSyntax const& pattern,
        std::string const& subject_type_name,
        std::string const& pattern_type_name
    ) const -> bool {
        if (subject_type_name.empty() || pattern_type_name.empty()) {
            return true;
        }

        auto resolved_subject_type_name = resolve_type_alias_target_name(subject_type_name);
        auto resolved_pattern_type_name = resolve_type_alias_target_name(pattern_type_name);
        if (!resolved_subject_type_name.has_value() || !resolved_pattern_type_name.has_value()) {
            return false;
        }

        if (subject_type_name == pattern_type_name || *resolved_subject_type_name == *resolved_pattern_type_name) {
            return true;
        }

        if (pattern.kind == syntax::ExpressionKind::integer_literal &&
            is_integer_type_name(*resolved_subject_type_name)) {
            return true;
        }

        if (is_integer_type_name(*resolved_subject_type_name) && is_integer_type_name(*resolved_pattern_type_name) &&
            are_low_level_read_types_compatible(*resolved_pattern_type_name, *resolved_subject_type_name)) {
            return true;
        }

        return false;
    }

    void validate_switch_value_pattern_type(
        syntax::ExpressionSyntax const& pattern,
        std::optional<syntax::TypeSyntax> const& subject_type
    ) {
        if (!subject_type.has_value() || pattern.kind == syntax::ExpressionKind::name ||
            pattern.kind == syntax::ExpressionKind::call) {
            return;
        }

        auto subject_type_name = render_type_name(*subject_type);
        auto pattern_type_name = infer_expression_type_name(pattern);
        if (pattern_type_name.empty()) {
            return;
        }

        if (!is_switch_value_pattern_type_compatible(pattern, subject_type_name, pattern_type_name)) {
            diagnostics_.error(
                pattern.line,
                "switch value pattern type '" + pattern_type_name + "' does not match switched expression type '" +
                    subject_type_name + "'"
            );
        }
    }

    auto is_builtin_constructor_name(std::string const& name) const -> bool {
        return name == "Some" || name == "Empty" || name == "Ok" || name == "Error";
    }

    auto is_unsafe_intrinsic_name(std::string const& name) const -> bool {
        return name == "raw_read" || name == "raw_write" || name == "raw_offset" || name == "address_of" ||
               name == "volatile_read" || name == "volatile_write";
    }

    auto is_pointer_constructor_call(syntax::ExpressionSyntax const& expression) const -> bool {
        return expression.kind == syntax::ExpressionKind::call && expression.left &&
               expression.left->kind == syntax::ExpressionKind::name && expression.left->text == "Pointer";
    }

    auto read_intrinsic_name(syntax::ExpressionSyntax const& expression) const -> std::string {
        if (expression.kind != syntax::ExpressionKind::call || !expression.left ||
            expression.left->kind != syntax::ExpressionKind::name) {
            return {};
        }

        if (expression.left->text == "raw_read" || expression.left->text == "volatile_read") {
            return expression.left->text;
        }

        return {};
    }

    auto address_of_operand_type_name(syntax::ExpressionSyntax const& expression) const -> std::string {
        if (expression.kind != syntax::ExpressionKind::call || !expression.left ||
            expression.left->kind != syntax::ExpressionKind::name || expression.left->text != "address_of" ||
            expression.arguments.empty()) {
            return {};
        }

        return infer_expression_type_name(expression.arguments.front());
    }

    auto recover_explicit_pointer_type_name(syntax::ExpressionSyntax const& expression) const -> std::string {
        if (is_pointer_constructor_call(expression) && !expression.arguments.empty()) {
            if (expression.left->generic_arguments.size() == 1) {
                return "Pointer<" + render_type_name(expression.left->generic_arguments.front()) + ">";
            }
            auto source_type_name = address_of_operand_type_name(expression.arguments.front());
            if (!source_type_name.empty()) {
                return "Pointer<" + source_type_name + ">";
            }
            return {};
        }

        if (expression.kind == syntax::ExpressionKind::call && expression.left &&
            expression.left->kind == syntax::ExpressionKind::name && expression.left->text == "raw_offset" &&
            !expression.arguments.empty()) {
            return recover_explicit_pointer_type_name(expression.arguments.front());
        }

        return {};
    }

    auto explicit_pointer_source_pointee_type_name(syntax::ExpressionSyntax const& expression) const
        -> std::string {
        auto inferred_type_name = infer_expression_type_name(expression);
        auto inferred_pointee_type_name = pointer_pointee_type_name(inferred_type_name);
        if (!inferred_pointee_type_name.empty()) {
            return inferred_pointee_type_name;
        }

        return pointer_pointee_type_name(recover_explicit_pointer_type_name(expression));
    }

    auto validate_read_result_type(
        syntax::ExpressionSyntax const& expression,
        std::string const& expected_type_name,
        std::size_t line,
        std::string_view context_description
    ) -> bool {
        if (expression.kind == syntax::ExpressionKind::ternary) {
            if (expression.right &&
                validate_read_result_type(*expression.right, expected_type_name, line, context_description)) {
                return true;
            }
            if (expression.alternate &&
                validate_read_result_type(*expression.alternate, expected_type_name, line, context_description)) {
                return true;
            }
            return false;
        }

        auto intrinsic_name = read_intrinsic_name(expression);
        if (intrinsic_name.empty() || expected_type_name.empty()) {
            return false;
        }

        auto inferred_type_name = infer_expression_type_name(expression);
        if (!inferred_type_name.empty() &&
            !are_resolved_low_level_read_types_compatible(inferred_type_name, expected_type_name)) {
            diagnostics_.error(
                line,
                intrinsic_name + " result type '" + inferred_type_name + "' does not match " +
                    std::string(context_description) + " type '" + expected_type_name + "'"
            );
            return true;
        }

        return false;
    }

    auto validate_typed_expression_compatibility(
        syntax::ExpressionSyntax const& expression,
        std::string const& expected_type_name,
        std::size_t line,
        std::string_view context_description,
        std::string_view expected_type_description = "declared type"
    ) -> bool {
        if (expected_type_name.empty() || is_pointer_type_name(expected_type_name) ||
            is_address_type_name(expected_type_name)) {
            return false;
        }

        if (expression.kind == syntax::ExpressionKind::ternary) {
            if (expression.right &&
                validate_typed_expression_compatibility(
                    *expression.right,
                    expected_type_name,
                    line,
                    context_description,
                    expected_type_description
                )) {
                return true;
            }
            if (expression.alternate &&
                validate_typed_expression_compatibility(
                    *expression.alternate,
                    expected_type_name,
                    line,
                    context_description,
                    expected_type_description
                )) {
                return true;
            }
            return false;
        }

        auto inferred_type_name = infer_expression_type_name(expression);
        auto inferred_type = parse_rendered_type_name(inferred_type_name);
        auto expected_type = parse_rendered_type_name(expected_type_name);
        if (expected_type.has_value() && expression.kind == syntax::ExpressionKind::array_literal) {
            auto diagnostic_count_before_array = diagnostics_.entries().size();
            if (validate_constant_array_literal_initializer(expression, *expected_type)) {
                return diagnostics_.entries().size() != diagnostic_count_before_array;
            }
        }

        auto resolved_expected_type = expected_type.has_value()
            ? resolve_type_alias_target(*expected_type)
            : std::optional<syntax::TypeSyntax> {};
        auto const* expected_record = resolved_expected_type.has_value()
            ? find_record_declaration(*resolved_expected_type)
            : nullptr;
        auto expected_record_is_aliased = expected_type.has_value() && resolved_expected_type.has_value() &&
            render_type_name(*expected_type) != render_type_name(*resolved_expected_type);
        auto record_inference_needs_expected_context =
            inferred_type_name.empty() ||
            (expected_record != nullptr && inferred_type.has_value() &&
             contains_generic_parameter(*inferred_type, expected_record->generic_parameters));
        auto constructor_matches_expected_record =
            expression.kind == syntax::ExpressionKind::call && expression.left &&
            expression.left->kind == syntax::ExpressionKind::name && resolved_expected_type.has_value() &&
            expression.left->text == resolved_expected_type->name;
        auto has_existing_expression_diagnostic = std::any_of(
            diagnostics_.entries().begin(),
            diagnostics_.entries().end(),
            [&](auto const& diagnostic) {
                return diagnostic.line == expression.line;
            }
        );
        if (!has_existing_expression_diagnostic && constructor_matches_expected_record &&
            (record_inference_needs_expected_context || expected_record_is_aliased)) {
            auto record_result = validate_matching_record_constructor_initializer(
                expression,
                *resolved_expected_type,
                context_description
            );
            if (record_result.has_value()) {
                return *record_result;
            }
        }

        auto diagnostic_count_before_choice = diagnostics_.entries().size();
        if (validate_choice_constructor_expression(expression, expected_type_name)) {
            return diagnostics_.entries().size() != diagnostic_count_before_choice;
        }

        if (inferred_type_name.empty() || are_type_names_compatible(inferred_type_name, expected_type_name)) {
            return false;
        }

        if (resolved_expected_type && resolved_expected_type->name == "Array" &&
            inferred_type && fixed_array_types_compatible(*inferred_type, *resolved_expected_type)) {
            return false;
        }

        if (expression.kind == syntax::ExpressionKind::integer_literal && is_integer_type_name(expected_type_name)) {
            return false;
        }
        if (expression.kind == syntax::ExpressionKind::float_literal && is_float_type_name(expected_type_name)) {
            return false;
        }

        diagnostics_.error(
            line,
            std::string(context_description) + " type '" + inferred_type_name +
                "' does not match " + std::string(expected_type_description) + " '" +
                expected_type_name + "'"
        );
        return true;
    }

    void validate_call_argument_types(syntax::ExpressionSyntax const& expression) {
        if (expression.kind != syntax::ExpressionKind::call || !expression.left) {
            return;
        }

        if (expression.left->kind == syntax::ExpressionKind::name) {
            auto const* arity_mismatch = static_cast<CallableSignature const*>(nullptr);
            for (auto const& signature : callable_signatures_) {
                if (signature.name != expression.left->text) {
                    continue;
                }
                if (signature.parameters.size() != expression.arguments.size()) {
                    arity_mismatch = &signature;
                    continue;
                }

                std::unordered_map<std::string, syntax::TypeSyntax> bindings;
                auto conflicting_argument_indices = bind_argument_generic_types(
                    signature.parameters,
                    expression.arguments,
                    signature.generic_parameters,
                    bindings
                );
                auto diagnosed_indices = validate_generic_binding_conflicts(
                    signature.parameters,
                    expression.arguments,
                    signature.generic_parameters,
                    bindings,
                    conflicting_argument_indices,
                    "function"
                );
                validate_bound_argument_types(
                    signature.parameters,
                    expression.arguments,
                    signature.generic_parameters,
                    bindings,
                    diagnosed_indices,
                    "function",
                    0,
                    signature.foreign
                );
                if (conflicting_argument_indices.empty()) {
                    validate_where_constraint_bindings(
                        signature.where_constraints,
                        bindings,
                        "generic function",
                        signature.name,
                        expression.line
                    );
                }
                return;
            }
            if (arity_mismatch != nullptr) {
                auto expected_count = arity_mismatch->parameters.size();
                auto actual_count = expression.arguments.size();
                diagnostics_.error(
                    expression.line,
                    "function '" + expression.left->text + "' expects " +
                        std::to_string(expected_count) + " argument" + (expected_count == 1 ? "" : "s") +
                        " but received " + std::to_string(actual_count)
                );
            }
            return;
        }

        if (expression.left->kind != syntax::ExpressionKind::member_access &&
            expression.left->kind != syntax::ExpressionKind::null_safe_member_access) {
            return;
        }

        if (expression.left->kind == syntax::ExpressionKind::member_access && expression.left->text == "join") {
            return;
        }

        auto receiver_type_name = infer_receiver_type_name_for_member_call(*expression.left);
        if (expression.left->kind == syntax::ExpressionKind::null_safe_member_access && expression.left->left) {
            auto null_safe_base_type_name = infer_expression_type_name(*expression.left->left);
            if (!null_safe_base_type_name.empty() && receiver_type_name.empty()) {
                diagnostics_.error(
                    expression.line,
                    "null-safe access requires Maybe base: " + null_safe_base_type_name
                );
                return;
            }
        }

        auto parsed_receiver_type = parse_rendered_type_name(receiver_type_name);
        if (!parsed_receiver_type.has_value()) {
            return;
        }

        auto const* arity_mismatch = static_cast<MethodReturnSignature const*>(nullptr);
        auto arity_mismatch_offset = std::size_t {0};
        for (auto const& signature : method_return_signatures_) {
            auto argument_offset = method_argument_offset(signature.parameters);
            if (signature.method_name != expression.left->text) {
                continue;
            }

            std::unordered_set<std::string> receiver_placeholder_set;
            collect_receiver_generic_placeholder_names(signature.receiver_type, receiver_placeholder_set);
            std::vector<std::string> receiver_placeholders(
                receiver_placeholder_set.begin(),
                receiver_placeholder_set.end()
            );

            std::unordered_map<std::string, syntax::TypeSyntax> bindings;
            if (!match_generic_type_pattern(
                    signature.receiver_type,
                    *parsed_receiver_type,
                    receiver_placeholders,
                    bindings
                )) {
                continue;
            }

            if (signature.parameters.size() != expression.arguments.size() + argument_offset) {
                arity_mismatch = &signature;
                arity_mismatch_offset = argument_offset;
                continue;
            }

            auto generic_parameters = signature.generic_parameters;
            generic_parameters.insert(
                generic_parameters.end(),
                receiver_placeholders.begin(),
                receiver_placeholders.end()
            );
            auto conflicting_argument_indices = bind_argument_generic_types(
                signature.parameters,
                expression.arguments,
                generic_parameters,
                bindings,
                argument_offset
            );
            auto diagnosed_indices = validate_generic_binding_conflicts(
                signature.parameters,
                expression.arguments,
                generic_parameters,
                bindings,
                conflicting_argument_indices,
                "method",
                argument_offset
            );
            validate_bound_argument_types(
                signature.parameters,
                expression.arguments,
                generic_parameters,
                bindings,
                diagnosed_indices,
                "method",
                argument_offset
            );
            if (conflicting_argument_indices.empty()) {
                validate_where_constraint_bindings(
                    signature.where_constraints,
                    bindings,
                    "generic method",
                    signature.method_name,
                    expression.line
                );
            }
            return;
        }

        if (arity_mismatch != nullptr) {
            auto expected_count = arity_mismatch->parameters.size() - arity_mismatch_offset;
            auto actual_count = expression.arguments.size();
            diagnostics_.error(
                expression.line,
                "method '" + expression.left->text + "' expects " +
                    std::to_string(expected_count) + " argument" + (expected_count == 1 ? "" : "s") +
                    " but received " + std::to_string(actual_count)
            );
            return;
        }

        if ((expression.left->kind == syntax::ExpressionKind::null_safe_member_access ||
             is_source_declared_choice_type_name(receiver_type_name)) &&
            find_method_return_type_name(receiver_type_name, expression.left->text, expression.arguments).empty()) {
            diagnostics_.error(
                expression.line,
                "type '" + receiver_type_name + "' has no method '" + expression.left->text + "'"
            );
        }
    }

    void validate_pointer_constructor_operands(syntax::ExpressionSyntax const& expression) {
        if (!is_pointer_constructor_call(expression)) {
            return;
        }

        if (expression.arguments.size() != 1) {
            diagnostics_.error(
                expression.line,
                "Pointer construction currently requires exactly one source argument"
            );
            return;
        }

        auto expected_pointee_type_name = pointer_pointee_type_name(expected_pointer_type_name_);
        if (expression.left->generic_arguments.size() > 1) {
            diagnostics_.error(
                expression.line,
                "Pointer construction currently accepts at most one type argument"
            );
            return;
        }
        if (expression.left->generic_arguments.size() == 1) {
            auto explicit_pointee_type_name = render_type_name(expression.left->generic_arguments.front());
            if (!expected_pointee_type_name.empty() &&
                !are_resolved_low_level_read_types_compatible(
                    explicit_pointee_type_name,
                    expected_pointee_type_name
                )) {
                diagnostics_.error(
                    expression.line,
                    "Pointer construction element type '" + explicit_pointee_type_name +
                        "' does not match expected pointer element type '" + expected_pointee_type_name + "'"
                );
                return;
            }
        }
        auto source_operand_type_name = address_of_operand_type_name(expression.arguments.front());
        auto source_type_name = infer_expression_type_name(expression.arguments.front());
        if (!source_type_name.empty()) {
            if (!is_address_type_name(source_type_name)) {
                diagnostics_.error(
                    expression.line,
                    "Pointer construction currently requires an address-like source argument"
                );
            }

            if (!expected_pointee_type_name.empty() && !source_operand_type_name.empty() &&
                !are_resolved_low_level_read_types_compatible(source_operand_type_name, expected_pointee_type_name)) {
                diagnostics_.error(
                    expression.line,
                    "Pointer construction source type '" + source_operand_type_name +
                        "' does not match expected pointer element type '" + expected_pointee_type_name + "'"
                );
            }
            return;
        }

        if (!is_structurally_address_like_expression(expression.arguments.front())) {
            diagnostics_.error(
                expression.line,
                "Pointer construction currently requires an address-like source argument"
            );
            return;
        }

        if (!expected_pointee_type_name.empty() && !source_operand_type_name.empty() &&
            !are_resolved_low_level_read_types_compatible(source_operand_type_name, expected_pointee_type_name)) {
            diagnostics_.error(
                expression.line,
                "Pointer construction source type '" + source_operand_type_name +
                    "' does not match expected pointer element type '" + expected_pointee_type_name + "'"
            );
        }
    }

    void validate_index_access_operands(syntax::ExpressionSyntax const& expression) {
        if (expression.kind != syntax::ExpressionKind::index_access || expression.arguments.empty()) {
            return;
        }

        auto const& index = expression.arguments.front();
        auto index_type_name = infer_expression_type_name(index);
        if (expression.left) {
            auto base_type_name = infer_expression_type_name(*expression.left);
            auto resolved_base_type_name = resolve_type_alias_target_name(base_type_name);
            if (!base_type_name.empty() &&
                (!resolved_base_type_name.has_value() ||
                 !is_indexable_type_name(*resolved_base_type_name))) {
                diagnostics_.error(
                    expression.line,
                    "index access requires Array, View, DynamicArray, or Pointer base: " + base_type_name
                );
                return;
            }
            if (resolved_base_type_name && resolved_base_type_name->starts_with("Array<")) {
                using Kind = syntax::ExpressionKind;
                auto const* literal = &index;
                if (index.kind == Kind::cast && index.left && index_limit(index.text)) {
                    literal = index.left.get();
                }
                auto const negative = literal->kind == Kind::unary && literal->text == "-" && literal->left;
                if (negative) {
                    literal = literal->left.get();
                }
                auto const is_literal = literal->kind == Kind::integer_literal;
                auto value = is_literal ? literal_index(*literal) : known_index_value(index, index_type_name);
                // A failed literal parse exceeds the index domain. An unknown expression needs a runtime check.
                if (is_literal || value) {
                    auto array = fixed_array_source_type(*resolved_base_type_name);
                    if (array && (!value || (negative && *value != 0) || *value >= array->length)) {
                        diagnostics_.error(index.line, "fixed-array index out of bounds for length " +
                            std::to_string(array->length));
                        return;
                    }
                }
            }
        }

        auto resolved_index_type_name = resolve_type_alias_target_name(index_type_name);
        if (!index_type_name.empty() &&
            (!resolved_index_type_name.has_value() ||
             !is_integer_type_name(*resolved_index_type_name))) {
            diagnostics_.error(
                expression.line,
                "index access currently requires an integer index expression"
            );
        }
    }

    void validate_member_access_operand(syntax::ExpressionSyntax const& expression) {
        if ((expression.kind != syntax::ExpressionKind::member_access &&
             expression.kind != syntax::ExpressionKind::null_safe_member_access) ||
            !expression.left) {
            return;
        }

        auto receiver_type_name = infer_expression_type_name(*expression.left);
        if (receiver_type_name.empty()) {
            return;
        }

        if (expression.kind == syntax::ExpressionKind::null_safe_member_access &&
            maybe_payload_type_name(receiver_type_name).empty()) {
            diagnostics_.error(
                expression.line,
                "null-safe access requires Maybe base: " + receiver_type_name
            );
            return;
        }

        auto record_layout_type_name =
            record_layout_type_name_for_member_validation(expression.kind, receiver_type_name);
        if (!record_layout_type_name.empty() && has_record_field(record_layout_type_name, expression.text)) {
            return;
        }
        auto diagnostic_type_name = member_access_diagnostic_type_name(expression.kind, receiver_type_name);
        if (!is_primitive_scalar_type_name(diagnostic_type_name) && record_layout_type_name.empty() &&
            !is_source_declared_choice_type_name(diagnostic_type_name)) {
            return;
        }

        diagnostics_.error(
            expression.line,
            "type '" + diagnostic_type_name + "' has no member '" + expression.text + "'"
        );
    }

    void validate_scalar_operator_operands(syntax::ExpressionSyntax const& expression) {
        if (expression.kind == syntax::ExpressionKind::unary && expression.left &&
            (expression.text == "+" || expression.text == "-" || expression.text == "bit_not" ||
             expression.text == "not")) {
            auto operand_type_name = infer_expression_type_name(*expression.left);
            auto resolved_operand_type_name = resolve_type_alias_target_name(operand_type_name);
            if (operand_type_name.empty() || !resolved_operand_type_name.has_value()) {
                return;
            }

            auto requirement = std::string {};
            auto accepts_operand = false;
            if (expression.text == "+") {
                requirement = "an integer or Float operand";
                accepts_operand = is_integer_type_name(*resolved_operand_type_name) ||
                    is_float_type_name(*resolved_operand_type_name);
            } else if (expression.text == "bit_not") {
                requirement = "an integer operand";
                accepts_operand = is_integer_type_name(*resolved_operand_type_name);
            } else if (expression.text == "-") {
                requirement = "a signed integer or Float operand";
                accepts_operand = is_signed_integer_type_name(*resolved_operand_type_name) ||
                    is_float_type_name(*resolved_operand_type_name);
            } else {
                requirement = "a Bool operand";
                accepts_operand = *resolved_operand_type_name == "Bool";
            }

            if (!accepts_operand) {
                diagnostics_.error(
                    expression.line,
                    "unary operator '" + expression.text + "' requires " + requirement + ", received '" +
                        operand_type_name + "'"
                );
            }
            return;
        }

        if (expression.kind != syntax::ExpressionKind::binary || !expression.left || !expression.right) {
            return;
        }

        auto left_type_name = infer_expression_type_name(*expression.left);
        auto right_type_name = infer_expression_type_name(*expression.right);
        auto resolved_left_type_name = resolve_type_alias_target_name(left_type_name);
        auto resolved_right_type_name = resolve_type_alias_target_name(right_type_name);
        if (left_type_name.empty() || right_type_name.empty() || !resolved_left_type_name.has_value() ||
            !resolved_right_type_name.has_value()) {
            return;
        }

        auto parsed_left_type = parse_rendered_type_name(*resolved_left_type_name);
        auto parsed_right_type = parse_rendered_type_name(*resolved_right_type_name);
        if (!parsed_left_type.has_value() || !parsed_right_type.has_value() ||
            current_generic_scope_.contains(parsed_left_type->name) ||
            current_generic_scope_.contains(parsed_right_type->name) ||
            !is_known_type_reference(*parsed_left_type, current_generic_scope_, receiver_context_active_) ||
            !is_known_type_reference(*parsed_right_type, current_generic_scope_, receiver_context_active_)) {
            return;
        }

        if (analyzing_constant_initializer_ && expression.text == "+" &&
            is_address_type_name(*resolved_left_type_name)) {
            return;
        }

        if (expression.text == "and" || expression.text == "or") {
            if (*resolved_left_type_name != "Bool" || *resolved_right_type_name != "Bool") {
                diagnostics_.error(
                    expression.line,
                    "binary operator '" + expression.text +
                        "' requires Bool operands, received '" + left_type_name + "' and '" +
                        right_type_name + "'"
                );
            }
            return;
        }

        auto const is_float_arithmetic_operator =
            expression.text == "+" || expression.text == "-" || expression.text == "*" ||
            expression.text == "/";
        auto const has_float_operand =
            is_float_type_name(*resolved_left_type_name) || is_float_type_name(*resolved_right_type_name);
        if (is_float_arithmetic_operator && has_float_operand) {
            auto merged_float_type_name = merge_compatible_float_type_names(
                left_type_name,
                right_type_name,
                expression.left->kind == syntax::ExpressionKind::float_literal,
                expression.right->kind == syntax::ExpressionKind::float_literal
            );
            if (merged_float_type_name.empty()) {
                diagnostics_.error(
                    expression.line,
                    "binary operator '" + expression.text +
                        "' requires compatible Float operands, received '" + left_type_name + "' and '" +
                        right_type_name + "'"
                );
            }
            return;
        }

        auto const is_integer_binary_operator =
            expression.text == "+" || expression.text == "-" || expression.text == "*" ||
            expression.text == "/" || expression.text == "%" || expression.text == "bit_and" ||
            expression.text == "bit_or" || expression.text == "bit_xor" ||
            expression.text == "shift_left" || expression.text == "shift_right";
        if (is_integer_binary_operator) {
            if (!is_integer_type_name(*resolved_left_type_name) ||
                !is_integer_type_name(*resolved_right_type_name)) {
                diagnostics_.error(
                    expression.line,
                    "binary operator '" + expression.text +
                        "' requires integer operands, received '" + left_type_name + "' and '" +
                        right_type_name + "'"
                );
            } else if (merge_compatible_integer_type_names(left_type_name, right_type_name).empty()) {
                diagnostics_.error(
                    expression.line,
                    "binary operator '" + expression.text +
                        "' requires compatible integer operands, received '" + left_type_name + "' and '" +
                        right_type_name + "'"
                );
            }
            return;
        }

        auto const is_equality_operator = expression.text == "==" || expression.text == "!=";
        auto const is_ordered_comparison_operator =
            expression.text == "<" || expression.text == "<=" || expression.text == ">" ||
            expression.text == ">=";
        if (!is_equality_operator && !is_ordered_comparison_operator) {
            return;
        }

        auto const has_compatible_integer_operands =
            is_integer_type_name(*resolved_left_type_name) &&
            is_integer_type_name(*resolved_right_type_name) &&
            !merge_compatible_integer_type_names(left_type_name, right_type_name).empty();
        auto const has_compatible_float_operands =
            is_float_type_name(*resolved_left_type_name) &&
            is_float_type_name(*resolved_right_type_name) &&
            (*resolved_left_type_name == *resolved_right_type_name ||
             expression.left->kind == syntax::ExpressionKind::float_literal ||
             expression.right->kind == syntax::ExpressionKind::float_literal);
        auto const has_boolean_operands =
            *resolved_left_type_name == "Bool" && *resolved_right_type_name == "Bool";

        if (is_equality_operator &&
            (has_compatible_integer_operands || has_compatible_float_operands || has_boolean_operands)) {
            return;
        }
        if (is_ordered_comparison_operator &&
            (has_compatible_integer_operands || has_compatible_float_operands)) {
            return;
        }

        if (is_ordered_comparison_operator &&
            (*resolved_left_type_name == "Bool" || *resolved_right_type_name == "Bool")) {
            diagnostics_.error(
                expression.line,
                "ordered comparison operator '" + expression.text +
                    "' does not accept Bool operands, received '" + left_type_name + "' and '" +
                    right_type_name + "'"
            );
            return;
        }

        diagnostics_.error(
            expression.line,
            std::string {is_equality_operator ? "equality" : "ordered comparison"} + " operator '" +
                expression.text + "' requires compatible " +
                (is_equality_operator ? "Bool, integer, or Float" : "integer or Float") +
                " operands, received '" + left_type_name + "' and '" + right_type_name + "'"
        );
    }

    auto is_declared_unsafe_call(syntax::ExpressionSyntax const& expression) const -> bool {
        if (expression.kind != syntax::ExpressionKind::call || !expression.left) {
            return false;
        }

        if (expression.left->kind == syntax::ExpressionKind::name) {
            return has_unsafe_callable_name(expression.left->text);
        }

        if (expression.left->kind == syntax::ExpressionKind::member_access ||
            expression.left->kind == syntax::ExpressionKind::null_safe_member_access) {
            auto receiver_type = infer_receiver_type_name_for_member_call(*expression.left);
            if (receiver_type.empty()) {
                return false;
            }

            return has_unsafe_method_signature(receiver_type, expression.left->text);
        }

        return false;
    }

    auto is_addressable_storage_expression(syntax::ExpressionSyntax const& expression) const -> bool {
        switch (expression.kind) {
        case syntax::ExpressionKind::name:
            return true;
        case syntax::ExpressionKind::member_access:
        case syntax::ExpressionKind::index_access:
            return expression.left && is_addressable_storage_expression(*expression.left);
        default:
            return false;
        }
    }

    auto is_structurally_address_like_expression(syntax::ExpressionSyntax const& expression) const -> bool {
        if (expression.kind == syntax::ExpressionKind::name) {
            return true;
        }

        if (expression.kind == syntax::ExpressionKind::call && expression.left &&
            expression.left->kind == syntax::ExpressionKind::name) {
            return expression.left->text == "address_of" || expression.left->text == "raw_offset";
        }

        return false;
    }

    auto constant_address_expression_type_name(
        syntax::ExpressionSyntax const& expression
    ) const -> std::string {
        if (expression.kind == syntax::ExpressionKind::name) {
            auto type_name = infer_expression_type_name(expression);
            return is_address_type_name(type_name) ? type_name : std::string {};
        }

        if (expression.kind != syntax::ExpressionKind::binary || expression.text != "+" ||
            !expression.left || !expression.right) {
            return {};
        }

        auto left_type_name = constant_address_expression_type_name(*expression.left);
        auto right_type_name = infer_expression_type_name(*expression.right);
        auto resolved_right_type_name = resolve_type_alias_target_name(right_type_name);
        if (left_type_name.empty() || !resolved_right_type_name.has_value() ||
            !is_integer_type_name(*resolved_right_type_name)) {
            return {};
        }
        return left_type_name;
    }

    auto is_structurally_pointer_like_expression(syntax::ExpressionSyntax const& expression) const -> bool {
        if (expression.kind == syntax::ExpressionKind::name) {
            return true;
        }

        if (expression.kind == syntax::ExpressionKind::call && expression.left &&
            expression.left->kind == syntax::ExpressionKind::name) {
            return expression.left->text == "Pointer" || expression.left->text == "raw_offset";
        }

        return false;
    }

    void validate_pointer_typed_expression(
        syntax::ExpressionSyntax const& expression,
        std::size_t line,
        std::string_view context_description
    ) {
        if (expression.kind == syntax::ExpressionKind::ternary) {
            if (expression.right) {
                auto diagnostic_count_before_right = diagnostics_.entries().size();
                validate_pointer_typed_expression(*expression.right, line, context_description);
                if (diagnostics_.entries().size() != diagnostic_count_before_right) {
                    return;
                }
            }
            if (expression.alternate) {
                validate_pointer_typed_expression(*expression.alternate, line, context_description);
            }
            return;
        }

        auto inferred_type_name = infer_expression_type_name(expression);
        auto expected_pointee_type_name = pointer_pointee_type_name(expected_pointer_type_name_);
        if (!expected_pointee_type_name.empty() && expression.kind == syntax::ExpressionKind::call && expression.left &&
            expression.left->kind == syntax::ExpressionKind::name && expression.left->text == "raw_offset") {
            auto source_pointee_type_name = explicit_pointer_source_pointee_type_name(expression.arguments.front());
            if (!source_pointee_type_name.empty() &&
                !are_resolved_low_level_read_types_compatible(source_pointee_type_name, expected_pointee_type_name)) {
                diagnostics_.error(
                    line,
                    "raw_offset source pointer element type '" + source_pointee_type_name +
                        "' does not match expected pointer element type '" + expected_pointee_type_name + "'"
                );
                return;
            }
        }

        if (!inferred_type_name.empty()) {
            if (!is_pointer_type_name(inferred_type_name)) {
                diagnostics_.error(
                    line,
                    std::string(context_description) + " currently requires a structurally pointer-like expression"
                );
                return;
            }

            if (!expected_pointee_type_name.empty()) {
                auto inferred_pointee_type_name = pointer_pointee_type_name(inferred_type_name);
                if (!inferred_pointee_type_name.empty() &&
                    !are_resolved_low_level_read_types_compatible(
                        inferred_pointee_type_name,
                        expected_pointee_type_name
                    )) {
                    diagnostics_.error(
                        line,
                        std::string(context_description) + " pointer element type '" + inferred_pointee_type_name +
                            "' does not match expected pointer element type '" + expected_pointee_type_name + "'"
                    );
                }
            }
            return;
        }

        if (!is_structurally_pointer_like_expression(expression)) {
            diagnostics_.error(
                line,
                std::string(context_description) + " currently requires a structurally pointer-like expression"
            );
        }
    }

    void validate_address_typed_expression(
        syntax::ExpressionSyntax const& expression,
        std::size_t line,
        std::string_view context_description,
        bool allow_constant_arithmetic = false
    ) {
        if (expression.kind == syntax::ExpressionKind::ternary) {
            if (expression.right) {
                auto diagnostic_count_before_right = diagnostics_.entries().size();
                validate_address_typed_expression(
                    *expression.right,
                    line,
                    context_description,
                    allow_constant_arithmetic
                );
                if (diagnostics_.entries().size() != diagnostic_count_before_right) {
                    return;
                }
            }
            if (expression.alternate) {
                validate_address_typed_expression(
                    *expression.alternate,
                    line,
                    context_description,
                    allow_constant_arithmetic
                );
            }
            return;
        }

        if (expression.kind == syntax::ExpressionKind::integer_literal) {
            return;
        }

        if (allow_constant_arithmetic && !constant_address_expression_type_name(expression).empty()) {
            return;
        }

        auto inferred_type_name = infer_expression_type_name(expression);
        if (!inferred_type_name.empty()) {
            if (!is_address_type_name(inferred_type_name)) {
                diagnostics_.error(
                    line,
                    std::string(context_description) + " currently requires a structurally address-like expression"
                );
            }
            return;
        }

        if (!is_structurally_address_like_expression(expression)) {
            diagnostics_.error(
                line,
                std::string(context_description) + " currently requires a structurally address-like expression"
            );
        }
    }

    void validate_unsafe_intrinsic_operands(syntax::ExpressionSyntax const& expression) {
        if (expression.kind != syntax::ExpressionKind::call || !expression.left ||
            expression.left->kind != syntax::ExpressionKind::name ||
            !is_unsafe_intrinsic_name(expression.left->text)) {
            return;
        }

        auto const& intrinsic_name = expression.left->text;
        if (intrinsic_name == "address_of") {
            if (expression.arguments.empty() ||
                !is_addressable_storage_expression(expression.arguments.front())) {
                diagnostics_.error(
                    expression.line,
                    "address_of currently requires an addressable storage operand"
                );
            }
            return;
        }

        if (expression.arguments.empty()) {
            diagnostics_.error(
                expression.line,
                intrinsic_name + " currently requires an address-like first argument"
            );
            return;
        }

        auto first_argument_type_name = infer_expression_type_name(expression.arguments.front());
        if (first_argument_type_name.empty()) {
            if (!is_structurally_address_like_expression(expression.arguments.front()) &&
                !is_structurally_pointer_like_expression(expression.arguments.front())) {
                diagnostics_.error(
                    expression.line,
                    intrinsic_name + " currently requires an address-like first argument"
                );
                return;
            }
        } else if (!is_address_type_name(first_argument_type_name) &&
                   !is_pointer_type_name(first_argument_type_name)) {
            diagnostics_.error(
                expression.line,
                intrinsic_name + " currently requires an address-like first argument"
            );
            return;
        }

        if ((intrinsic_name == "raw_write" || intrinsic_name == "volatile_write") &&
            expression.arguments.size() >= 2) {
            auto pointee_type_name = pointer_pointee_type_name(infer_expression_type_name(expression.arguments.front()));
            auto value_type_name = infer_expression_type_name(expression.arguments[1]);
            if (!pointee_type_name.empty() && !value_type_name.empty() &&
                !are_low_level_write_types_compatible(pointee_type_name, expression.arguments[1])) {
                diagnostics_.error(
                    expression.line,
                    intrinsic_name + " value type '" + value_type_name +
                        "' does not match pointer element type '" + pointee_type_name + "'"
                );
            }
        }

        if (intrinsic_name == "raw_offset" && expression.arguments.size() >= 2) {
            auto offset_type_name = infer_expression_type_name(expression.arguments[1]);
            auto resolved_offset_type_name = resolve_type_alias_target_name(offset_type_name);
            if (!offset_type_name.empty() &&
                (!resolved_offset_type_name.has_value() || !is_integer_type_name(*resolved_offset_type_name))) {
                diagnostics_.error(
                    expression.line,
                    "raw_offset currently requires an integer offset argument"
                );
            }
        }
    }

    auto classify_switch_pattern_kind(syntax::ExpressionSyntax const& pattern) const -> SwitchPatternKind {
        if (pattern.kind == syntax::ExpressionKind::call) {
            if (!pattern.left || pattern.left->kind != syntax::ExpressionKind::name) {
                return SwitchPatternKind::invalid;
            }

            if (choice_variant_arities_.contains(pattern.left->text) || is_builtin_constructor_name(pattern.left->text)) {
                return SwitchPatternKind::constructor;
            }

            return SwitchPatternKind::invalid;
        }

        if (pattern.kind == syntax::ExpressionKind::name) {
            if (choice_variant_arities_.contains(pattern.text) || is_builtin_constructor_name(pattern.text)) {
                return SwitchPatternKind::constructor;
            }

            return SwitchPatternKind::invalid;
        }

        return SwitchPatternKind::value;
    }

    auto switch_case_line(syntax::SwitchCaseSyntax const& switch_case) const -> std::size_t {
        if (switch_case.pattern.line != 0) {
            return switch_case.pattern.line;
        }

        if (!switch_case.statements.empty() && switch_case.statements.front()) {
            return switch_case.statements.front()->line;
        }

        return 0;
    }

    auto simple_payload_constructor_pattern_key(
        syntax::ExpressionSyntax const& pattern,
        std::optional<syntax::TypeSyntax> const& subject_type
    ) const -> std::optional<PayloadConstructorPatternKey> {
        if (!subject_type.has_value() || pattern.kind != syntax::ExpressionKind::call ||
            !pattern.left || pattern.left->kind != syntax::ExpressionKind::name || pattern.arguments.empty()) {
            return std::nullopt;
        }

        auto resolved_subject_type = resolve_choice_pattern_subject_type(pattern.left->text, *subject_type);
        if (!resolved_subject_type.has_value()) {
            return std::nullopt;
        }

        auto arity = find_choice_variant_payload_arity(pattern.left->text, *resolved_subject_type);
        if (!arity.has_value() || *arity != pattern.arguments.size()) {
            return std::nullopt;
        }

        auto const* variant_signature = find_choice_variant_signature(pattern.left->text, *resolved_subject_type);
        if (variant_signature == nullptr) {
            return std::nullopt;
        }

        std::unordered_map<std::string, syntax::TypeSyntax> bindings;
        if (!match_generic_type_pattern(
                variant_signature->choice_type,
                *resolved_subject_type,
                variant_signature->generic_parameters,
                bindings
            )) {
            return std::nullopt;
        }

        PayloadConstructorPatternKey key {
            .constructor_name = pattern.left->text,
        };
        for (std::size_t index = 0; index < pattern.arguments.size(); ++index) {
            auto const& argument = pattern.arguments[index];
            std::optional<syntax::TypeSyntax> payload_type;
            if (index < variant_signature->payloads.size()) {
                payload_type = substitute_generic_type_bindings(variant_signature->payloads[index].type, bindings);
            }

            if (argument.kind == syntax::ExpressionKind::name) {
                if (payload_type.has_value() &&
                    is_zero_payload_constructor_pattern(argument.text, *payload_type)) {
                    key.payloads.push_back(argument.text + "()");
                    continue;
                }

                key.payloads.push_back("*");
                continue;
            }

            auto literal_key = switch_literal_pattern_key(argument);
            if (literal_key.has_value()) {
                key.payloads.push_back(*literal_key);
                continue;
            }

            if (argument.kind == syntax::ExpressionKind::call && index < variant_signature->payloads.size()) {
                auto nested_key = simple_payload_constructor_pattern_key(argument, payload_type);
                if (nested_key.has_value()) {
                    key.payloads.push_back(render_payload_constructor_pattern_key(*nested_key));
                    continue;
                }
            }

            return std::nullopt;
        }

        return key;
    }

    auto fully_covering_choice_constructor_pattern_variant_name(
        syntax::ExpressionSyntax const& pattern,
        std::optional<syntax::TypeSyntax> const& subject_type
    ) const -> std::optional<std::string> {
        if (!subject_type.has_value() || pattern.kind != syntax::ExpressionKind::call ||
            !pattern.left || pattern.left->kind != syntax::ExpressionKind::name || pattern.arguments.empty()) {
            return std::nullopt;
        }

        auto resolved_subject_type = resolve_choice_pattern_subject_type(pattern.left->text, *subject_type);
        if (!resolved_subject_type.has_value()) {
            return std::nullopt;
        }

        auto const* variant_signature = find_choice_variant_signature(pattern.left->text, *resolved_subject_type);
        if (variant_signature == nullptr || variant_signature->payloads.empty() ||
            variant_signature->payloads.size() != pattern.arguments.size()) {
            return std::nullopt;
        }

        std::unordered_map<std::string, syntax::TypeSyntax> bindings;
        if (!match_generic_type_pattern(
                variant_signature->choice_type,
                *resolved_subject_type,
                variant_signature->generic_parameters,
                bindings
            )) {
            return std::nullopt;
        }

        for (std::size_t index = 0; index < pattern.arguments.size(); ++index) {
            auto const& argument = pattern.arguments[index];
            if (argument.kind != syntax::ExpressionKind::name) {
                return std::nullopt;
            }

            auto payload_type = substitute_generic_type_bindings(variant_signature->payloads[index].type, bindings);
            if (is_zero_payload_constructor_pattern(argument.text, payload_type)) {
                return std::nullopt;
            }
        }

        return pattern.left->text;
    }

    auto is_zero_payload_constructor_pattern(
        std::string const& constructor_name,
        syntax::TypeSyntax const& subject_type
    ) const -> bool {
        auto resolved_subject_type = resolve_choice_pattern_subject_type(constructor_name, subject_type);
        if (!resolved_subject_type.has_value()) {
            return false;
        }

        auto arity = find_choice_variant_payload_arity(constructor_name, *resolved_subject_type);
        return arity.has_value() && *arity == 0;
    }

    auto render_payload_constructor_pattern_key(PayloadConstructorPatternKey const& key) const -> std::string {
        std::string rendered = key.constructor_name + "(";
        for (std::size_t index = 0; index < key.payloads.size(); ++index) {
            if (index > 0) {
                rendered += ",";
            }
            rendered += key.payloads[index];
        }
        rendered += ")";
        return rendered;
    }

    auto parse_rendered_payload_constructor_pattern_key(std::string const& text) const
        -> std::optional<PayloadConstructorPatternKey> {
        auto const open = text.find('(');
        if (open == std::string::npos || open == 0 || text.back() != ')') {
            return std::nullopt;
        }

        PayloadConstructorPatternKey key {
            .constructor_name = text.substr(0, open),
        };

        std::size_t payload_start = open + 1;
        std::size_t depth = 0;
        for (std::size_t index = open + 1; index + 1 < text.size(); ++index) {
            if (text[index] == '(') {
                ++depth;
                continue;
            }
            if (text[index] == ')') {
                if (depth == 0) {
                    return std::nullopt;
                }
                --depth;
                continue;
            }
            if (text[index] == ',' && depth == 0) {
                key.payloads.push_back(text.substr(payload_start, index - payload_start));
                payload_start = index + 1;
            }
        }

        if (depth != 0) {
            return std::nullopt;
        }

        key.payloads.push_back(text.substr(payload_start, text.size() - payload_start - 1));
        return key;
    }

    auto payload_pattern_keys_overlap(std::string const& left, std::string const& right) const -> bool {
        if (left == "*" || right == "*" || left == right) {
            return true;
        }

        auto left_constructor = parse_rendered_payload_constructor_pattern_key(left);
        auto right_constructor = parse_rendered_payload_constructor_pattern_key(right);
        if (left_constructor.has_value() && right_constructor.has_value()) {
            return payload_constructor_patterns_overlap(*left_constructor, *right_constructor);
        }

        return false;
    }

    auto payload_constructor_patterns_overlap(
        PayloadConstructorPatternKey const& left,
        PayloadConstructorPatternKey const& right
    ) const -> bool {
        if (left.constructor_name != right.constructor_name || left.payloads.size() != right.payloads.size()) {
            return false;
        }

        for (std::size_t index = 0; index < left.payloads.size(); ++index) {
            if (!payload_pattern_keys_overlap(left.payloads[index], right.payloads[index])) {
                return false;
            }
        }

        return true;
    }

    auto validate_switch_pattern_arity(
        syntax::ExpressionSyntax const& pattern,
        std::optional<syntax::TypeSyntax> const& subject_type
    ) -> bool {
        if (pattern.kind == syntax::ExpressionKind::call) {
            if (!pattern.left || pattern.left->kind != syntax::ExpressionKind::name) {
                return true;
            }

            std::optional<std::size_t> expected_arity;
            if (subject_type.has_value()) {
                auto resolved_subject_type = resolve_choice_pattern_subject_type(pattern.left->text, *subject_type);
                if (resolved_subject_type.has_value()) {
                    expected_arity = find_choice_variant_payload_arity(pattern.left->text, *resolved_subject_type);
                }
            } else {
                auto variant = choice_variant_arities_.find(pattern.left->text);
                if (variant != choice_variant_arities_.end()) {
                    expected_arity = variant->second;
                }
            }

            if (expected_arity.has_value() && *expected_arity != pattern.arguments.size()) {
                diagnostics_.error(
                    pattern.line,
                    "switch constructor pattern '" + pattern.left->text + "' expects " +
                        std::to_string(*expected_arity) + " payload value" +
                        (*expected_arity == 1 ? "" : "s") + " but received " +
                        std::to_string(pattern.arguments.size())
                );
                return false;
            }
            return true;
        }

        if (pattern.kind == syntax::ExpressionKind::name) {
            std::optional<std::size_t> expected_arity;
            if (subject_type.has_value()) {
                auto resolved_subject_type = resolve_choice_pattern_subject_type(pattern.text, *subject_type);
                if (resolved_subject_type.has_value()) {
                    expected_arity = find_choice_variant_payload_arity(pattern.text, *resolved_subject_type);
                }
            } else {
                auto variant = choice_variant_arities_.find(pattern.text);
                if (variant != choice_variant_arities_.end()) {
                    expected_arity = variant->second;
                }
            }

            if (expected_arity.has_value() && *expected_arity != 0) {
                diagnostics_.error(
                    pattern.line,
                    "switch constructor pattern '" + pattern.text + "' expects " +
                        std::to_string(*expected_arity) + " payload value" +
                        (*expected_arity == 1 ? "" : "s") + " but received 0"
                );
                return false;
            }
        }

        return true;
    }

    auto validate_switch_pattern_head(
        syntax::ExpressionSyntax const& pattern,
        std::optional<syntax::TypeSyntax> const& subject_type
    ) -> bool {
        if (pattern.kind == syntax::ExpressionKind::call) {
            if (!pattern.left || pattern.left->kind != syntax::ExpressionKind::name) {
                return true;
            }

            auto resolved_subject_type = subject_type.has_value()
                                             ? resolve_choice_pattern_subject_type(pattern.left->text, *subject_type)
                                             : std::nullopt;
            auto matches_subject_variant = resolved_subject_type.has_value();
            if (!matches_subject_variant && !choice_variant_arities_.contains(pattern.left->text) &&
                !(subject_type.has_value() ? false : is_builtin_constructor_name(pattern.left->text))) {
                diagnostics_.error(
                    pattern.line,
                    "switch constructor pattern '" + pattern.left->text + "' does not match any declared choice variant"
                );
                return false;
            }

            if (!matches_subject_variant && subject_type.has_value() && choice_variant_arities_.contains(pattern.left->text)) {
                diagnostics_.error(
                    pattern.line,
                    "switch constructor pattern '" + pattern.left->text + "' does not belong to switched choice type '" +
                        render_type_name(*subject_type) + "'"
                );
                return false;
            }
            return true;
        }

        if (pattern.kind == syntax::ExpressionKind::name && !pattern.text.empty()) {
            auto resolved_subject_type = subject_type.has_value()
                                             ? resolve_choice_pattern_subject_type(pattern.text, *subject_type)
                                             : std::nullopt;
            auto matches_subject_variant = resolved_subject_type.has_value();
            if (!matches_subject_variant && !choice_variant_arities_.contains(pattern.text) &&
                !(subject_type.has_value() ? false : is_builtin_constructor_name(pattern.text)) &&
                pattern.text != "default") {
                diagnostics_.error(
                    pattern.line,
                    "switch constructor pattern '" + pattern.text + "' does not match any declared choice variant"
                );
                return false;
            }

            if (!matches_subject_variant && subject_type.has_value() && choice_variant_arities_.contains(pattern.text) &&
                pattern.text != "default") {
                diagnostics_.error(
                    pattern.line,
                    "switch constructor pattern '" + pattern.text + "' does not belong to switched choice type '" +
                        render_type_name(*subject_type) + "'"
                );
                return false;
            }
        }

        return true;
    }

    auto analyze_switch_pattern(
        syntax::ExpressionSyntax const& pattern,
        bool in_async_function,
        std::optional<syntax::TypeSyntax> const& subject_type = std::nullopt,
        bool in_constructor_payload = false
    ) -> bool {
        auto should_validate_constructor_head =
            !in_constructor_payload || (pattern.kind == syntax::ExpressionKind::call && subject_type.has_value());
        if (should_validate_constructor_head) {
            if (!validate_switch_pattern_head(pattern, subject_type)) {
                return false;
            }
            if (!validate_switch_pattern_arity(pattern, subject_type)) {
                return false;
            }
        }

        if (pattern.kind == syntax::ExpressionKind::call) {
            if (!pattern.left || pattern.left->kind != syntax::ExpressionKind::name) {
                diagnostics_.error(
                    pattern.line,
                    "switch constructor pattern currently requires a constructor name"
                );
                return false;
            }

            auto valid = true;
            std::optional<ChoiceVariantSignature const*> variant_signature;
            std::unordered_map<std::string, syntax::TypeSyntax> bindings;
            if (subject_type.has_value()) {
                auto resolved_subject_type = resolve_choice_pattern_subject_type(pattern.left->text, *subject_type);
                auto const* matched_signature =
                    resolved_subject_type.has_value()
                        ? find_choice_variant_signature(pattern.left->text, *resolved_subject_type)
                        : nullptr;
                if (matched_signature != nullptr &&
                    match_generic_type_pattern(
                        matched_signature->choice_type,
                        *resolved_subject_type,
                        matched_signature->generic_parameters,
                        bindings
                    )) {
                    variant_signature = matched_signature;
                }
            }

            for (std::size_t index = 0; index < pattern.arguments.size(); ++index) {
                auto const& argument = pattern.arguments[index];
                std::optional<syntax::TypeSyntax> payload_type;
                if (variant_signature.has_value() && index < (*variant_signature)->payloads.size()) {
                    payload_type =
                        substitute_generic_type_bindings((*variant_signature)->payloads[index].type, bindings);
                }

                if (argument.kind == syntax::ExpressionKind::name || switch_literal_pattern_key(argument).has_value() ||
                    argument.kind == syntax::ExpressionKind::call) {
                    valid = analyze_switch_pattern(argument, in_async_function, payload_type, true) && valid;
                    continue;
                }

                diagnostics_.error(
                    argument.line,
                    "switch constructor pattern payload currently requires a binding name, literal, or nested constructor pattern"
                );
                valid = false;
            }
            return valid;
        }

        if (pattern.kind == syntax::ExpressionKind::name) {
            return true;
        }

        if (switch_literal_pattern_key(pattern).has_value()) {
            if (!in_constructor_payload) {
                validate_switch_value_pattern_type(pattern, subject_type);
            }
            return true;
        }

        if (in_constructor_payload) {
            diagnostics_.error(
                pattern.line,
                "switch constructor pattern payload currently requires a binding name, literal, or nested constructor pattern"
            );
            return false;
        }

        analyze_expression(pattern, in_async_function);
        validate_switch_value_pattern_type(pattern, subject_type);
        return true;
    }

    auto declare_switch_pattern_bindings(
        syntax::ExpressionSyntax const& pattern,
        std::optional<syntax::TypeSyntax> const& pattern_type,
        bool bind_name,
        std::unordered_set<std::string>& bound_names
    ) -> bool {
        if (pattern.kind == syntax::ExpressionKind::call) {
            if (!pattern.left || pattern.left->kind != syntax::ExpressionKind::name || !pattern_type.has_value()) {
                auto valid = true;
                for (auto const& argument : pattern.arguments) {
                    valid = declare_switch_pattern_bindings(argument, std::nullopt, true, bound_names) && valid;
                }
                return valid;
            }

            auto resolved_pattern_type = resolve_choice_pattern_subject_type(pattern.left->text, *pattern_type);
            auto const* variant_signature = resolved_pattern_type.has_value()
                                                ? find_choice_variant_signature(pattern.left->text, *resolved_pattern_type)
                                                : nullptr;
            if (variant_signature == nullptr) {
                auto valid = true;
                for (auto const& argument : pattern.arguments) {
                    valid = declare_switch_pattern_bindings(argument, std::nullopt, true, bound_names) && valid;
                }
                return valid;
            }

            std::unordered_map<std::string, syntax::TypeSyntax> bindings;
            if (!match_generic_type_pattern(
                    variant_signature->choice_type,
                    *resolved_pattern_type,
                    variant_signature->generic_parameters,
                    bindings
                )) {
                auto valid = true;
                for (auto const& argument : pattern.arguments) {
                    valid = declare_switch_pattern_bindings(argument, std::nullopt, true, bound_names) && valid;
                }
                return valid;
            }

            auto valid = true;
            for (std::size_t index = 0; index < pattern.arguments.size(); ++index) {
                std::optional<syntax::TypeSyntax> payload_type;
                if (index < variant_signature->payloads.size()) {
                    payload_type = substitute_generic_type_bindings(variant_signature->payloads[index].type, bindings);
                }
                valid =
                    declare_switch_pattern_bindings(pattern.arguments[index], payload_type, true, bound_names) && valid;
            }
            return valid;
        }

        if (bind_name && pattern.kind == syntax::ExpressionKind::name && !pattern.text.empty()) {
            if (pattern_type.has_value() && is_zero_payload_constructor_pattern(pattern.text, *pattern_type)) {
                return true;
            }

            if (!bound_names.insert(pattern.text).second) {
                diagnostics_.error(
                    pattern.line,
                    "switch constructor pattern cannot bind '" + pattern.text + "' more than once"
                );
                return false;
            }

            declare_binding(
                pattern.text,
                pattern_type.has_value() ? render_type_name(*pattern_type) : std::string {},
                false
            );
        }
        return true;
    }

    auto is_value_return_statement(syntax::StatementSyntax const& statement) const -> bool {
        return statement.kind == syntax::StatementKind::return_statement &&
               (!statement.expression.text.empty() || statement.expression.left || statement.expression.right ||
                statement.expression.alternate || !statement.expression.arguments.empty() ||
                !statement.expression.nested_statements.empty());
    }

    auto is_empty_expression(syntax::ExpressionSyntax const& expression) const -> bool {
        return expression.line == 0 && expression.text.empty() && !expression.left && !expression.right &&
               !expression.alternate && expression.arguments.empty() && expression.nested_statements.empty();
    }

    auto expression_requires_value_boundary(syntax::ExpressionSyntax const& expression) const -> bool {
        return expression.kind == syntax::ExpressionKind::task || expression.kind == syntax::ExpressionKind::thread;
    }

    auto classify_concurrency_expression(syntax::ExpressionSyntax const& expression) const -> ConcurrencyExpressionKind {
        return expression.kind == syntax::ExpressionKind::thread ? ConcurrencyExpressionKind::thread
                                                                 : ConcurrencyExpressionKind::task;
    }

    auto is_structurally_awaitable_expression(syntax::ExpressionSyntax const& expression) const -> bool {
        auto origin = infer_expression_value_origin(expression);
        return origin == ValueOriginKind::task || origin == ValueOriginKind::async_call;
    }

    static auto is_async_boundary_value_origin(ValueOriginKind origin) -> bool {
        return origin == ValueOriginKind::task || origin == ValueOriginKind::thread ||
               origin == ValueOriginKind::async_call;
    }

    auto validate_await_operand(syntax::ExpressionSyntax const& operand, std::size_t line) -> void {
        auto origin = infer_expression_value_origin(operand);
        if (origin == ValueOriginKind::task || origin == ValueOriginKind::async_call) {
            return;
        }

        if (origin == ValueOriginKind::thread) {
            diagnostics_.error(line, "await cannot be used with thread values; use .join() instead");
            return;
        }

        diagnostics_.error(line, "await expression currently requires a task value or declared async call result");
    }

    auto is_declared_async_call(syntax::ExpressionSyntax const& expression) const -> bool {
        if (expression.kind != syntax::ExpressionKind::call || !expression.left) {
            return false;
        }

        if (expression.left->kind == syntax::ExpressionKind::name) {
            return has_async_callable_name(expression.left->text);
        }

        if (expression.left->kind == syntax::ExpressionKind::member_access ||
            expression.left->kind == syntax::ExpressionKind::null_safe_member_access) {
            auto receiver_type = infer_receiver_type_name_for_member_call(*expression.left);
            if (receiver_type.empty()) {
                return false;
            }

            return has_async_method_signature(receiver_type, expression.left->text);
        }

        return false;
    }

    auto is_structurally_thread_expression(syntax::ExpressionSyntax const& expression) const -> bool {
        return infer_expression_value_origin(expression) == ValueOriginKind::thread;
    }

    auto validate_join_receiver(syntax::ExpressionSyntax const& receiver_expression, std::size_t line) -> void {
        auto origin = infer_expression_value_origin(receiver_expression);
        if (origin == ValueOriginKind::thread) {
            return;
        }

        if (origin == ValueOriginKind::task) {
            diagnostics_.error(line, "join() cannot be used with task values; use await instead");
            return;
        }

        if (origin == ValueOriginKind::async_call) {
            diagnostics_.error(line, "join() cannot be used with declared async call results; use await instead");
            return;
        }

        diagnostics_.error(line, "join() currently requires a thread value receiver");
    }

    auto validate_return_expression(syntax::ExpressionSyntax const& expression, std::size_t line) -> void {
        auto origin = infer_expression_value_origin(expression);
        if (!is_async_boundary_value_origin(origin)) {
            return;
        }

        if (origin == ValueOriginKind::thread) {
            diagnostics_.error(line, "return cannot forward thread values; use .join() instead");
            return;
        }

        diagnostics_.error(line, "return cannot forward task or async-call values; use await instead");
    }

    auto infer_statement_value_type_name(syntax::StatementSyntax const& statement) const -> std::string {
        if (statement.kind != syntax::StatementKind::expression_statement &&
            statement.kind != syntax::StatementKind::return_statement) {
            return {};
        }

        auto const& expression = statement.expression;
        if (expression.kind == syntax::ExpressionKind::unary && expression.text == "await" && expression.left &&
            is_async_boundary_value_origin(infer_expression_value_origin(*expression.left))) {
            return infer_expression_type_name(*expression.left);
        }
        if (expression.kind == syntax::ExpressionKind::call && expression.left &&
            expression.left->kind == syntax::ExpressionKind::member_access && expression.left->text == "join" &&
            expression.left->left &&
            infer_expression_value_origin(*expression.left->left) == ValueOriginKind::thread) {
            return infer_expression_type_name(*expression.left->left);
        }

        return infer_expression_type_name(expression);
    }

    void collect_concurrency_marker_implementations() {
        transferable_impl_types_.clear();
        shareable_impl_types_.clear();
        for (auto const& implementation : module_.implementations) {
            auto rendered_type = render_type_name(implementation.receiver_type);
            if (implementation.interface_type.name == "Transferable") {
                transferable_impl_types_.push_back(rendered_type);
            }
            if (implementation.interface_type.name == "Shareable") {
                shareable_impl_types_.push_back(rendered_type);
            }
        }
    }

    void collect_choice_variant_metadata() {
        choice_variant_arities_.clear();
        choice_variant_signatures_.clear();
        auto collect_choice = [&](syntax::ChoiceSyntax const& choice) {
            syntax::TypeSyntax choice_type;
            choice_type.name = choice.name;
            for (auto const& generic_parameter : choice.generic_parameters) {
                syntax::TypeSyntax generic_argument;
                generic_argument.name = generic_parameter;
                choice_type.generic_arguments.push_back(generic_argument);
            }

            for (auto const& variant : choice.variants) {
                choice_variant_arities_[variant.name] = variant.payloads.size();
                choice_variant_signatures_.push_back(ChoiceVariantSignature {
                    .choice_type = choice_type,
                    .generic_parameters = choice.generic_parameters,
                    .variant_name = variant.name,
                    .payloads = variant.payloads,
                });
            }
        };
        for (auto const& choice : module_.choices) {
            collect_choice(choice);
        }
        for (auto const& choice : options_.imported_choice_declarations) {
            collect_choice(choice);
        }
        auto has_declared_maybe = std::ranges::any_of(
            module_.choices,
            [](syntax::ChoiceSyntax const& choice) { return choice.name == "Maybe"; }
        ) || std::ranges::any_of(
            options_.imported_choice_declarations,
            [](syntax::ChoiceSyntax const& choice) { return choice.name == "Maybe"; }
        );
        if (!has_declared_maybe) {
            auto maybe_type = syntax::TypeSyntax {
                .name = "Maybe",
                .generic_arguments = {syntax::TypeSyntax {.name = "T"}},
            };
            choice_variant_arities_["Some"] = 1;
            choice_variant_arities_["Empty"] = 0;
            choice_variant_signatures_.push_back(ChoiceVariantSignature {
                .choice_type = maybe_type,
                .generic_parameters = {"T"},
                .variant_name = "Some",
                .payloads = {syntax::NamedTypeSyntax {
                    .name = "value",
                    .type = syntax::TypeSyntax {.name = "T"},
                }},
            });
            choice_variant_signatures_.push_back(ChoiceVariantSignature {
                .choice_type = std::move(maybe_type),
                .generic_parameters = {"T"},
                .variant_name = "Empty",
            });
        }
    }

    auto summarize_parameters(std::vector<syntax::ParameterSyntax> const& parameters) const
        -> std::vector<SemanticParameterSummary> {
        auto summaries = std::vector<SemanticParameterSummary> {};
        summaries.reserve(parameters.size());
        for (auto const& parameter : parameters) {
            summaries.push_back(SemanticParameterSummary {
                .line = parameter.line,
                .name = parameter.name,
                .type_name = render_type_name(parameter.type),
            });
        }
        return summaries;
    }

    auto summarize_payloads(std::vector<syntax::NamedTypeSyntax> const& payloads) const
        -> std::vector<SemanticParameterSummary> {
        auto summaries = std::vector<SemanticParameterSummary> {};
        summaries.reserve(payloads.size());
        for (auto const& payload : payloads) {
            summaries.push_back(SemanticParameterSummary {
                .line = payload.line,
                .name = payload.name,
                .type_name = render_type_name(payload.type),
            });
        }
        return summaries;
    }

    void add_function_summary(
        syntax::FunctionSyntax const& function,
        SemanticFunctionKind kind,
        std::string owner_type_name = {},
        bool foreign = false
    ) {
        semantic_module_.functions.push_back(SemanticFunctionSummary {
            .line = function.line,
            .name = function.name,
            .owner_type_name = std::move(owner_type_name),
            .generic_parameters = function.generic_parameters,
            .parameters = summarize_parameters(function.parameters),
            .return_type_name = render_type_name(function.return_type),
            .kind = kind,
            .foreign = foreign,
            .async_function = function.is_async,
            .unsafe_function = function.is_unsafe,
        });
    }

    void collect_semantic_module_summary() {
        semantic_module_ = SemanticModuleSummary {};

        for (auto const& function : options_.imported_function_declarations) {
            semantic_module_.functions.push_back(SemanticFunctionSummary {
                .line = 0,
                .name = function.local_name,
                .source_package_name = function.package_name,
                .source_declaration_name = function.declaration_name,
                .owner_type_name = {},
                .generic_parameters = function.declaration.generic_parameters,
                .parameters = summarize_parameters(function.declaration.parameters),
                .return_type_name = render_type_name(function.declaration.return_type),
                .kind = SemanticFunctionKind::imported_source_function,
                .foreign = false,
                .async_function = function.declaration.is_async,
                .unsafe_function = function.declaration.is_unsafe,
            });
        }

        for (auto const& foreign_import : module_.foreign_imports) {
            for (auto const& function : foreign_import.functions) {
                semantic_module_.functions.push_back(SemanticFunctionSummary {
                    .line = function.line,
                    .name = function.name,
                    .owner_type_name = {},
                    .generic_parameters = {},
                    .parameters = summarize_parameters(function.parameters),
                    .return_type_name = render_type_name(function.return_type),
                    .kind = SemanticFunctionKind::foreign_import_function,
                    .foreign = true,
                    .async_function = false,
                    .unsafe_function = false,
                });
            }
        }

        for (auto const& foreign_export : module_.foreign_exports) {
            add_function_summary(
                foreign_export.function,
                SemanticFunctionKind::foreign_export_function,
                {},
                true
            );
        }

        for (auto const& function : module_.functions) {
            add_function_summary(function, SemanticFunctionKind::source_function);
        }

        for (auto const& implementation : module_.implementations) {
            auto receiver_type_name = render_type_name(implementation.receiver_type);
            for (auto const& method : implementation.methods) {
                add_function_summary(
                    method,
                    SemanticFunctionKind::implementation_method,
                    receiver_type_name
                );
            }
        }

        for (auto const& extension : module_.extensions) {
            auto receiver_type_name = render_type_name(extension.receiver_type);
            for (auto const& method : extension.methods) {
                add_function_summary(
                    method,
                    SemanticFunctionKind::extension_method,
                    receiver_type_name
                );
            }
        }

        for (auto const& record : module_.records) {
            syntax::TypeSyntax record_type {.name = record.name};
            for (auto const& generic_parameter : record.generic_parameters) {
                record_type.generic_arguments.push_back(syntax::TypeSyntax {.name = generic_parameter});
            }

            auto record_type_name = render_type_name(record_type);
            for (auto const& field : record.fields) {
                semantic_module_.record_fields.push_back(SemanticRecordFieldSummary {
                    .line = field.line,
                    .record_type_name = record_type_name,
                    .field_name = field.name,
                    .field_type_name = render_type_name(field.type),
                });
            }
        }

        for (auto const& choice : module_.choices) {
            syntax::TypeSyntax choice_type {.name = choice.name};
            for (auto const& generic_parameter : choice.generic_parameters) {
                choice_type.generic_arguments.push_back(syntax::TypeSyntax {.name = generic_parameter});
            }

            auto choice_type_name = render_type_name(choice_type);
            for (auto const& variant : choice.variants) {
                semantic_module_.choice_variants.push_back(SemanticChoiceVariantSummary {
                    .line = variant.line,
                    .choice_type_name = choice_type_name,
                    .variant_name = variant.name,
                    .payloads = summarize_payloads(variant.payloads),
                });
            }
        }
    }

    void validate_duplicate_import_bindings() {
        std::unordered_set<std::string> seen_import_bindings;

        for (auto const& import : module_.imports) {
            auto binding_name = import.alias.empty() ? import.name : import.alias;
            if (!seen_import_bindings.insert(binding_name).second) {
                diagnostics_.error(import.line, "import binding '" + binding_name + "' is duplicated");
            }
        }
    }

    void validate_duplicate_type_declarations() {
        std::unordered_set<std::string> seen_type_names;

        auto validate_type_name = [&](std::string const& name, std::size_t line) {
            if (!seen_type_names.insert(name).second) {
                diagnostics_.error(line, "type declaration '" + name + "' is duplicated");
            }
        };

        for (auto const& type_alias : module_.type_aliases) {
            validate_type_name(type_alias.name, type_alias.line);
        }

        for (auto const& record : module_.records) {
            validate_type_name(record.name, record.line);
        }

        for (auto const& choice : module_.choices) {
            validate_type_name(choice.name, choice.line);
        }

        for (auto const& interface : module_.interfaces) {
            validate_type_name(interface.name, interface.line);
        }
    }

    void validate_duplicate_type_members() {
        for (auto const& record : module_.records) {
            std::unordered_set<std::string> seen_field_names;

            for (auto const& field : record.fields) {
                auto key = record.name + "." + field.name;
                if (!seen_field_names.insert(key).second) {
                    diagnostics_.error(field.line, "record field '" + key + "' is duplicated");
                }
            }
        }

        for (auto const& choice : module_.choices) {
            std::unordered_set<std::string> seen_variant_names;

            for (auto const& variant : choice.variants) {
                auto key = choice.name + "." + variant.name;
                if (!seen_variant_names.insert(key).second) {
                    diagnostics_.error(variant.line, "choice variant '" + key + "' is duplicated");
                }

                std::unordered_set<std::string> seen_payload_names;
                for (auto const& payload : variant.payloads) {
                    auto payload_key = key + "." + payload.name;
                    if (!seen_payload_names.insert(payload_key).second) {
                        diagnostics_.error(
                            payload.line,
                            "choice payload '" + payload_key + "' is duplicated"
                        );
                    }
                }
            }
        }
    }

    void validate_duplicate_top_level_functions() {
        std::unordered_set<std::string> seen_function_names;

        for (auto const& function : module_.functions) {
            if (!seen_function_names.insert(function.name).second) {
                diagnostics_.error(
                    function.line,
                    "top-level function '" + function.name + "' is duplicated"
                );
            }
        }
    }

    void validate_top_level_name_collisions() {
        struct TopLevelNameEntry {
            std::string name;
            std::string category;
            std::size_t line = 0;
        };

        std::vector<TopLevelNameEntry> entries;
        std::unordered_map<std::string, TopLevelNameBinding> seen_names;
        std::unordered_set<std::string> reported_names;

        auto add_name = [&](std::string const& name, std::string category, std::size_t line) {
            entries.push_back(TopLevelNameEntry {
                .name = name,
                .category = std::move(category),
                .line = line,
            });
        };

        for (auto const& import : module_.imports) {
            add_name(
                import.alias.empty() ? import.name : import.alias,
                "import binding",
                import.line
            );
        }

        for (auto const& type_alias : module_.type_aliases) {
            add_name(type_alias.name, "type declaration", type_alias.line);
        }

        for (auto const& record : module_.records) {
            add_name(record.name, "type declaration", record.line);
        }

        for (auto const& choice : module_.choices) {
            add_name(choice.name, "type declaration", choice.line);
        }

        for (auto const& interface : module_.interfaces) {
            add_name(interface.name, "type declaration", interface.line);
        }

        for (auto const& constant : module_.constants) {
            add_name(constant.name, "constant", constant.line);
        }

        for (auto const& function : module_.functions) {
            add_name(function.name, "function", function.line);
        }

        for (auto const& foreign_import : module_.foreign_imports) {
            for (auto const& function : foreign_import.functions) {
                add_name(function.name, "function", function.line);
            }
        }

        std::sort(entries.begin(), entries.end(), [](TopLevelNameEntry const& left, TopLevelNameEntry const& right) {
            return left.line < right.line;
        });

        for (auto const& entry : entries) {
            auto const [existing, inserted] =
                seen_names.emplace(entry.name, TopLevelNameBinding { .category = entry.category });
            if (inserted || existing->second.category == entry.category || !reported_names.insert(entry.name).second) {
                continue;
            }

            diagnostics_.error(
                entry.line,
                "top-level name '" + entry.name + "' is already used by " + existing->second.category
            );
        }
    }

    void validate_duplicate_foreign_import_functions() {
        std::unordered_set<std::string> seen_function_names;

        for (auto const& function : module_.functions) {
            seen_function_names.insert(function.name);
        }

        for (auto const& foreign_import : module_.foreign_imports) {
            for (auto const& function : foreign_import.functions) {
                if (!seen_function_names.insert(function.name).second) {
                    diagnostics_.error(
                        function.line,
                        "foreign import function '" + function.name + "' is duplicated"
                    );
                }
            }
        }
    }

    void validate_reserved_compiler_prelude_symbols() {
        auto validate_source_function_symbol = [&](syntax::FunctionSyntax const& function, std::string const& label) {
            if (is_compiler_prelude_symbol_name(function.name)) {
                diagnostics_.error(
                    function.line,
                    label + " '" + function.name + "' is reserved for compiler prelude declarations"
                );
            }
        };

        for (auto const& function : module_.functions) {
            validate_source_function_symbol(function, "function symbol");
        }

        for (auto const& foreign_import : module_.foreign_imports) {
            for (auto const& function : foreign_import.functions) {
                auto symbol_name = function.external_name.empty()
                    ? std::string_view {function.name}
                    : unquoted_text(function.external_name);
                if (is_compiler_prelude_symbol_name(symbol_name)) {
                    diagnostics_.error(
                        function.line,
                        "foreign import symbol '" + std::string(symbol_name) +
                            "' is reserved for compiler prelude declarations"
                    );
                }
            }
        }

        for (auto const& foreign_export : module_.foreign_exports) {
            validate_source_function_symbol(foreign_export.function, "foreign export function symbol");
            if (foreign_export.external_name.empty()) {
                continue;
            }

            auto symbol_name = unquoted_text(foreign_export.external_name);
            if (is_compiler_prelude_symbol_name(symbol_name)) {
                diagnostics_.error(
                    foreign_export.function.line,
                    "foreign export symbol '" + std::string(symbol_name) +
                        "' is reserved for compiler prelude declarations"
                );
            }
        }
    }

    void validate_duplicate_interface_methods() {
        for (auto const& interface : module_.interfaces) {
            std::unordered_set<std::string> seen_method_names;

            for (auto const& method : interface.methods) {
                auto key = interface.name + "." + method.name;
                if (!seen_method_names.insert(key).second) {
                    diagnostics_.error(
                        method.line,
                        "interface method '" + key + "' is duplicated"
                    );
                }
            }
        }
    }

    void validate_duplicate_implementation_methods() {
        std::unordered_set<std::string> seen_method_names;

        for (auto const& implementation : module_.implementations) {
            auto interface_type_name = render_type_name(implementation.interface_type);
            auto receiver_type_name = render_type_name(implementation.receiver_type);
            for (auto const& method : implementation.methods) {
                auto key = interface_type_name + " for " + receiver_type_name + "." + method.name;
                if (!seen_method_names.insert(key).second) {
                    diagnostics_.error(
                        method.line,
                        "implementation method '" + key + "' is duplicated"
                    );
                }
            }
        }
    }

    auto normalized_where_constraints(
        std::vector<syntax::WhereConstraintSyntax> const& constraints,
        std::unordered_map<std::string, syntax::TypeSyntax> const& bindings
    ) const -> std::vector<std::pair<std::string, std::vector<std::string>>> {
        std::vector<std::pair<std::string, std::vector<std::string>>> normalized;
        for (auto const& constraint : constraints) {
            auto parameter = substitute_generic_type_bindings(
                syntax::TypeSyntax {.name = constraint.parameter_name},
                bindings
            );
            std::vector<std::string> requirements;
            for (auto const& requirement : constraint.requirements) {
                requirements.push_back(render_type_name(substitute_generic_type_bindings(requirement, bindings)));
            }
            std::sort(requirements.begin(), requirements.end());
            normalized.emplace_back(render_type_name(parameter), std::move(requirements));
        }
        std::sort(normalized.begin(), normalized.end());
        return normalized;
    }

    auto implementation_method_matches_interface_method(
        syntax::InterfaceMethodSyntax const& interface_method,
        syntax::FunctionSyntax const& implementation_method,
        std::unordered_map<std::string, syntax::TypeSyntax> interface_bindings
    ) const -> bool {
        if (interface_method.generic_parameters.size() != implementation_method.generic_parameters.size() ||
            interface_method.parameters.size() != implementation_method.parameters.size()) {
            return false;
        }

        for (std::size_t index = 0; index < interface_method.generic_parameters.size(); ++index) {
            interface_bindings.insert_or_assign(
                interface_method.generic_parameters[index],
                syntax::TypeSyntax {.name = implementation_method.generic_parameters[index]}
            );
        }

        for (std::size_t index = 0; index < interface_method.parameters.size(); ++index) {
            auto const& interface_parameter = interface_method.parameters[index];
            auto const& implementation_parameter = implementation_method.parameters[index];
            if ((interface_parameter.name == "this") != (implementation_parameter.name == "this")) {
                return false;
            }

            auto expected_type = substitute_generic_type_bindings(interface_parameter.type, interface_bindings);
            if (!are_type_syntaxes_compatible(implementation_parameter.type, expected_type)) {
                return false;
            }
        }

        auto expected_return_type =
            substitute_generic_type_bindings(interface_method.return_type, interface_bindings);
        if (!are_type_syntaxes_compatible(implementation_method.return_type, expected_return_type)) {
            return false;
        }

        return normalized_where_constraints(interface_method.where_constraints, interface_bindings) ==
            normalized_where_constraints(implementation_method.where_constraints, {});
    }

    auto implementation_method_contract_has_duplicates(
        syntax::FunctionSyntax const& method
    ) const -> bool {
        std::unordered_set<std::string> names;
        for (auto const& parameter : method.parameters) {
            if (!names.insert(parameter.name).second) {
                return true;
            }
        }

        names.clear();
        for (auto const& generic_parameter : method.generic_parameters) {
            if (!names.insert(generic_parameter).second) {
                return true;
            }
        }

        names.clear();
        for (auto const& constraint : method.where_constraints) {
            if (!names.insert(constraint.parameter_name).second) {
                return true;
            }

            std::unordered_set<std::string> requirements;
            for (auto const& requirement : constraint.requirements) {
                if (!requirements.insert(render_type_name(requirement)).second) {
                    return true;
                }
            }
        }

        return false;
    }

    void validate_interface_implementations() {
        for (auto const& implementation : module_.implementations) {
            auto interface_name = implementation.interface_type.name;
            auto implementation_name =
                render_type_name(implementation.interface_type) + " for " +
                render_type_name(implementation.receiver_type);
            auto receiver_generic_scope = std::unordered_set<std::string> {};
            collect_receiver_generic_placeholder_names(implementation.receiver_type, receiver_generic_scope);
            auto head_types_valid = validate_declared_type_reference(
                implementation.receiver_type,
                receiver_generic_scope,
                false,
                implementation.line,
                "implementation '" + implementation_name + "' receiver"
            );
            for (auto const& argument : implementation.interface_type.generic_arguments) {
                auto argument_valid = validate_declared_type_reference(
                    argument,
                    receiver_generic_scope,
                    false,
                    implementation.line,
                    "implementation '" + implementation_name + "' interface argument"
                );
                head_types_valid = argument_valid && head_types_valid;
            }
            if (!head_types_valid) {
                continue;
            }

            if (interface_name == "Transferable" || interface_name == "Shareable") {
                continue;
            }

            auto interface_declaration = std::find_if(
                module_.interfaces.begin(),
                module_.interfaces.end(),
                [&](syntax::InterfaceSyntax const& candidate) {
                    return candidate.name == interface_name;
                }
            );
            if (interface_declaration == module_.interfaces.end()) {
                diagnostics_.error(
                    implementation.line,
                    "implementation '" + implementation_name + "' refers to unknown interface '" +
                        interface_name + "'"
                );
                continue;
            }

            if (interface_declaration->generic_parameters.size() !=
                implementation.interface_type.generic_arguments.size()) {
                diagnostics_.error(
                    implementation.line,
                    "implementation '" + implementation_name + "' supplies " +
                        std::to_string(implementation.interface_type.generic_arguments.size()) +
                        " interface type argument" +
                        (implementation.interface_type.generic_arguments.size() == 1 ? "" : "s") +
                        "; interface '" + interface_name + "' requires " +
                        std::to_string(interface_declaration->generic_parameters.size())
                );
                continue;
            }

            std::unordered_map<std::string, syntax::TypeSyntax> interface_bindings;
            for (std::size_t index = 0; index < interface_declaration->generic_parameters.size(); ++index) {
                interface_bindings.emplace(
                    interface_declaration->generic_parameters[index],
                    implementation.interface_type.generic_arguments[index]
                );
            }

            for (auto const& interface_method : interface_declaration->methods) {
                auto implementation_method = std::find_if(
                    implementation.methods.begin(),
                    implementation.methods.end(),
                    [&](syntax::FunctionSyntax const& candidate) {
                        return candidate.name == interface_method.name;
                    }
                );
                if (implementation_method == implementation.methods.end()) {
                    diagnostics_.error(
                        implementation.line,
                        "implementation '" + implementation_name + "' is missing interface method '" +
                            interface_method.name + "'"
                    );
                    continue;
                }

                if (implementation_method_contract_has_duplicates(*implementation_method)) {
                    continue;
                }

                if (!implementation_method_matches_interface_method(
                        interface_method,
                        *implementation_method,
                        interface_bindings
                    )) {
                    diagnostics_.error(
                        implementation_method->line,
                        "implementation method '" + implementation_name + "." +
                            implementation_method->name + "' does not match the interface signature"
                    );
                }
            }

            for (auto const& implementation_method : implementation.methods) {
                auto declared_method = std::find_if(
                    interface_declaration->methods.begin(),
                    interface_declaration->methods.end(),
                    [&](syntax::InterfaceMethodSyntax const& candidate) {
                        return candidate.name == implementation_method.name;
                    }
                );
                if (declared_method == interface_declaration->methods.end()) {
                    diagnostics_.error(
                        implementation_method.line,
                        "implementation method '" + implementation_name + "." +
                            implementation_method.name + "' is not declared by interface '" +
                            interface_name + "'"
                    );
                }
            }
        }
    }

    void validate_duplicate_extension_methods() {
        std::unordered_set<std::string> seen_method_names;

        for (auto const& extension : module_.extensions) {
            auto receiver_type_name = render_type_name(extension.receiver_type);
            for (auto const& method : extension.methods) {
                auto key = receiver_type_name + "." + method.name;
                if (!seen_method_names.insert(key).second) {
                    diagnostics_.error(
                        method.line,
                        "extension method '" + key + "' is duplicated"
                    );
                }
            }
        }
    }

    void validate_duplicate_callable_parameters() {
        for (auto const& function : module_.functions) {
            validate_duplicate_function_parameters(function, "function '" + function.name + "'");
        }

        for (auto const& interface : module_.interfaces) {
            for (auto const& method : interface.methods) {
                validate_duplicate_parameters(
                    method.parameters,
                    "interface method '" + interface.name + "." + method.name + "'"
                );
            }
        }

        for (auto const& implementation : module_.implementations) {
            auto interface_type_name = render_type_name(implementation.interface_type);
            auto receiver_type_name = render_type_name(implementation.receiver_type);
            for (auto const& method : implementation.methods) {
                validate_duplicate_function_parameters(
                    method,
                    "implementation method '" + interface_type_name + " for " +
                        receiver_type_name + "." + method.name + "'"
                );
            }
        }

        for (auto const& extension : module_.extensions) {
            auto receiver_type_name = render_type_name(extension.receiver_type);
            for (auto const& method : extension.methods) {
                validate_duplicate_function_parameters(
                    method,
                    "extension method '" + receiver_type_name + "." + method.name + "'"
                );
            }
        }

        for (auto const& foreign_export : module_.foreign_exports) {
            validate_duplicate_function_parameters(
                foreign_export.function,
                "foreign export function '" + foreign_export.function.name + "'"
            );
        }
    }

    void validate_duplicate_function_parameters(
        syntax::FunctionSyntax const& function,
        std::string const& callable_name
    ) {
        validate_duplicate_parameters(function.parameters, callable_name);
    }

    void validate_duplicate_parameters(
        std::vector<syntax::ParameterSyntax> const& parameters,
        std::string const& callable_name
    ) {
        std::unordered_set<std::string> seen_parameter_names;

        for (auto const& parameter : parameters) {
            if (!seen_parameter_names.insert(parameter.name).second) {
                diagnostics_.error(
                    parameter.line,
                    callable_name + " parameter '" + parameter.name + "' is duplicated"
                );
            }
        }
    }

    void validate_duplicate_generic_parameters_and_constraints() {
        for (auto const& record : module_.records) {
            validate_duplicate_generic_parameters(
                record.generic_parameters,
                record.generic_parameter_lines,
                "record '" + record.name + "'"
            );
        }

        for (auto const& choice : module_.choices) {
            validate_duplicate_generic_parameters(
                choice.generic_parameters,
                choice.generic_parameter_lines,
                "choice '" + choice.name + "'"
            );
        }

        for (auto const& interface : module_.interfaces) {
            validate_duplicate_generic_parameters(
                interface.generic_parameters,
                interface.generic_parameter_lines,
                "interface '" + interface.name + "'"
            );

            auto enclosing_generic_parameters = std::unordered_set<std::string> {
                interface.generic_parameters.begin(),
                interface.generic_parameters.end(),
            };
            for (auto const& method : interface.methods) {
                auto method_name = "interface method '" + interface.name + "." + method.name + "'";
                validate_duplicate_generic_parameters(
                    method.generic_parameters,
                    method.generic_parameter_lines,
                    method_name
                );
                validate_shadowing_generic_parameters(
                    method.generic_parameters,
                    method.generic_parameter_lines,
                    enclosing_generic_parameters,
                    method_name,
                    "interface"
                );
                validate_duplicate_where_constraints(method.where_constraints, method_name);
            }
        }

        for (auto const& function : module_.functions) {
            validate_duplicate_function_generics_and_constraints(function, "function '" + function.name + "'");
        }

        for (auto const& implementation : module_.implementations) {
            auto interface_type_name = render_type_name(implementation.interface_type);
            auto receiver_type_name = render_type_name(implementation.receiver_type);
            auto receiver_generic_parameters = std::unordered_set<std::string> {};
            collect_receiver_generic_placeholder_names(implementation.receiver_type, receiver_generic_parameters);
            for (auto const& method : implementation.methods) {
                auto method_name = "implementation method '" + interface_type_name + " for " +
                    receiver_type_name + "." + method.name + "'";
                validate_duplicate_function_generics_and_constraints(method, method_name);
                validate_shadowing_generic_parameters(
                    method.generic_parameters,
                    method.generic_parameter_lines,
                    receiver_generic_parameters,
                    method_name,
                    "receiver"
                );
            }
        }

        for (auto const& extension : module_.extensions) {
            auto receiver_type_name = render_type_name(extension.receiver_type);
            auto receiver_generic_parameters = std::unordered_set<std::string> {};
            collect_receiver_generic_placeholder_names(extension.receiver_type, receiver_generic_parameters);
            for (auto const& method : extension.methods) {
                auto method_name = "extension method '" + receiver_type_name + "." + method.name + "'";
                validate_duplicate_function_generics_and_constraints(method, method_name);
                validate_shadowing_generic_parameters(
                    method.generic_parameters,
                    method.generic_parameter_lines,
                    receiver_generic_parameters,
                    method_name,
                    "receiver"
                );
            }
        }

        for (auto const& foreign_export : module_.foreign_exports) {
            validate_duplicate_function_generics_and_constraints(
                foreign_export.function,
                "foreign export function '" + foreign_export.function.name + "'"
            );
        }
    }

    void validate_duplicate_function_generics_and_constraints(
        syntax::FunctionSyntax const& function,
        std::string const& callable_name
    ) {
        validate_duplicate_generic_parameters(
            function.generic_parameters,
            function.generic_parameter_lines,
            callable_name
        );
        validate_duplicate_where_constraints(function.where_constraints, callable_name);
    }

    void validate_duplicate_generic_parameters(
        std::vector<std::string> const& generic_parameters,
        std::vector<std::size_t> const& generic_parameter_lines,
        std::string const& declaration_name
    ) {
        std::unordered_set<std::string> seen_generic_parameters;

        for (auto index = std::size_t {0}; index < generic_parameters.size(); ++index) {
            auto const& generic_parameter = generic_parameters[index];
            if (!seen_generic_parameters.insert(generic_parameter).second) {
                auto line = index < generic_parameter_lines.size() ? generic_parameter_lines[index] : std::size_t {0};
                diagnostics_.error(
                    line,
                    declaration_name + " generic parameter '" + generic_parameter + "' is duplicated"
                );
            }
        }
    }

    void validate_shadowing_generic_parameters(
        std::vector<std::string> const& generic_parameters,
        std::vector<std::size_t> const& generic_parameter_lines,
        std::unordered_set<std::string> const& enclosing_generic_parameters,
        std::string const& declaration_name,
        std::string_view enclosing_scope_name
    ) {
        for (auto index = std::size_t {0}; index < generic_parameters.size(); ++index) {
            auto const& generic_parameter = generic_parameters[index];
            if (enclosing_generic_parameters.contains(generic_parameter)) {
                auto line = index < generic_parameter_lines.size() ? generic_parameter_lines[index] : std::size_t {0};
                diagnostics_.error(
                    line,
                    declaration_name + " generic parameter '" + generic_parameter + "' shadows enclosing " +
                        std::string {enclosing_scope_name} + " generic parameter"
                );
            }
        }
    }

    void validate_duplicate_where_constraints(
        std::vector<syntax::WhereConstraintSyntax> const& where_constraints,
        std::string const& callable_name
    ) {
        std::unordered_set<std::string> seen_constraint_names;

        for (auto const& constraint : where_constraints) {
            if (!seen_constraint_names.insert(constraint.parameter_name).second) {
                diagnostics_.error(
                    constraint.line,
                    callable_name + " where constraint for '" + constraint.parameter_name + "' is duplicated"
                );
            }

            std::unordered_set<std::string> seen_requirement_names;
            for (auto index = std::size_t {0}; index < constraint.requirements.size(); ++index) {
                auto const& requirement = constraint.requirements[index];
                if (!seen_requirement_names.insert(render_type_name(requirement)).second) {
                    auto line = index < constraint.requirement_lines.size()
                        ? constraint.requirement_lines[index]
                        : constraint.line;
                    diagnostics_.error(
                        line,
                        callable_name + " where constraint '" + constraint.parameter_name +
                            "' requirement '" + render_type_name(requirement) + "' is duplicated"
                    );
                }
            }
        }
    }

    auto unqualified_type_name(syntax::TypeSyntax const& type) const -> std::string_view {
        auto type_name = std::string_view {type.name};
        if (type_name.starts_with("shared.")) {
            type_name.remove_prefix(std::string_view {"shared."}.size());
        } else if (type_name.starts_with("exclusive.")) {
            type_name.remove_prefix(std::string_view {"exclusive."}.size());
        }
        return type_name;
    }

    auto is_type_level_integer_argument(syntax::TypeSyntax const& type) const -> bool {
        return type.generic_arguments.empty() && !type.name.empty() && type.name.front() >= '0' &&
               type.name.front() <= '9';
    }

    auto source_declared_type_arity(std::string_view type_name) const -> std::optional<std::size_t> {
        for (auto const& type_alias : module_.type_aliases) {
            if (type_alias.name == type_name) {
                return std::size_t {0};
            }
        }
        for (auto const& record : module_.records) {
            if (record.name == type_name) {
                return record.generic_parameters.size();
            }
        }
        for (auto const& choice : module_.choices) {
            if (choice.name == type_name) {
                return choice.generic_parameters.size();
            }
        }
        return std::nullopt;
    }

    auto is_imported_type_reference_name(std::string_view type_name) const -> bool {
        return std::ranges::any_of(
            module_.imports,
            [&](syntax::ImportSyntax const& import) {
                return (import.alias.empty() ? import.name : import.alias) == type_name;
            }
        );
    }

    auto imported_type_reference_arity(std::string_view type_name) const -> std::optional<std::size_t> {
        auto imported_declaration = std::ranges::find_if(
            module_.imports,
            [&](syntax::ImportSyntax const& import) {
                return (import.alias.empty() ? import.name : import.alias) == type_name;
            }
        );
        if (imported_declaration == module_.imports.end()) {
            return std::nullopt;
        }

        auto metadata = std::ranges::find_if(
            options_.imported_type_declarations,
            [&](ImportedTypeDeclarationMetadata const& declaration) {
                return declaration.package_name == imported_declaration->from_package &&
                       declaration.declaration_name == imported_declaration->name;
            }
        );
        if (metadata == options_.imported_type_declarations.end()) {
            return std::nullopt;
        }
        return metadata->generic_arity;
    }

    auto is_builtin_array_type_reference(syntax::TypeSyntax const& type) const -> bool {
        auto type_name = unqualified_type_name(type);
        return type_name == "Array" && !source_declared_type_arity(type_name).has_value() &&
               !is_imported_type_reference_name(type_name);
    }

    auto is_known_type_reference(
        syntax::TypeSyntax const& type,
        std::unordered_set<std::string> const& generic_scope,
        bool receiver_context
    ) const -> bool {
        auto type_name = unqualified_type_name(type);

        auto unqualified_name = std::string {type_name};
        if (generic_scope.contains(unqualified_name) ||
            (receiver_context && unqualified_name == "This") ||
            is_type_level_integer_argument(type) ||
            is_primitive_scalar_type_name(unqualified_name)) {
            return true;
        }

        static constexpr std::string_view builtin_type_names[] = {
            "Array", "Box", "DynamicArray", "Maybe", "Outcome", "Pointer", "View",
        };
        if (std::ranges::find(builtin_type_names, type_name) != std::ranges::end(builtin_type_names)) {
            return true;
        }

        if (is_imported_type_reference_name(type_name)) {
            return true;
        }

        auto declared_type_name_matches = [&](auto const& declaration) {
            return declaration.name == type_name;
        };
        return std::ranges::find_if(module_.type_aliases, declared_type_name_matches) != module_.type_aliases.end() ||
               std::ranges::find_if(module_.records, declared_type_name_matches) != module_.records.end() ||
               std::ranges::find_if(module_.choices, declared_type_name_matches) != module_.choices.end();
    }

    auto type_reference_arity(
        syntax::TypeSyntax const& type,
        std::unordered_set<std::string> const& generic_scope,
        bool receiver_context
    ) const -> std::optional<std::size_t> {
        auto type_name = unqualified_type_name(type);
        auto unqualified_name = std::string {type_name};
        if (generic_scope.contains(unqualified_name) ||
            (receiver_context && unqualified_name == "This") ||
            is_type_level_integer_argument(type) ||
            is_primitive_scalar_type_name(unqualified_name)) {
            return std::size_t {0};
        }

        if (auto source_arity = source_declared_type_arity(type_name)) {
            return source_arity;
        }
        if (is_imported_type_reference_name(type_name)) {
            return imported_type_reference_arity(type_name);
        }

        if (type_name == "Array" || type_name == "Outcome") {
            return std::size_t {2};
        }
        if (type_name == "Box" || type_name == "DynamicArray" || type_name == "Maybe" ||
            type_name == "Pointer" || type_name == "View") {
            return std::size_t {1};
        }

        return std::nullopt;
    }

    auto validate_declared_type_reference(
        syntax::TypeSyntax const& type,
        std::unordered_set<std::string> const& generic_scope,
        bool receiver_context,
        std::size_t line,
        std::string const& type_context
    ) -> bool {
        if (is_type_level_integer_argument(type)) {
            diagnostics_.error(
                line,
                type_context + " uses integer literal '" + type.name + "' where a type is required"
            );
            return false;
        }

        if (is_receiver_self_type_name(type.name) && !receiver_context) {
            diagnostics_.error(line, "This type is only valid inside interface, implements, or extend methods");
            return false;
        }

        if (!is_known_type_reference(type, generic_scope, receiver_context)) {
            diagnostics_.error(
                line,
                type_context + " refers to unknown type '" + std::string {unqualified_type_name(type)} + "'"
            );
            return false;
        }

        auto expected_arity = type_reference_arity(type, generic_scope, receiver_context);
        if (expected_arity.has_value() && type.generic_arguments.size() != *expected_arity) {
            diagnostics_.error(
                line,
                type_context + " type '" + render_type_name(type) + "' supplies " +
                    std::to_string(type.generic_arguments.size()) + " type argument" +
                    (type.generic_arguments.size() == 1 ? "" : "s") + "; type '" +
                    std::string {unqualified_type_name(type)} + "' requires " + std::to_string(*expected_arity)
            );
            return false;
        }

        if (is_builtin_array_type_reference(type)) {
            auto const& size_argument = type.generic_arguments[1];
            if (!is_type_level_integer_argument(size_argument)) {
                diagnostics_.error(
                    line,
                    type_context + " type '" + render_type_name(type) +
                        "' requires an integer size as its second argument"
                );
                return false;
            }

            return validate_declared_type_reference(
                type.generic_arguments[0],
                generic_scope,
                receiver_context,
                line,
                type_context
            );
        }

        auto valid = true;
        for (auto const& argument : type.generic_arguments) {
            auto argument_valid =
                validate_declared_type_reference(argument, generic_scope, receiver_context, line, type_context);
            valid = argument_valid && valid;
        }
        return valid;
    }

    void validate_extension_receiver_types() {
        for (auto const& extension : module_.extensions) {
            auto receiver_generic_scope = std::unordered_set<std::string> {};
            collect_receiver_generic_placeholder_names(extension.receiver_type, receiver_generic_scope);
            validate_declared_type_reference(
                extension.receiver_type,
                receiver_generic_scope,
                false,
                extension.line,
                "extension receiver"
            );
        }
    }

    void validate_aggregate_member_types() {
        for (auto const& record : module_.records) {
            auto generic_scope = std::unordered_set<std::string> {
                record.generic_parameters.begin(),
                record.generic_parameters.end(),
            };
            for (auto const& field : record.fields) {
                validate_declared_type_reference(
                    field.type,
                    generic_scope,
                    false,
                    field.line,
                    "record '" + record.name + "' field '" + field.name + "'"
                );
            }
        }

        for (auto const& choice : module_.choices) {
            auto generic_scope = std::unordered_set<std::string> {
                choice.generic_parameters.begin(),
                choice.generic_parameters.end(),
            };
            for (auto const& variant : choice.variants) {
                for (auto const& payload : variant.payloads) {
                    validate_declared_type_reference(
                        payload.type,
                        generic_scope,
                        false,
                        payload.line,
                        "choice '" + choice.name + "' variant '" + variant.name + "' payload '" + payload.name + "'"
                    );
                }
            }
        }
    }

    void validate_type_alias_and_constant_types() {
        for (auto const& type_alias : module_.type_aliases) {
            validate_declared_type_reference(
                type_alias.aliased_type,
                {},
                false,
                type_alias.line,
                "type alias '" + type_alias.name + "' target"
            );
        }

        for (auto const& constant : module_.constants) {
            validate_declared_type_reference(
                constant.type,
                {},
                false,
                constant.line,
                "constant '" + constant.name + "' annotation"
            );
        }
    }

    template <typename CallableSyntax>
    void validate_callable_signature_types(
        CallableSyntax const& callable,
        std::unordered_set<std::string> const& generic_scope,
        bool receiver_context,
        std::string const& callable_name
    ) {
        for (auto const& parameter : callable.parameters) {
            validate_declared_type_reference(
                parameter.type,
                generic_scope,
                receiver_context,
                parameter.line,
                callable_name + " parameter '" + parameter.name + "'"
            );
        }
        validate_declared_type_reference(
            callable.return_type,
            generic_scope,
            receiver_context,
            callable.line,
            callable_name + " return"
        );
    }

    void validate_callable_signature_types() {
        for (auto const& function : module_.functions) {
            validate_callable_signature_types(
                function,
                std::unordered_set<std::string> {
                    function.generic_parameters.begin(),
                    function.generic_parameters.end(),
                },
                false,
                "function '" + function.name + "'"
            );
        }

        for (auto const& interface : module_.interfaces) {
            for (auto const& method : interface.methods) {
                auto generic_scope = std::unordered_set<std::string> {
                    interface.generic_parameters.begin(),
                    interface.generic_parameters.end(),
                };
                generic_scope.insert(method.generic_parameters.begin(), method.generic_parameters.end());
                validate_callable_signature_types(
                    method,
                    generic_scope,
                    true,
                    "interface method '" + interface.name + "." + method.name + "'"
                );
            }
        }

        for (auto const& implementation : module_.implementations) {
            auto owner_name = render_type_name(implementation.interface_type) + " for " +
                render_type_name(implementation.receiver_type);
            auto receiver_generic_scope = std::unordered_set<std::string> {};
            collect_receiver_generic_placeholder_names(implementation.receiver_type, receiver_generic_scope);
            for (auto const& method : implementation.methods) {
                auto generic_scope = receiver_generic_scope;
                generic_scope.insert(method.generic_parameters.begin(), method.generic_parameters.end());
                validate_callable_signature_types(
                    method,
                    generic_scope,
                    true,
                    "implementation method '" + owner_name + "." + method.name + "'"
                );
            }
        }

        for (auto const& extension : module_.extensions) {
            auto receiver_type_name = render_type_name(extension.receiver_type);
            auto receiver_generic_scope = std::unordered_set<std::string> {};
            collect_receiver_generic_placeholder_names(extension.receiver_type, receiver_generic_scope);
            for (auto const& method : extension.methods) {
                auto generic_scope = receiver_generic_scope;
                generic_scope.insert(method.generic_parameters.begin(), method.generic_parameters.end());
                validate_callable_signature_types(
                    method,
                    generic_scope,
                    true,
                    "extension method '" + receiver_type_name + "." + method.name + "'"
                );
            }
        }

        for (auto const& foreign_import : module_.foreign_imports) {
            for (auto const& function : foreign_import.functions) {
                validate_callable_signature_types(
                    function,
                    {},
                    false,
                    "foreign import function '" + function.name + "'"
                );
            }
        }

        for (auto const& foreign_export : module_.foreign_exports) {
            auto const& function = foreign_export.function;
            validate_callable_signature_types(
                function,
                std::unordered_set<std::string> {
                    function.generic_parameters.begin(),
                    function.generic_parameters.end(),
                },
                false,
                "foreign export function '" + function.name + "'"
            );
        }
    }

    void validate_where_requirement_type_references(
        syntax::TypeSyntax const& type,
        std::string const& rendered_requirement,
        std::unordered_set<std::string> const& generic_scope,
        bool receiver_context,
        std::size_t line,
        std::string const& callable_name,
        std::string const& constraint_parameter_name
    ) {
        if (is_type_level_integer_argument(type)) {
            diagnostics_.error(
                line,
                callable_name + " where constraint '" + constraint_parameter_name + "' requirement '" +
                    rendered_requirement + "' uses integer literal '" + type.name + "' where a type is required"
            );
            return;
        }

        if (!is_known_type_reference(type, generic_scope, receiver_context)) {
            diagnostics_.error(
                line,
                callable_name + " where constraint '" + constraint_parameter_name + "' requirement '" +
                    rendered_requirement + "' refers to unknown type argument '" + type.name + "'"
            );
            return;
        }

        auto expected_arity = type_reference_arity(type, generic_scope, receiver_context);
        if (expected_arity.has_value() && type.generic_arguments.size() != *expected_arity) {
            diagnostics_.error(
                line,
                callable_name + " where constraint '" + constraint_parameter_name + "' requirement '" +
                    rendered_requirement + "' type argument '" + render_type_name(type) + "' supplies " +
                    std::to_string(type.generic_arguments.size()) + " type argument" +
                    (type.generic_arguments.size() == 1 ? "" : "s") + "; type '" +
                    std::string {unqualified_type_name(type)} + "' requires " +
                    std::to_string(*expected_arity)
            );
            return;
        }

        if (is_builtin_array_type_reference(type)) {
            auto const& size_argument = type.generic_arguments[1];
            if (!is_type_level_integer_argument(size_argument)) {
                diagnostics_.error(
                    line,
                    callable_name + " where constraint '" + constraint_parameter_name + "' requirement '" +
                        rendered_requirement + "' type argument '" + render_type_name(type) +
                        "' requires an integer size as its second argument"
                );
                return;
            }

            validate_where_requirement_type_references(
                type.generic_arguments[0],
                rendered_requirement,
                generic_scope,
                receiver_context,
                line,
                callable_name,
                constraint_parameter_name
            );
            return;
        }

        for (auto const& argument : type.generic_arguments) {
            validate_where_requirement_type_references(
                argument,
                rendered_requirement,
                generic_scope,
                receiver_context,
                line,
                callable_name,
                constraint_parameter_name
            );
        }
    }

    void validate_where_constraint_declarations(
        std::vector<syntax::WhereConstraintSyntax> const& where_constraints,
        std::unordered_set<std::string> const& generic_scope,
        bool receiver_context,
        std::string const& callable_name
    ) {
        for (auto const& constraint : where_constraints) {
            if (!generic_scope.contains(constraint.parameter_name)) {
                diagnostics_.error(
                    constraint.line,
                    callable_name + " where constraint subject '" + constraint.parameter_name +
                        "' is not a generic parameter in scope"
                );
            }

            for (auto index = std::size_t {0}; index < constraint.requirements.size(); ++index) {
                auto const& requirement = constraint.requirements[index];
                auto line = index < constraint.requirement_lines.size()
                    ? constraint.requirement_lines[index]
                    : constraint.line;
                auto interface_declaration = std::ranges::find_if(
                    module_.interfaces,
                    [&](syntax::InterfaceSyntax const& candidate) {
                        return candidate.name == requirement.name;
                    }
                );
                auto compiler_marker = requirement.name == "Transferable" || requirement.name == "Shareable";
                if (interface_declaration == module_.interfaces.end() && !compiler_marker) {
                    diagnostics_.error(
                        line,
                        callable_name + " where constraint '" + constraint.parameter_name +
                            "' requirement '" + render_type_name(requirement) +
                            "' refers to unknown interface '" + requirement.name + "'"
                    );
                    continue;
                }

                auto rendered_requirement = render_type_name(requirement);
                for (auto const& argument : requirement.generic_arguments) {
                    validate_where_requirement_type_references(
                        argument,
                        rendered_requirement,
                        generic_scope,
                        receiver_context,
                        line,
                        callable_name,
                        constraint.parameter_name
                    );
                }

                auto expected_count = interface_declaration == module_.interfaces.end()
                    ? std::size_t {0}
                    : interface_declaration->generic_parameters.size();
                if (requirement.generic_arguments.size() == expected_count) {
                    continue;
                }
                diagnostics_.error(
                    line,
                    callable_name + " where constraint '" + constraint.parameter_name +
                        "' requirement '" + render_type_name(requirement) + "' supplies " +
                        std::to_string(requirement.generic_arguments.size()) + " interface type argument" +
                        (requirement.generic_arguments.size() == 1 ? "" : "s") + "; interface '" +
                        requirement.name + "' requires " + std::to_string(expected_count)
                );
            }
        }
    }

    void validate_where_constraint_declarations() {
        for (auto const& interface : module_.interfaces) {
            for (auto const& method : interface.methods) {
                auto generic_scope = std::unordered_set<std::string> {
                    interface.generic_parameters.begin(),
                    interface.generic_parameters.end(),
                };
                generic_scope.insert(method.generic_parameters.begin(), method.generic_parameters.end());
                validate_where_constraint_declarations(
                    method.where_constraints,
                    generic_scope,
                    true,
                    "interface method '" + interface.name + "." + method.name + "'"
                );
            }
        }
        for (auto const& function : module_.functions) {
            validate_where_constraint_declarations(
                function.where_constraints,
                std::unordered_set<std::string> {
                    function.generic_parameters.begin(),
                    function.generic_parameters.end(),
                },
                false,
                "function '" + function.name + "'"
            );
        }
        for (auto const& implementation : module_.implementations) {
            auto owner_name = render_type_name(implementation.interface_type) + " for " +
                render_type_name(implementation.receiver_type);
            auto receiver_generic_scope = std::unordered_set<std::string> {};
            collect_receiver_generic_placeholder_names(implementation.receiver_type, receiver_generic_scope);
            for (auto const& method : implementation.methods) {
                auto generic_scope = receiver_generic_scope;
                generic_scope.insert(method.generic_parameters.begin(), method.generic_parameters.end());
                validate_where_constraint_declarations(
                    method.where_constraints,
                    generic_scope,
                    true,
                    "implementation method '" + owner_name + "." + method.name + "'"
                );
            }
        }
        for (auto const& extension : module_.extensions) {
            auto receiver_type_name = render_type_name(extension.receiver_type);
            auto receiver_generic_scope = std::unordered_set<std::string> {};
            collect_receiver_generic_placeholder_names(extension.receiver_type, receiver_generic_scope);
            for (auto const& method : extension.methods) {
                auto generic_scope = receiver_generic_scope;
                generic_scope.insert(method.generic_parameters.begin(), method.generic_parameters.end());
                validate_where_constraint_declarations(
                    method.where_constraints,
                    generic_scope,
                    true,
                    "extension method '" + receiver_type_name + "." + method.name + "'"
                );
            }
        }
        for (auto const& foreign_export : module_.foreign_exports) {
            validate_where_constraint_declarations(
                foreign_export.function.where_constraints,
                std::unordered_set<std::string> {
                    foreign_export.function.generic_parameters.begin(),
                    foreign_export.function.generic_parameters.end(),
                },
                false,
                "foreign export function '" + foreign_export.function.name + "'"
            );
        }
    }

    void collect_async_callable_names() {
        async_callable_names_.clear();
        async_method_signatures_.clear();

        for (auto const& function : module_.functions) {
            if (function.is_async) {
                async_callable_names_.push_back(function.name);
            }
        }

        for (auto const& implementation : module_.implementations) {
            for (auto const& method : implementation.methods) {
                if (method.is_async) {
                    async_method_signatures_.push_back(AsyncMethodSignature {
                        .receiver_type = implementation.receiver_type,
                        .method_name = method.name,
                    });
                }
            }
        }

        for (auto const& extension : module_.extensions) {
            for (auto const& method : extension.methods) {
                if (method.is_async) {
                    async_method_signatures_.push_back(AsyncMethodSignature {
                        .receiver_type = extension.receiver_type,
                        .method_name = method.name,
                    });
                }
            }
        }

        for (auto const& foreign_export : module_.foreign_exports) {
            if (foreign_export.function.is_async) {
                async_callable_names_.push_back(foreign_export.function.name);
            }
        }
        for (auto const& function : options_.imported_function_declarations) {
            if (function.declaration.is_async) {
                async_callable_names_.push_back(function.local_name);
            }
        }
    }

    void collect_unsafe_callable_names() {
        unsafe_callable_names_.clear();
        unsafe_method_signatures_.clear();

        for (auto const& function : module_.functions) {
            if (function.is_unsafe) {
                unsafe_callable_names_.push_back(function.name);
            }
        }

        for (auto const& implementation : module_.implementations) {
            for (auto const& method : implementation.methods) {
                if (method.is_unsafe) {
                    unsafe_method_signatures_.push_back(UnsafeMethodSignature {
                        .receiver_type = implementation.receiver_type,
                        .method_name = method.name,
                    });
                }
            }
        }

        for (auto const& extension : module_.extensions) {
            for (auto const& method : extension.methods) {
                if (method.is_unsafe) {
                    unsafe_method_signatures_.push_back(UnsafeMethodSignature {
                        .receiver_type = extension.receiver_type,
                        .method_name = method.name,
                    });
                }
            }
        }

        for (auto const& foreign_export : module_.foreign_exports) {
            if (foreign_export.function.is_unsafe) {
                unsafe_callable_names_.push_back(foreign_export.function.name);
            }
        }
        for (auto const& function : options_.imported_function_declarations) {
            if (function.declaration.is_unsafe) {
                unsafe_callable_names_.push_back(function.local_name);
            }
        }
    }

    void collect_callable_return_types() {
        callable_signatures_.clear();
        method_return_signatures_.clear();

        for (auto const& function : module_.functions) {
            callable_signatures_.push_back(CallableSignature {
                .name = function.name,
                .generic_parameters = function.generic_parameters,
                .parameters = function.parameters,
                .where_constraints = function.where_constraints,
                .return_type = function.return_type,
                .foreign = false,
            });
        }

        for (auto const& foreign_import : module_.foreign_imports) {
            for (auto const& function : foreign_import.functions) {
                callable_signatures_.push_back(CallableSignature {
                    .name = function.name,
                    .generic_parameters = {},
                    .parameters = function.parameters,
                    .where_constraints = {},
                    .return_type = function.return_type,
                    .foreign = true,
                });
            }
        }

        for (auto const& implementation : module_.implementations) {
            for (auto const& method : implementation.methods) {
                method_return_signatures_.push_back(MethodReturnSignature {
                    .receiver_type = implementation.receiver_type,
                    .method_name = method.name,
                    .generic_parameters = method.generic_parameters,
                    .parameters = method.parameters,
                    .where_constraints = method.where_constraints,
                    .return_type = method.return_type,
                });
            }
        }

        for (auto const& extension : module_.extensions) {
            for (auto const& method : extension.methods) {
                method_return_signatures_.push_back(MethodReturnSignature {
                    .receiver_type = extension.receiver_type,
                    .method_name = method.name,
                    .generic_parameters = method.generic_parameters,
                    .parameters = method.parameters,
                    .where_constraints = method.where_constraints,
                    .return_type = method.return_type,
                });
            }
        }

        for (auto const& foreign_export : module_.foreign_exports) {
            callable_signatures_.push_back(CallableSignature {
                .name = foreign_export.function.name,
                .generic_parameters = foreign_export.function.generic_parameters,
                .parameters = foreign_export.function.parameters,
                .where_constraints = foreign_export.function.where_constraints,
                .return_type = foreign_export.function.return_type,
                .foreign = false,
            });
        }
        for (auto const& function : options_.imported_function_declarations) {
            callable_signatures_.push_back(CallableSignature {
                .name = function.local_name,
                .source_package_name = function.package_name,
                .source_declaration_name = function.declaration_name,
                .generic_parameters = function.declaration.generic_parameters,
                .parameters = function.declaration.parameters,
                .where_constraints = function.declaration.where_constraints,
                .return_type = function.declaration.return_type,
                .foreign = false,
            });
        }
    }

    void collect_record_field_types() {
        record_field_signatures_.clear();

        auto collect_record = [&](syntax::RecordSyntax const& record) {
            syntax::TypeSyntax record_type {.name = record.name};
            for (auto const& generic_parameter : record.generic_parameters) {
                record_type.generic_arguments.push_back(syntax::TypeSyntax {.name = generic_parameter});
            }

            for (auto const& field : record.fields) {
                record_field_signatures_.push_back(RecordFieldSignature {
                    .record_type = record_type,
                    .generic_parameters = record.generic_parameters,
                    .field_name = field.name,
                    .field_type = field.type,
                });
            }
        };
        for (auto const& record : module_.records) {
            collect_record(record);
        }
        for (auto const& record : options_.imported_record_declarations) {
            collect_record(record);
        }
    }

    void collect_constant_bindings() {
        module_constant_bindings_.clear();
        std::unordered_set<std::string> seen_constant_names;

        for (auto const& constant : options_.imported_constant_declarations) {
            if (!seen_constant_names.insert(constant.local_name).second) {
                diagnostics_.error(
                    1,
                    "imported constant '" + constant.local_name + "' is duplicated"
                );
                continue;
            }
            auto type_name = render_type_name(constant.type);
            std::optional<std::uint64_t> known_index;
            if (index_limit(type_name)) {
                if (auto imported = materialize_imported_constant(constant)) {
                    // Exports expand producer constants. Never bind a remaining name in the consumer.
                    std::vector<ConstantReference> references;
                    collect_constant_initializer_references(imported->initializer, references);
                    if (references.empty()) {
                        known_index = known_index_value(imported->initializer, type_name);
                    }
                }
            }
            module_constant_bindings_.push_back(Binding {
                .name = constant.local_name,
                .type_name = std::move(type_name),
                .module_constant = true,
                .known_index = known_index,
            });
        }

        for (auto const& constant : module_.constants) {
            if (!seen_constant_names.insert(constant.name).second) {
                diagnostics_.error(
                    constant.initializer.line,
                    "top-level constant '" + constant.name + "' is duplicated"
                );
                continue;
            }

            module_constant_bindings_.push_back(Binding {
                .name = constant.name,
                .type_name = render_type_name(constant.type),
                .module_constant = true,
                .declaration_line = constant.line,
            });
            record_ownership_summary(
                constant.name,
                render_type_name(constant.type),
                false,
                false,
                false,
                true,
                ValueOriginKind::none,
                constant.line
            );
        }
    }

    auto is_constant_initializer_type_compatible(
        syntax::ExpressionSyntax const& initializer,
        std::string const& initializer_type_name,
        std::string const& declared_type_name
    ) const -> bool {
        auto resolved_declared_type_name = resolve_type_alias_target_name(declared_type_name);
        if (!resolved_declared_type_name.has_value()) {
            return false;
        }

        if (initializer.kind == syntax::ExpressionKind::array_literal) {
            auto declared_type = parse_rendered_type_name(*resolved_declared_type_name);
            if (!declared_type.has_value() || declared_type->name != "Array" ||
                declared_type->generic_arguments.size() != 2) {
                return false;
            }

            auto const& declared_element_type = declared_type->generic_arguments.front();
            auto const& declared_length_type = declared_type->generic_arguments[1];
            if (declared_length_type.name != std::to_string(initializer.arguments.size())) {
                return false;
            }

            auto declared_element_type_name = render_type_name(declared_element_type);
            for (auto const& element : initializer.arguments) {
                if (!is_constant_initializer_type_compatible(
                        element,
                        infer_expression_type_name(element),
                        declared_element_type_name
                    )) {
                    return false;
                }
            }
            return true;
        }

        if (initializer_type_name.empty() || declared_type_name.empty()) {
            return true;
        }

        if (initializer.kind == syntax::ExpressionKind::integer_literal &&
            (is_integer_type_name(*resolved_declared_type_name) ||
             is_address_type_name(*resolved_declared_type_name))) {
            return true;
        }
        if (initializer.kind == syntax::ExpressionKind::float_literal &&
            declared_type_name != *resolved_declared_type_name &&
            initializer_type_name == *resolved_declared_type_name &&
            is_float_type_name(*resolved_declared_type_name)) {
            return true;
        }
        if (initializer.kind == syntax::ExpressionKind::boolean_literal &&
            *resolved_declared_type_name == "Bool") {
            return true;
        }
        if (initializer.kind == syntax::ExpressionKind::string_literal &&
            *resolved_declared_type_name == "Text") {
            return true;
        }

        if (resolved_declared_type_name->starts_with("Array<")) {
            auto expected = parse_rendered_type_name(*resolved_declared_type_name);
            auto actual = parse_rendered_type_name(initializer_type_name);
            return expected && actual && fixed_array_types_compatible(*actual, *expected);
        }
        return are_low_level_read_types_compatible(initializer_type_name, declared_type_name);
    }

    template <typename Visitor>
    auto visit_constant_initializer_expression(
        syntax::ExpressionSyntax const& expression,
        Visitor& visitor
    ) const -> bool {
        if (visitor(expression)) {
            return true;
        }

        for (auto const& argument : expression.arguments) {
            if (visit_constant_initializer_expression(argument, visitor)) {
                return true;
            }
        }

        if (expression.left &&
            !(expression.kind == syntax::ExpressionKind::call &&
              expression.left->kind == syntax::ExpressionKind::name)) {
            if (visit_constant_initializer_expression(*expression.left, visitor)) {
                return true;
            }
        }

        if (expression.right && visit_constant_initializer_expression(*expression.right, visitor)) {
            return true;
        }

        if (expression.alternate && visit_constant_initializer_expression(*expression.alternate, visitor)) {
            return true;
        }

        return false;
    }

    void validate_constant_initializer_references(syntax::ExpressionSyntax const& expression) {
        auto validator = [&](syntax::ExpressionSyntax const& current) {
            if (current.kind != syntax::ExpressionKind::name || current.text == "unit" ||
                find_binding(current.text) != nullptr ||
                choice_variant_arities_.contains(current.text)) {
                return false;
            }

            diagnostics_.error(
                current.line,
                "constant initializer references unknown name '" + current.text + "'"
            );
            return true;
        };
        visit_constant_initializer_expression(expression, validator);
    }

    void collect_constant_initializer_references(
        syntax::ExpressionSyntax const& expression,
        std::vector<ConstantReference>& references
    ) const {
        auto collector = [&](syntax::ExpressionSyntax const& current) {
            if (current.kind == syntax::ExpressionKind::name) {
                references.push_back(ConstantReference {
                    .name = current.text,
                    .line = current.line,
                });
            }
            return false;
        };
        visit_constant_initializer_expression(expression, collector);
    }

    void analyze_constant_dependencies() {
        std::unordered_map<std::string, syntax::ConstantSyntax const*> constants_by_name;
        for (auto const& constant : module_.constants) {
            constants_by_name.emplace(constant.name, &constant);
        }

        std::unordered_map<std::string, int> visit_state;
        auto visit = [&](auto&& self, std::string const& name) -> void {
            visit_state[name] = 1;

            auto constant = constants_by_name.find(name);
            if (constant == constants_by_name.end()) {
                visit_state[name] = 2;
                return;
            }

            std::vector<ConstantReference> references;
            collect_constant_initializer_references(constant->second->initializer, references);
            for (auto const& reference : references) {
                if (!constants_by_name.contains(reference.name)) {
                    continue;
                }

                auto state = visit_state.find(reference.name);
                if (state != visit_state.end() && state->second == 1) {
                    diagnostics_.error(
                        reference.line,
                        "constant initializer cycle includes '" + reference.name + "'"
                    );
                    continue;
                }
                if (state == visit_state.end()) {
                    self(self, reference.name);
                }
            }

            // Dependencies are resolved before their users, including forward references.
            auto binding = std::ranges::find(module_constant_bindings_, name, &Binding::name);
            if (binding != module_constant_bindings_.end()) {
                binding->known_index = known_index_value(constant->second->initializer, binding->type_name);
            }
            visit_state[name] = 2;
        };

        for (auto const& constant : module_.constants) {
            if (!visit_state.contains(constant.name)) {
                visit(visit, constant.name);
            }
        }
    }

    auto validate_constant_initializer_runtime_restrictions(
        syntax::ExpressionSyntax const& expression,
        bool allow_root_pointer_construction
    ) -> bool {
        auto validator = [&](syntax::ExpressionSyntax const& current) {
            if (current.kind == syntax::ExpressionKind::task || current.kind == syntax::ExpressionKind::thread) {
                diagnostics_.error(
                    current.line,
                    "constant initializer cannot use " + current.text + " expression"
                );
                return true;
            }

            if (current.kind == syntax::ExpressionKind::unary && current.text == "await") {
                diagnostics_.error(current.line, "constant initializer cannot use await expression");
                return true;
            }

            if (current.kind == syntax::ExpressionKind::call && current.left &&
                current.left->kind == syntax::ExpressionKind::name &&
                is_unsafe_intrinsic_name(current.left->text)) {
                diagnostics_.error(
                    current.line,
                    "constant initializer cannot use unsafe intrinsic '" + current.left->text + "'"
                );
                return true;
            }

            if (is_pointer_constructor_call(current) &&
                (!allow_root_pointer_construction || &current != &expression)) {
                diagnostics_.error(current.line, "constant initializer cannot use Pointer construction");
                return true;
            }

            if (is_declared_unsafe_call(current)) {
                auto diagnostic_subject = std::string {"unsafe function"};
                if (current.left->kind == syntax::ExpressionKind::member_access ||
                    current.left->kind == syntax::ExpressionKind::null_safe_member_access) {
                    diagnostic_subject = "unsafe method";
                }

                diagnostics_.error(
                    current.line,
                    "constant initializer cannot call " + diagnostic_subject + " '" + current.left->text + "'"
                );
                return true;
            }

            if (current.kind == syntax::ExpressionKind::call && current.left &&
                current.left->kind == syntax::ExpressionKind::name &&
                !find_callable_return_type_name(current.left->text, current.arguments).empty()) {
                diagnostics_.error(
                    current.line,
                    "constant initializer cannot call function '" + current.left->text + "'"
                );
                return true;
            }

            if (current.kind == syntax::ExpressionKind::call && current.left &&
                (current.left->kind == syntax::ExpressionKind::member_access ||
                 current.left->kind == syntax::ExpressionKind::null_safe_member_access)) {
                auto receiver_type_name = infer_receiver_type_name_for_member_call(*current.left);
                if (!receiver_type_name.empty() &&
                    !find_method_return_type_name(receiver_type_name, current.left->text, current.arguments).empty()) {
                    diagnostics_.error(
                        current.line,
                        "constant initializer cannot call method '" + current.left->text + "'"
                    );
                    return true;
                }
            }

            return false;
        };
        return visit_constant_initializer_expression(expression, validator);
    }

    auto validate_constant_choice_constructor_initializer(
        syntax::ExpressionSyntax const& initializer,
        syntax::TypeSyntax const& declared_type
    ) -> bool {
        auto resolved_declared_type = resolve_type_alias_target(declared_type);
        if (!resolved_declared_type.has_value()) {
            return false;
        }

        auto constructor_name = std::string {};
        auto actual_arity = std::size_t {0};
        if (initializer.kind == syntax::ExpressionKind::name) {
            constructor_name = initializer.text;
        } else if (initializer.kind == syntax::ExpressionKind::call && initializer.left &&
                   initializer.left->kind == syntax::ExpressionKind::name) {
            constructor_name = initializer.left->text;
            actual_arity = initializer.arguments.size();
        } else {
            return false;
        }

        auto const* variant_signature = find_choice_variant_signature(constructor_name, *resolved_declared_type);
        if (variant_signature == nullptr) {
            if (choice_variant_arities_.contains(constructor_name)) {
                diagnostics_.error(
                    initializer.line,
                    "choice constructor '" + constructor_name +
                        "' does not belong to declared constant type '" + render_type_name(declared_type) + "'"
                );
                return true;
            }
            if (initializer.kind == syntax::ExpressionKind::call && is_choice_type(*resolved_declared_type)) {
                diagnostics_.error(
                    initializer.line,
                    "choice constructor '" + constructor_name +
                        "' does not match any declared choice variant for constant type '" +
                        render_type_name(declared_type) + "'"
                );
                return true;
            }
            return false;
        }

        if (variant_signature->payloads.size() != actual_arity) {
            diagnostics_.error(
                initializer.line,
                "choice constructor '" + constructor_name + "' expects " +
                    std::to_string(variant_signature->payloads.size()) + " payload value" +
                    (variant_signature->payloads.size() == 1 ? "" : "s") + " but received " +
                    std::to_string(actual_arity)
            );
            return true;
        }

        std::unordered_map<std::string, syntax::TypeSyntax> bindings;
        std::vector<std::size_t> conflicting_payload_indices;
        if (!match_generic_type_pattern(
                variant_signature->choice_type,
                *resolved_declared_type,
                variant_signature->generic_parameters,
                bindings
            )) {
            return true;
        }

        if (!variant_signature->generic_parameters.empty()) {
            std::vector<syntax::TypeSyntax> payload_patterns;
            for (auto const& payload : variant_signature->payloads) {
                payload_patterns.push_back(payload.type);
            }
            conflicting_payload_indices = collect_generic_binding_conflicts(
                payload_patterns,
                initializer.arguments,
                variant_signature->generic_parameters,
                bindings,
                true,
                true
            );
        }

        for (std::size_t index = 0; index < initializer.arguments.size(); ++index) {
            auto payload_type = substitute_generic_type_bindings(variant_signature->payloads[index].type, bindings);
            auto payload_type_name = render_type_name(payload_type);
            auto argument_type_name = infer_expression_type_name(initializer.arguments[index]);
            auto has_binding_conflict = std::find(
                                            conflicting_payload_indices.begin(),
                                            conflicting_payload_indices.end(),
                                            index
                                        ) != conflicting_payload_indices.end();
            auto record_result = validate_matching_record_constructor_initializer(
                initializer.arguments[index],
                payload_type,
                "choice payload"
            );
            if (record_result.has_value()) {
                if (*record_result) {
                    return true;
                }
                continue;
            }

            if (has_binding_conflict) {
                diagnostics_.error(
                    initializer.arguments[index].line,
                    "choice constructor payload type '" + argument_type_name +
                        "' does not match expected payload type '" + payload_type_name + "'"
                );
                return true;
            }

            if (validate_constant_choice_constructor_initializer(initializer.arguments[index], payload_type)) {
                continue;
            }

            auto diagnostic_count_before_array = diagnostics_.entries().size();
            if (validate_constant_array_literal_initializer(initializer.arguments[index], payload_type)) {
                if (diagnostics_.entries().size() != diagnostic_count_before_array) {
                    return true;
                }
                continue;
            }

            if (!is_constant_initializer_type_compatible(
                    initializer.arguments[index],
                    argument_type_name,
                    payload_type_name
                )) {
                diagnostics_.error(
                    initializer.arguments[index].line,
                    "choice constructor payload type '" + argument_type_name +
                        "' does not match expected payload type '" + payload_type_name + "'"
                );
            }
        }

        return true;
    }

    auto validate_record_constructor_initializer(
        syntax::ExpressionSyntax const& initializer,
        syntax::TypeSyntax const& declared_type,
        std::string_view declared_context
    ) -> bool {
        auto resolved_declared_type = resolve_type_alias_target(declared_type);
        if (!resolved_declared_type.has_value()) {
            return false;
        }

        auto const* record = find_record_declaration(*resolved_declared_type);
        if (record == nullptr) {
            return false;
        }

        if (initializer.kind != syntax::ExpressionKind::call || !initializer.left ||
            initializer.left->kind != syntax::ExpressionKind::name) {
            return false;
        }

        auto const& constructor_name = initializer.left->text;
        if (constructor_name != record->name) {
            diagnostics_.error(
                initializer.line,
                "record constructor '" + constructor_name +
                    "' does not match declared " + std::string(declared_context) +
                    " type '" + render_type_name(declared_type) + "'"
            );
            return true;
        }

        if (record->fields.size() != initializer.arguments.size()) {
            diagnostics_.error(
                initializer.line,
                "record constructor '" + constructor_name + "' expects " +
                    std::to_string(record->fields.size()) + " field value" +
                    (record->fields.size() == 1 ? "" : "s") + " but received " +
                    std::to_string(initializer.arguments.size())
            );
            return true;
        }

        std::unordered_map<std::string, syntax::TypeSyntax> bindings;
        std::vector<std::size_t> conflicting_field_indices;
        if (!match_generic_type_pattern(
                record_type_for_declaration(*record),
                *resolved_declared_type,
                record->generic_parameters,
                bindings
            )) {
            return true;
        }

        if (!record->generic_parameters.empty()) {
            std::vector<syntax::TypeSyntax> field_patterns;
            for (auto const& field : record->fields) {
                field_patterns.push_back(field.type);
            }
            conflicting_field_indices = collect_generic_binding_conflicts(
                field_patterns,
                initializer.arguments,
                record->generic_parameters,
                bindings,
                true,
                true
            );
        }

        for (std::size_t index = 0; index < initializer.arguments.size(); ++index) {
            auto field_type = substitute_generic_type_bindings(record->fields[index].type, bindings);
            auto field_type_name = render_type_name(field_type);
            auto argument_type_name = infer_expression_type_name(initializer.arguments[index]);
            auto has_binding_conflict = std::find(
                                            conflicting_field_indices.begin(),
                                            conflicting_field_indices.end(),
                                            index
                                        ) != conflicting_field_indices.end();
            auto record_result = validate_matching_record_constructor_initializer(
                initializer.arguments[index],
                field_type,
                declared_context
            );
            if (record_result.has_value()) {
                if (*record_result) {
                    return true;
                }
                continue;
            }

            if (has_binding_conflict) {
                diagnostics_.error(
                    initializer.arguments[index].line,
                    "record constructor field '" + record->fields[index].name + "' type '" +
                        argument_type_name + "' does not match expected field type '" + field_type_name + "'"
                );
                return true;
            }

            if (validate_record_constructor_initializer(initializer.arguments[index], field_type, declared_context)) {
                continue;
            }
            if (validate_constant_choice_constructor_initializer(initializer.arguments[index], field_type)) {
                continue;
            }

            auto diagnostic_count_before_array = diagnostics_.entries().size();
            if (validate_constant_array_literal_initializer(initializer.arguments[index], field_type)) {
                if (diagnostics_.entries().size() != diagnostic_count_before_array) {
                    return true;
                }
                continue;
            }

            auto read_result_type_mismatch = validate_read_result_type(
                initializer.arguments[index],
                field_type_name,
                initializer.arguments[index].line,
                "record constructor field '" + record->fields[index].name + "'"
            );
            if (read_result_type_mismatch) {
                return true;
            }

            if (is_pointer_type(field_type)) {
                auto saved_expected_pointer_type_name = expected_pointer_type_name_;
                expected_pointer_type_name_ = field_type_name;
                auto diagnostic_count_before_pointer = diagnostics_.entries().size();
                validate_pointer_typed_expression(
                    initializer.arguments[index],
                    initializer.arguments[index].line,
                    "record constructor pointer field '" + record->fields[index].name + "'"
                );
                expected_pointer_type_name_ = saved_expected_pointer_type_name;
                if (diagnostics_.entries().size() != diagnostic_count_before_pointer) {
                    return true;
                }
            }

            if (is_address_type(field_type)) {
                auto diagnostic_count_before_address = diagnostics_.entries().size();
                validate_address_typed_expression(
                    initializer.arguments[index],
                    initializer.arguments[index].line,
                    "record constructor address field '" + record->fields[index].name + "'"
                );
                if (diagnostics_.entries().size() != diagnostic_count_before_address) {
                    return true;
                }
            }

            if (initializer.arguments[index].kind == syntax::ExpressionKind::ternary) {
                auto diagnostic_count_before_typed = diagnostics_.entries().size();
                if (validate_typed_expression_compatibility(
                        initializer.arguments[index],
                        field_type_name,
                        initializer.arguments[index].line,
                        "record constructor field '" + record->fields[index].name + "'"
                    )) {
                    if (diagnostics_.entries().size() != diagnostic_count_before_typed) {
                        return true;
                    }
                    continue;
                }
            }

            if (!is_constant_initializer_type_compatible(
                    initializer.arguments[index],
                    argument_type_name,
                    field_type_name
                )) {
                diagnostics_.error(
                    initializer.arguments[index].line,
                    "record constructor field '" + record->fields[index].name + "' type '" +
                        argument_type_name + "' does not match expected field type '" + field_type_name + "'"
                );
                return true;
            }
        }

        return true;
    }

    auto validate_matching_record_constructor_initializer(
        syntax::ExpressionSyntax const& initializer,
        syntax::TypeSyntax const& declared_type,
        std::string_view declared_context
    ) -> std::optional<bool> {
        auto resolved_declared_type = resolve_type_alias_target(declared_type);
        if (initializer.kind != syntax::ExpressionKind::call || !initializer.left ||
            initializer.left->kind != syntax::ExpressionKind::name ||
            !resolved_declared_type.has_value() ||
            initializer.left->text != resolved_declared_type->name) {
            return std::nullopt;
        }

        auto diagnostic_count_before_record = diagnostics_.entries().size();
        if (!validate_record_constructor_initializer(initializer, declared_type, declared_context)) {
            return std::nullopt;
        }

        return diagnostics_.entries().size() != diagnostic_count_before_record;
    }

    auto validate_record_constructor_expression(syntax::ExpressionSyntax const& expression) -> bool {
        if (expression.kind != syntax::ExpressionKind::call || !expression.left ||
            expression.left->kind != syntax::ExpressionKind::name) {
            return false;
        }

        auto imported_record = std::ranges::find_if(
            options_.imported_record_declarations,
            [&](syntax::RecordSyntax const& record) {
                return record.name == expression.left->text;
            }
        );
        if (imported_record != options_.imported_record_declarations.end()) {
            diagnostics_.error(
                expression.line,
                "imported record constructor '" + expression.left->text +
                    "' is unavailable from package interface metadata"
            );
            return true;
        }

        auto const* record = find_record_declaration_by_name(expression.left->text);
        if (record == nullptr) {
            return false;
        }

        auto record_type_name = find_record_constructor_type_name(expression);
        auto record_type = parse_rendered_type_name(record_type_name);
        if (record_type.has_value() && !record->generic_parameters.empty() &&
            contains_generic_parameter(*record_type, record->generic_parameters)) {
            return true;
        }

        return validate_record_constructor_initializer(
            expression,
            record_type.value_or(record_type_for_declaration(*record)),
            "expression"
        );
    }

    auto validate_choice_constructor_expression(
        syntax::ExpressionSyntax const& expression,
        std::string const& expected_type_name
    ) -> bool {
        auto expected_type = parse_rendered_type_name(expected_type_name);
        if (!expected_type.has_value() || !is_choice_type(*expected_type)) {
            return false;
        }
        if (expression.kind == syntax::ExpressionKind::call &&
            expression.left != nullptr &&
            expression.left->kind == syntax::ExpressionKind::name &&
            find_callable_return_type_name(expression.left->text, expression.arguments) == expected_type_name) {
            return false;
        }

        return validate_constant_choice_constructor_initializer(expression, *expected_type);
    }

    auto validate_constant_array_literal_initializer(
        syntax::ExpressionSyntax const& initializer,
        syntax::TypeSyntax const& declared_type
    ) -> bool {
        auto resolved_declared_type = resolve_type_alias_target(declared_type);
        if (initializer.kind != syntax::ExpressionKind::array_literal ||
            !resolved_declared_type.has_value() || resolved_declared_type->name != "Array" ||
            resolved_declared_type->generic_arguments.size() != 2) {
            return false;
        }

        auto const& declared_element_type = resolved_declared_type->generic_arguments.front();
        auto const& declared_length_type = resolved_declared_type->generic_arguments[1];
        auto actual_length = initializer.arguments.size();
        if (declared_length_type.name != std::to_string(actual_length)) {
            diagnostics_.error(
                initializer.line,
                "constant array initializer length " + std::to_string(actual_length) +
                    " does not match declared length " + declared_length_type.name
            );
            return true;
        }

        auto declared_element_type_name = render_type_name(declared_element_type);
        for (auto const& element : initializer.arguments) {
            auto diagnostic_count_before_nested_array = diagnostics_.entries().size();
            if (validate_constant_array_literal_initializer(element, declared_element_type)) {
                if (diagnostics_.entries().size() != diagnostic_count_before_nested_array) {
                    return true;
                }
                continue;
            }

            auto record_result =
                validate_matching_record_constructor_initializer(element, declared_element_type, "array element");
            if (record_result.has_value()) {
                if (*record_result) {
                    return true;
                }
                continue;
            }

            auto diagnostic_count_before_choice = diagnostics_.entries().size();
            if (validate_constant_choice_constructor_initializer(element, declared_element_type)) {
                if (diagnostics_.entries().size() != diagnostic_count_before_choice) {
                    return true;
                }
                continue;
            }

            if (element.kind == syntax::ExpressionKind::ternary) {
                auto diagnostic_count_before_typed = diagnostics_.entries().size();
                validate_typed_expression_compatibility(
                    element,
                    declared_element_type_name,
                    element.line,
                    "array element"
                );
                if (diagnostics_.entries().size() != diagnostic_count_before_typed) {
                    return true;
                }
            }

            auto element_type_name = infer_expression_type_name(element);
            if (!is_constant_initializer_type_compatible(element, element_type_name, declared_element_type_name)) {
                diagnostics_.error(
                    element.line,
                    "constant array initializer element type '" + element_type_name +
                        "' does not match declared element type '" + declared_element_type_name + "'"
                );
                return true;
            }
        }

        return true;
    }

    void analyze_constants() {
        auto const saved_analyzing_constant_initializer = analyzing_constant_initializer_;
        analyzing_constant_initializer_ = true;
        for (auto const& constant : module_.constants) {
            auto declared_type_name = render_type_name(constant.type);
            auto saved_expected_pointer_type_name = expected_pointer_type_name_;
            auto pointer_typed_constant = is_pointer_type(constant.type);
            auto pointer_constant_constructor =
                pointer_typed_constant && is_pointer_constructor_call(constant.initializer);
            if (pointer_typed_constant) {
                expected_pointer_type_name_ = declared_type_name;
            }

            if (validate_constant_initializer_runtime_restrictions(
                    constant.initializer,
                    pointer_constant_constructor
                )) {
                expected_pointer_type_name_ = saved_expected_pointer_type_name;
                continue;
            }

            if (pointer_constant_constructor) {
                validate_pointer_constructor_operands(constant.initializer);
                for (auto const& argument : constant.initializer.arguments) {
                    analyze_expression(argument, false);
                }
                validate_constant_initializer_references(constant.initializer);
                expected_pointer_type_name_ = saved_expected_pointer_type_name;
                continue;
            }

            if (validate_constant_choice_constructor_initializer(constant.initializer, constant.type)) {
                analyze_expression(constant.initializer, false);
                if (constant.initializer.kind != syntax::ExpressionKind::name) {
                    validate_constant_initializer_references(constant.initializer);
                }
                expected_pointer_type_name_ = saved_expected_pointer_type_name;
                continue;
            }

            if (validate_record_constructor_initializer(constant.initializer, constant.type, "constant")) {
                validate_constant_initializer_references(constant.initializer);
                expected_pointer_type_name_ = saved_expected_pointer_type_name;
                continue;
            }

            analyze_expression(constant.initializer, false);
            validate_constant_initializer_references(constant.initializer);
            auto read_result_type_mismatch = validate_read_result_type(
                constant.initializer,
                declared_type_name,
                constant.initializer.line,
                "constant"
            );
            if (pointer_typed_constant && !read_result_type_mismatch) {
                validate_pointer_typed_expression(
                    constant.initializer,
                    constant.initializer.line,
                    "pointer-typed constant initializer"
                );
                expected_pointer_type_name_ = saved_expected_pointer_type_name;
                continue;
            }
            if (is_address_type(constant.type) && !read_result_type_mismatch) {
                validate_address_typed_expression(
                    constant.initializer,
                    constant.initializer.line,
                    "address-typed constant initializer",
                    true
                );
                expected_pointer_type_name_ = saved_expected_pointer_type_name;
                continue;
            }

            if (validate_constant_array_literal_initializer(constant.initializer, constant.type)) {
                expected_pointer_type_name_ = saved_expected_pointer_type_name;
                continue;
            }

            auto initializer_type_name = infer_expression_type_name(constant.initializer);
            if (!is_constant_initializer_type_compatible(
                    constant.initializer,
                    initializer_type_name,
                    declared_type_name
                )) {
                diagnostics_.error(
                    constant.initializer.line,
                    "constant initializer type '" + initializer_type_name +
                        "' does not match declared constant type '" + declared_type_name + "'"
                );
            }
            expected_pointer_type_name_ = saved_expected_pointer_type_name;
        }
        analyzing_constant_initializer_ = saved_analyzing_constant_initializer;
    }

    void analyze_function(
        syntax::FunctionSyntax const& function,
        std::string receiver_type_name = {},
        std::unordered_set<std::string> enclosing_generic_scope = {}
    ) {
        auto saved_receiver_context_active = receiver_context_active_;
        auto saved_unsafe_context_active = unsafe_context_active_;
        auto saved_current_function_returns_pointer = current_function_returns_pointer_;
        auto saved_current_function_returns_address = current_function_returns_address_;
        auto saved_current_function_return_type_name = current_function_return_type_name_;
        auto saved_current_function_parameters = current_function_parameters_;
        auto saved_current_generic_scope = current_generic_scope_;
        receiver_context_active_ = !receiver_type_name.empty();
        unsafe_context_active_ = function.is_unsafe;
        current_function_returns_pointer_ = is_pointer_type(function.return_type);
        current_function_returns_address_ = is_address_type(function.return_type);
        current_function_return_type_name_ = render_type_name(function.return_type);
        current_function_parameters_ = &function.parameters;
        current_generic_scope_ = std::move(enclosing_generic_scope);
        current_generic_scope_.insert(function.generic_parameters.begin(), function.generic_parameters.end());

        scope_stack_.clear();
        transferable_constraint_types_.clear();
        shareable_constraint_types_.clear();
        for (auto const& constraint : function.where_constraints) {
            for (auto const& requirement : constraint.requirements) {
                if (requirement.name == "Transferable") {
                    transferable_constraint_types_.push_back(constraint.parameter_name);
                }
                if (requirement.name == "Shareable") {
                    shareable_constraint_types_.push_back(constraint.parameter_name);
                }
            }
        }
        push_scope();
        for (auto const& parameter : function.parameters) {
            if (parameter.name == "this" && receiver_type_name.empty()) {
                diagnostics_.error(function.line, "receiver parameter 'this' is only valid in implements or extend methods");
            } else if (parameter.name == "this" && !is_receiver_self_type_name(parameter.type.name)) {
                diagnostics_.error(
                    function.line,
                    "receiver parameter 'this' must use This, shared This, or exclusive This"
                );
            }
            declare_binding(
                parameter.name,
                parameter.name == "this" && !receiver_type_name.empty() ? receiver_type_name
                                                                        : render_type_name(parameter.type),
                false,
                parameter.name == "this",
                true,
                ValueOriginKind::none,
                function.line
            );
        }

        auto final_statement_index =
            function.body_statements.empty() ? std::optional<std::size_t> {} : function.body_statements.size() - 1;
        for (auto index = std::size_t {0}; index < function.body_statements.size(); ++index) {
            auto const& statement = function.body_statements[index];
            if (final_statement_index.has_value() && index == *final_statement_index) {
                analyze_final_statement(statement, function.is_async);
                validate_function_final_value(statement);
                continue;
            }

            analyze_statement(statement, function.is_async);
        }

        pop_scope();
        receiver_context_active_ = saved_receiver_context_active;
        unsafe_context_active_ = saved_unsafe_context_active;
        current_function_returns_pointer_ = saved_current_function_returns_pointer;
        current_function_returns_address_ = saved_current_function_returns_address;
        current_function_return_type_name_ = saved_current_function_return_type_name;
        current_function_parameters_ = saved_current_function_parameters;
        current_generic_scope_ = std::move(saved_current_generic_scope);
    }

    auto statement_produces_function_value(syntax::StatementSyntax const& statement) const -> bool {
        if (statement.kind == syntax::StatementKind::expression_statement) {
            return true;
        }

        if (statement.kind == syntax::StatementKind::return_statement) {
            return true;
        }

        if (statement.kind == syntax::StatementKind::recur_statement) {
            return true;
        }

        if (statement.kind == syntax::StatementKind::unsafe_statement) {
            return statement_block_produces_function_value(statement.nested_statements);
        }

        if (statement.kind == syntax::StatementKind::if_statement) {
            return !statement.alternate_statements.empty() &&
                   statement_block_produces_function_value(statement.nested_statements) &&
                   statement_block_produces_function_value(statement.alternate_statements);
        }

        if (statement.kind == syntax::StatementKind::switch_statement) {
            return !statement.switch_cases.empty() &&
                   std::all_of(
                       statement.switch_cases.begin(),
                       statement.switch_cases.end(),
                       [this](syntax::SwitchCaseSyntax const& switch_case) {
                           return switch_case_statement_block_produces_function_value(switch_case.statements);
                       }
                   );
        }

        return false;
    }

    auto statement_block_produces_function_value(std::vector<syntax::StatementSyntax> const& statements) const -> bool {
        return !statements.empty() && statement_produces_function_value(statements.back());
    }

    auto switch_case_statement_block_produces_function_value(
        std::vector<std::unique_ptr<syntax::StatementSyntax>> const& statements
    ) const -> bool {
        return !statements.empty() && statement_produces_function_value(*statements.back());
    }

    void validate_function_final_value(syntax::StatementSyntax const& statement) {
        if (current_function_return_type_name_ == "Unit") {
            return;
        }

        if (statement_produces_function_value(statement)) {
            return;
        }

        if (statement.kind == syntax::StatementKind::repeat_statement) {
            return;
        }

        diagnostics_.error(
            statement.line,
            "function body must end with an expression statement, value return, or total final-expression container"
        );
    }

    void analyze_final_statement(syntax::StatementSyntax const& statement, bool in_async_function) {
        if (statement.kind == syntax::StatementKind::recur_statement) {
            analyze_recur_statement(statement, in_async_function);
            return;
        }

        if (statement.kind == syntax::StatementKind::expression_statement) {
            analyze_final_expression_statement(statement, in_async_function);
            return;
        }

        if (statement.kind == syntax::StatementKind::if_statement && !statement.alternate_statements.empty()) {
            analyze_final_if_statement(statement, in_async_function);
            return;
        }

        if (statement.kind == syntax::StatementKind::switch_statement) {
            analyze_switch_statement(statement, in_async_function, true);
            return;
        }

        if (statement.kind == syntax::StatementKind::unsafe_statement) {
            analyze_unsafe_statement(statement, in_async_function, true);
            return;
        }

        analyze_statement(statement, in_async_function);
    }

    void analyze_recur_statement(
        syntax::StatementSyntax const& statement,
        bool in_async_function
    ) {
        if (current_function_parameters_ == nullptr) {
            diagnostics_.error(statement.line, "recur statement requires an enclosing function");
            return;
        }
        if (statement.arguments.size() != current_function_parameters_->size()) {
            diagnostics_.error(
                statement.line,
                "recur argument count does not match the enclosing function parameter count"
            );
        }

        auto const count = std::min(statement.arguments.size(), current_function_parameters_->size());
        for (auto index = std::size_t {0}; index < statement.arguments.size(); ++index) {
            auto const& argument = statement.arguments[index];
            analyze_expression(argument, in_async_function);
            if (index < count) {
                validate_typed_expression_compatibility(
                    argument,
                    render_type_name((*current_function_parameters_)[index].type),
                    statement.line,
                    "recur argument"
                );
            }
        }
    }

    void analyze_final_expression_statement(syntax::StatementSyntax const& statement, bool in_async_function) {
        auto saved_expected_pointer_type_name = expected_pointer_type_name_;
        if (current_function_returns_pointer_) {
            expected_pointer_type_name_ = current_function_return_type_name_;
        }
        analyze_expression(statement.expression, in_async_function);
        validate_return_position_expression(statement.expression, statement.line, "final expression");
        expected_pointer_type_name_ = saved_expected_pointer_type_name;
    }

    void analyze_statement_block(
        std::vector<syntax::StatementSyntax> const& statements,
        bool in_async_function,
        bool allow_final_expression
    ) {
        auto final_statement_index =
            allow_final_expression && !statements.empty() ? std::optional<std::size_t> {statements.size() - 1}
                                                          : std::optional<std::size_t> {};
        for (auto index = std::size_t {0}; index < statements.size(); ++index) {
            auto const& nested_statement = statements[index];
            if (final_statement_index.has_value() && index == *final_statement_index) {
                analyze_final_statement(nested_statement, in_async_function);
                continue;
            }
            analyze_statement(nested_statement, in_async_function);
        }
    }

    void analyze_switch_case_statement_block(
        std::vector<std::unique_ptr<syntax::StatementSyntax>> const& statements,
        bool in_async_function,
        bool allow_final_expression
    ) {
        auto final_statement_index =
            allow_final_expression && !statements.empty() ? std::optional<std::size_t> {statements.size() - 1}
                                                          : std::optional<std::size_t> {};
        for (auto index = std::size_t {0}; index < statements.size(); ++index) {
            auto const& nested_statement = *statements[index];
            if (final_statement_index.has_value() && index == *final_statement_index) {
                analyze_final_statement(nested_statement, in_async_function);
                continue;
            }
            analyze_statement(nested_statement, in_async_function);
        }
    }

    void analyze_final_if_statement(syntax::StatementSyntax const& statement, bool in_async_function) {
        analyze_expression(statement.expression, in_async_function);
        validate_boolean_condition(statement, "if");

        auto baseline_scope = snapshot_scope_stack();
        std::vector<ScopeSnapshot> branch_results;

        restore_scope_stack(baseline_scope);
        push_scope();
        analyze_statement_block(statement.nested_statements, in_async_function, true);
        pop_scope();
        branch_results.push_back(snapshot_scope_stack());

        restore_scope_stack(baseline_scope);
        push_scope();
        analyze_statement_block(statement.alternate_statements, in_async_function, true);
        pop_scope();
        branch_results.push_back(snapshot_scope_stack());

        restore_scope_stack(merge_scope_snapshots(branch_results));
    }

    void analyze_unsafe_statement(
        syntax::StatementSyntax const& statement,
        bool in_async_function,
        bool allow_final_expression
    ) {
        auto saved_unsafe_context_active = unsafe_context_active_;
        unsafe_context_active_ = true;
        push_scope();
        analyze_statement_block(statement.nested_statements, in_async_function, allow_final_expression);
        pop_scope();
        unsafe_context_active_ = saved_unsafe_context_active;
    }

    void analyze_switch_statement(
        syntax::StatementSyntax const& statement,
        bool in_async_function,
        bool allow_final_expression
    ) {
        auto baseline_scope = snapshot_scope_stack();
        std::vector<ScopeSnapshot> case_results;
        auto has_default_case = false;
        auto saw_value_pattern = false;
        auto saw_constructor_pattern = false;
        auto saw_semantic_default = false;
        auto switch_patterns_valid = true;
        auto saw_true_value_pattern = false;
        auto saw_false_value_pattern = false;
        std::unordered_set<std::string> seen_literal_value_patterns;
        std::unordered_set<std::string> seen_zero_payload_choice_variants;
        std::vector<PayloadConstructorPatternKey> seen_simple_payload_choice_patterns;
        SwitchChoiceCoverage choice_coverage;
        std::optional<syntax::TypeSyntax> switch_subject_type;
        auto switch_subject_type_name = infer_expression_type_name(statement.expression);
        auto resolved_switch_subject_type_name = resolve_type_alias_target_name(switch_subject_type_name);
        if (!switch_subject_type_name.empty()) {
            switch_subject_type = parse_rendered_type_name(switch_subject_type_name);
            if (switch_subject_type.has_value()) {
                auto zero_payload_choice_variants = zero_payload_choice_variant_names_if_enum_like(*switch_subject_type);
                if (zero_payload_choice_variants.has_value()) {
                    choice_coverage.set_zero_payload_variants(*zero_payload_choice_variants);
                }
                auto payload_bearing_choice_variants = choice_variant_names_if_payload_bearing(*switch_subject_type);
                if (payload_bearing_choice_variants.has_value()) {
                    choice_coverage.set_payload_bearing_variants(*payload_bearing_choice_variants);
                }
            }
        }

        for (std::size_t case_index = 0; case_index < statement.switch_cases.size(); ++case_index) {
            auto const& switch_case = statement.switch_cases[case_index];
            auto valid_pattern = true;

            if (switch_case.is_default) {
                if (saw_semantic_default) {
                    diagnostics_.error(switch_case_line(switch_case), "switch statement may only contain one default case");
                    valid_pattern = false;
                }

                if (case_index + 1 != statement.switch_cases.size()) {
                    diagnostics_.error(switch_case_line(switch_case), "switch default case must be the final case");
                    valid_pattern = false;
                }

                if (switch_patterns_valid && resolved_switch_subject_type_name == "Bool" && saw_true_value_pattern &&
                    saw_false_value_pattern) {
                    diagnostics_.error(
                        switch_case_line(switch_case),
                        "switch default case is redundant after true and false value patterns"
                    );
                    valid_pattern = false;
                }

                if (switch_patterns_valid && choice_coverage.all_zero_payload_variants_covered()) {
                    diagnostics_.error(
                        switch_case_line(switch_case),
                        "switch default case is redundant after all zero-payload choice variants are covered"
                    );
                    valid_pattern = false;
                }

                if (switch_patterns_valid && choice_coverage.all_payload_bearing_variants_covered()) {
                    diagnostics_.error(
                        switch_case_line(switch_case),
                        "switch default case is redundant after all choice variants are covered"
                    );
                    valid_pattern = false;
                }

                saw_semantic_default = true;
            }

            if (!switch_case.is_default) {
                auto pattern_kind = classify_switch_pattern_kind(switch_case.pattern);
                if (pattern_kind == SwitchPatternKind::value) {
                    saw_value_pattern = true;
                    if (switch_case.pattern.kind == syntax::ExpressionKind::boolean_literal) {
                        saw_true_value_pattern = saw_true_value_pattern || switch_case.pattern.text == "true";
                        saw_false_value_pattern = saw_false_value_pattern || switch_case.pattern.text == "false";
                    }
                    auto literal_key = switch_literal_pattern_key(switch_case.pattern);
                    if (literal_key.has_value() && !seen_literal_value_patterns.insert(*literal_key).second) {
                        diagnostics_.error(
                            switch_case.pattern.line,
                            "switch value pattern '" + render_switch_literal_pattern(switch_case.pattern) +
                                "' is duplicated"
                        );
                        valid_pattern = false;
                    }
                } else if (pattern_kind == SwitchPatternKind::constructor) {
                    saw_constructor_pattern = true;
                    if (switch_case.pattern.kind == syntax::ExpressionKind::name &&
                        choice_coverage.is_zero_payload_variant(switch_case.pattern.text)) {
                        if (!seen_zero_payload_choice_variants.insert(switch_case.pattern.text).second) {
                            diagnostics_.error(
                                switch_case.pattern.line,
                                "switch constructor pattern '" + switch_case.pattern.text + "' is duplicated"
                            );
                            valid_pattern = false;
                        }
                        choice_coverage.cover_zero_payload_variant(switch_case.pattern.text);
                    }
                    if (switch_case.pattern.kind == syntax::ExpressionKind::name && switch_subject_type.has_value() &&
                        choice_coverage.tracks_payload_bearing_variant(switch_case.pattern.text) &&
                        is_zero_payload_constructor_pattern(switch_case.pattern.text, *switch_subject_type)) {
                        choice_coverage.cover_payload_bearing_variant(switch_case.pattern.text);
                    }

                    auto constructor_key = simple_payload_constructor_pattern_key(switch_case.pattern, switch_subject_type);
                    if (constructor_key.has_value()) {
                        for (auto const& seen_constructor_key : seen_simple_payload_choice_patterns) {
                            if (payload_constructor_patterns_overlap(seen_constructor_key, *constructor_key)) {
                                diagnostics_.error(
                                    switch_case.pattern.line,
                                    "switch constructor pattern '" + switch_case.pattern.left->text +
                                        "(...)' is duplicated"
                                );
                                valid_pattern = false;
                                break;
                            }
                        }
                        seen_simple_payload_choice_patterns.push_back(*constructor_key);
                    }

                    auto fully_covered_variant =
                        fully_covering_choice_constructor_pattern_variant_name(switch_case.pattern, switch_subject_type);
                    if (fully_covered_variant.has_value() &&
                        choice_coverage.tracks_payload_bearing_variant(*fully_covered_variant)) {
                        choice_coverage.cover_payload_bearing_variant(*fully_covered_variant);
                    }
                }
            }

            if (!switch_case.is_default && saw_value_pattern && saw_constructor_pattern) {
                diagnostics_.error(switch_case.pattern.line, "switch cannot mix value patterns with constructor patterns");
                case_results.push_back(baseline_scope);
                has_default_case = has_default_case || switch_case.is_default;
                continue;
            }

            valid_pattern =
                analyze_switch_pattern(switch_case.pattern, in_async_function, switch_subject_type) && valid_pattern;
            restore_scope_stack(baseline_scope);
            push_scope();
            if (!switch_case.is_default && valid_pattern) {
                std::unordered_set<std::string> bound_names;
                valid_pattern =
                    declare_switch_pattern_bindings(switch_case.pattern, switch_subject_type, false, bound_names) &&
                    valid_pattern;
            }
            switch_patterns_valid = switch_patterns_valid && valid_pattern;
            if (valid_pattern) {
                analyze_switch_case_statement_block(switch_case.statements, in_async_function, allow_final_expression);
            }
            pop_scope();
            case_results.push_back(snapshot_scope_stack());
            has_default_case = has_default_case || switch_case.is_default;
        }

        if (switch_patterns_valid && !has_default_case && !saw_value_pattern) {
            auto missing_variant = choice_coverage.first_missing_zero_payload_variant();
            if (missing_variant.has_value()) {
                diagnostics_.error(statement.line, "switch is missing zero-payload choice variant '" + *missing_variant + "'");
            }
        }

        if (switch_patterns_valid && !has_default_case && !saw_value_pattern) {
            auto missing_variant = choice_coverage.first_missing_payload_bearing_variant();
            if (missing_variant.has_value()) {
                diagnostics_.error(statement.line, "switch is missing choice variant '" + *missing_variant + "'");
            }
        }

        if (switch_patterns_valid && !has_default_case && !saw_constructor_pattern &&
            resolved_switch_subject_type_name == "Bool" && saw_true_value_pattern != saw_false_value_pattern) {
            diagnostics_.error(
                statement.line,
                std::string("switch is missing boolean value pattern '") + (saw_true_value_pattern ? "false" : "true") +
                    "'"
            );
        }

        if (!has_default_case) {
            case_results.push_back(baseline_scope);
        }

        restore_scope_stack(merge_scope_snapshots(case_results));
    }

    void validate_return_position_expression(
        syntax::ExpressionSyntax const& expression,
        std::size_t line,
        std::string_view ordinary_context_description
    ) {
        if (is_empty_expression(expression)) {
            if (current_function_return_type_name_ != "Unit") {
                diagnostics_.error(
                    line,
                    "return statement must return a value for declared type '" + current_function_return_type_name_ + "'"
                );
            }
            return;
        }

        validate_return_expression(expression, line);
        auto read_result_type_mismatch = validate_read_result_type(
            expression,
            current_function_return_type_name_,
            line,
            "function return"
        );
        if (current_function_returns_pointer_ && !read_result_type_mismatch) {
            validate_pointer_typed_expression(
                expression,
                line,
                "pointer-returning function"
            );
        }
        if (current_function_returns_address_ && !read_result_type_mismatch) {
            validate_address_typed_expression(
                expression,
                line,
                "address-returning function"
            );
        }
        if (!read_result_type_mismatch) {
            validate_typed_expression_compatibility(
                expression,
                current_function_return_type_name_,
                line,
                ordinary_context_description
            );
        }
    }

    void validate_concurrency_return_expression(
        syntax::StatementSyntax const& statement,
        std::string const& result_type_name,
        std::string_view expression_name
    ) {
        auto const& expression = statement.expression;
        if (is_empty_expression(expression)) {
            if (result_type_name != "Unit") {
                diagnostics_.error(
                    statement.line,
                    std::string(expression_name) +
                        " return statement must return a value for result type '" + result_type_name + "'"
                );
            }
            return;
        }

        validate_return_expression(expression, statement.line);
        auto result_description = std::string(expression_name) + " result";
        auto read_result_type_mismatch = validate_read_result_type(
            expression,
            result_type_name,
            statement.line,
            result_description
        );
        if (is_pointer_type_name(result_type_name) && !read_result_type_mismatch) {
            validate_pointer_typed_expression(
                expression,
                statement.line,
                std::string(expression_name) + " pointer result"
            );
        }
        if (is_address_type_name(result_type_name) && !read_result_type_mismatch) {
            validate_address_typed_expression(
                expression,
                statement.line,
                std::string(expression_name) + " address result"
            );
        }
        if (!read_result_type_mismatch) {
            validate_typed_expression_compatibility(
                expression,
                result_type_name,
                statement.line,
                std::string(expression_name) + " return expression",
                std::string(expression_name) + " result type"
            );
        }
    }

    void validate_boolean_condition(
        syntax::StatementSyntax const& statement,
        std::string_view statement_name
    ) {
        auto condition_type_name = infer_expression_type_name(statement.expression);
        if (condition_type_name.empty()) {
            return;
        }
        auto resolved_condition_type_name = resolve_type_alias_target_name(condition_type_name);
        if (!resolved_condition_type_name.has_value() || *resolved_condition_type_name == "Bool") {
            return;
        }
        diagnostics_.error(
            statement.expression.line,
            std::string(statement_name) + " condition type '" + condition_type_name + "' must resolve to 'Bool'"
        );
    }

    void analyze_statement(syntax::StatementSyntax const& statement, bool in_async_function) {
        if (statement.kind == syntax::StatementKind::recur_statement) {
            diagnostics_.error(statement.line, "recur statement is only valid in tail position");
            for (auto const& argument : statement.arguments) {
                analyze_expression(argument, in_async_function);
            }
            return;
        }

        if (statement.kind == syntax::StatementKind::let_binding || statement.kind == syntax::StatementKind::var_binding) {
            if (!statement.annotated_type.name.empty()) {
                auto binding_kind =
                    statement.kind == syntax::StatementKind::let_binding ? std::string {"let"} : std::string {"var"};
                validate_declared_type_reference(
                    statement.annotated_type,
                    current_generic_scope_,
                    receiver_context_active_,
                    statement.line,
                    binding_kind + " binding '" + statement.name + "' annotation"
                );
            }
            auto saved_expected_pointer_type_name = expected_pointer_type_name_;
            if (!statement.annotated_type.name.empty() && is_pointer_type(statement.annotated_type)) {
                expected_pointer_type_name_ = render_type_name(statement.annotated_type);
            }
            analyze_expression(statement.expression, in_async_function);
            auto type_name = !statement.annotated_type.name.empty()
                                 ? render_type_name(statement.annotated_type)
                                 : infer_expression_type_name(statement.expression);
            if (statement.annotated_type.name.empty() && type_name.empty()) {
                auto constructor_name = unresolved_choice_constructor_name(statement.expression);
                if (!constructor_name.empty()) {
                    diagnostics_.error(
                        statement.expression.line,
                        "choice constructor '" + constructor_name + "' requires an expected choice type"
                    );
                }
            }
            if (!statement.annotated_type.name.empty()) {
                auto read_result_type_mismatch = validate_read_result_type(
                    statement.expression,
                    render_type_name(statement.annotated_type),
                    statement.line,
                    "binding"
                );
                if (is_pointer_type(statement.annotated_type) && !read_result_type_mismatch) {
                    validate_pointer_typed_expression(
                        statement.expression,
                        statement.line,
                        "pointer-typed binding initializer"
                    );
                }
                if (is_address_type(statement.annotated_type) && !read_result_type_mismatch) {
                    validate_address_typed_expression(
                        statement.expression,
                        statement.line,
                        "address-typed binding initializer"
                    );
                }
                if (!read_result_type_mismatch) {
                    validate_typed_expression_compatibility(
                        statement.expression,
                        render_type_name(statement.annotated_type),
                        statement.line,
                        "binding initializer"
                    );
                }
            }
            // Resolve before declaration so a shadowing initializer sees the outer binding.
            auto index_value = statement.kind == syntax::StatementKind::let_binding
                ? known_index_value(statement.expression, type_name) : std::nullopt;
            declare_binding(
                statement.name,
                type_name,
                statement.kind == syntax::StatementKind::var_binding,
                false,
                false,
                infer_expression_value_origin(statement.expression),
                statement.line,
                index_value
            );
            expected_pointer_type_name_ = saved_expected_pointer_type_name;
            return;
        }

        if (statement.kind == syntax::StatementKind::assignment_statement) {
            analyze_expression(statement.assignment_target, in_async_function, true, ItemUse::write);

            auto assignment_target_is_writable = true;
            if (statement.assignment_target.kind == syntax::ExpressionKind::name) {
                auto const* binding = find_binding(statement.assignment_target.text);
                if (binding && (!binding->borrowed_iteration_sources.empty() ||
                                binding->value_origin == ValueOriginKind::borrowed_iteration_item)) {
                    assignment_target_is_writable = false;
                } else if (binding != nullptr && !binding->mutable_binding) {
                    diagnostics_.error(
                        statement.line,
                        "assignment target '" + statement.assignment_target.text +
                            "' is not a reassignable local binding"
                    );
                    assignment_target_is_writable = false;
                }
            } else {
                auto const* root = &statement.assignment_target;
                while ((root->kind == syntax::ExpressionKind::member_access ||
                        root->kind == syntax::ExpressionKind::index_access) &&
                       root->left) {
                    root = root->left.get();
                }

                if (root->kind == syntax::ExpressionKind::name) {
                    auto const* binding = find_binding(root->text);
                    if (binding != nullptr) {
                        auto access_type_name = binding->type_name;
                        if (binding->parameter_binding && current_function_parameters_ != nullptr) {
                            for (auto const& parameter : *current_function_parameters_) {
                                if (parameter.name == binding->name) {
                                    access_type_name = render_type_name(parameter.type);
                                    break;
                                }
                            }
                        }

                        if (access_type_name.rfind("shared.", 0) == 0) {
                            diagnostics_.error(
                                statement.line,
                                "assignment target root '" + root->text +
                                    "' has read-only shared access"
                            );
                            assignment_target_is_writable = false;
                        } else if (binding->module_constant) {
                            diagnostics_.error(
                                statement.line,
                                "assignment target root '" + root->text +
                                    "' is not writable storage"
                            );
                            assignment_target_is_writable = false;
                        }
                    }
                }
            }

            auto target_type_name = infer_expression_type_name(statement.assignment_target);
            auto saved_expected_pointer_type_name = expected_pointer_type_name_;
            if (is_pointer_type_name(target_type_name)) {
                expected_pointer_type_name_ = target_type_name;
            }
            analyze_expression(statement.expression, in_async_function);
            auto expression_value_origin = infer_expression_value_origin(statement.expression);
            auto assignment_type_mismatch = false;
            if (assignment_target_is_writable && statement.assignment_operator != "=") {
                auto value_type_name = infer_expression_type_name(statement.expression);
                auto resolved_target_type_name = resolve_type_alias_target_name(target_type_name);
                auto resolved_value_type_name = resolve_type_alias_target_name(value_type_name);
                if (!target_type_name.empty() && !value_type_name.empty() &&
                    resolved_target_type_name.has_value() && resolved_value_type_name.has_value()) {
                    auto parsed_target_type = parse_rendered_type_name(*resolved_target_type_name);
                    auto parsed_value_type = parse_rendered_type_name(*resolved_value_type_name);
                    auto const has_concrete_operand_types =
                        parsed_target_type.has_value() && parsed_value_type.has_value() &&
                        !current_generic_scope_.contains(parsed_target_type->name) &&
                        !current_generic_scope_.contains(parsed_value_type->name) &&
                        is_known_type_reference(
                            *parsed_target_type,
                            current_generic_scope_,
                            receiver_context_active_
                        ) &&
                        is_known_type_reference(
                            *parsed_value_type,
                            current_generic_scope_,
                            receiver_context_active_
                        );
                    if (has_concrete_operand_types) {
                        auto const is_float_compound_operator =
                            statement.assignment_operator == "+=" ||
                            statement.assignment_operator == "-=" ||
                            statement.assignment_operator == "*=" ||
                            statement.assignment_operator == "/=";
                        auto const has_float_operand =
                            is_float_type_name(*resolved_target_type_name) ||
                            is_float_type_name(*resolved_value_type_name);
                        if (is_float_compound_operator && has_float_operand) {
                            if (merge_compatible_float_type_names(
                                    target_type_name,
                                    value_type_name,
                                    false,
                                    statement.expression.kind == syntax::ExpressionKind::float_literal
                                ).empty()) {
                                diagnostics_.error(
                                    statement.line,
                                    "compound assignment operator '" + statement.assignment_operator +
                                        "' requires compatible Float operands, received '" +
                                        target_type_name + "' and '" + value_type_name + "'"
                                );
                                assignment_type_mismatch = true;
                            }
                        } else if (!is_integer_type_name(*resolved_target_type_name) ||
                                   !is_integer_type_name(*resolved_value_type_name)) {
                            auto const requirement = is_float_compound_operator
                                ? "integer or Float operands"
                                : "integer operands";
                            diagnostics_.error(
                                statement.line,
                                "compound assignment operator '" + statement.assignment_operator +
                                    "' requires " + requirement + ", received '" + target_type_name +
                                    "' and '" + value_type_name + "'"
                            );
                            assignment_type_mismatch = true;
                        } else if (merge_compatible_integer_type_names(
                                       target_type_name,
                                       value_type_name
                                   ).empty()) {
                            diagnostics_.error(
                                statement.line,
                                "compound assignment operator '" + statement.assignment_operator +
                                    "' requires compatible integer operands, received '" +
                                    target_type_name + "' and '" + value_type_name + "'"
                            );
                            assignment_type_mismatch = true;
                        }
                    }
                }
            }
            if (assignment_target_is_writable && statement.assignment_operator == "=" &&
                !is_async_boundary_value_origin(expression_value_origin) &&
                !assignment_type_mismatch) {
                auto read_result_type_mismatch = validate_read_result_type(
                    statement.expression,
                    target_type_name,
                    statement.line,
                    "assignment value"
                );
                if (is_pointer_type_name(target_type_name) && !read_result_type_mismatch) {
                    auto diagnostic_count_before_pointer = diagnostics_.entries().size();
                    validate_pointer_typed_expression(
                        statement.expression,
                        statement.line,
                        "pointer assignment value"
                    );
                    assignment_type_mismatch =
                        diagnostics_.entries().size() != diagnostic_count_before_pointer;
                }
                if (is_address_type_name(target_type_name) && !read_result_type_mismatch) {
                    auto diagnostic_count_before_address = diagnostics_.entries().size();
                    validate_address_typed_expression(
                        statement.expression,
                        statement.line,
                        "address assignment value"
                    );
                    assignment_type_mismatch =
                        assignment_type_mismatch ||
                        diagnostics_.entries().size() != diagnostic_count_before_address;
                }
                if (!read_result_type_mismatch && !assignment_type_mismatch) {
                    assignment_type_mismatch = validate_typed_expression_compatibility(
                        statement.expression,
                        target_type_name,
                        statement.line,
                        "assignment value"
                    );
                }
                assignment_type_mismatch = assignment_type_mismatch || read_result_type_mismatch;
            }

            if (assignment_target_is_writable && statement.assignment_operator == "=" &&
                statement.assignment_target.kind == syntax::ExpressionKind::name) {
                if (!assignment_type_mismatch) {
                    update_binding(
                        statement.assignment_target.text,
                        infer_expression_type_name(statement.expression),
                        expression_value_origin
                    );
                }
            }
            expected_pointer_type_name_ = saved_expected_pointer_type_name;
        }

        if (statement.kind == syntax::StatementKind::return_statement) {
            auto saved_expected_pointer_type_name = expected_pointer_type_name_;
            if (concurrency_return_contexts_.empty() && current_function_returns_pointer_) {
                expected_pointer_type_name_ = current_function_return_type_name_;
            }
            analyze_expression(statement.expression, in_async_function, true);
            if (concurrency_return_contexts_.empty()) {
                validate_return_position_expression(statement.expression, statement.line, "return expression");
            } else {
                concurrency_return_contexts_.back().statements.push_back(&statement);
            }
            expected_pointer_type_name_ = saved_expected_pointer_type_name;
        }

        if (statement.kind == syntax::StatementKind::break_statement) {
            if (loop_depth_ == 0) {
                diagnostics_.error(statement.line, "break statement is only valid inside loops");
            }
            return;
        }

        if (statement.kind == syntax::StatementKind::continue_statement) {
            if (loop_depth_ == 0) {
                diagnostics_.error(statement.line, "continue statement is only valid inside loops");
            }
            return;
        }

        if (statement.kind == syntax::StatementKind::for_statement) {
            auto const* root = &statement.expression;
            while ((root->kind == syntax::ExpressionKind::member_access ||
                    root->kind == syntax::ExpressionKind::index_access) && root->left) {
                root = root->left.get();
            }
            auto const named = root->kind == syntax::ExpressionKind::name;
            analyze_expression(statement.expression, in_async_function, false,
                               named ? ItemUse::iteration : ItemUse::value);
            auto iterable_type = resolve_type_alias_target_name(infer_expression_type_name(statement.expression));
            auto element_type = iterable_type ? container_element_type_name(*iterable_type) : std::string {};
            auto const borrowed = iterable_type && fixed_array_source_type(*iterable_type) &&
                is_source_declared_record_type_name(element_type) && contains_dynamic_array(element_type);
            if (!borrowed && !is_primitive_scalar_type_name(element_type)) {
                element_type.clear();
            }
            auto baseline_scope = snapshot_scope_stack();

            // The baseline preserves any outer borrow and restores it at the loop merge.
            if (borrowed && named) {
                if (auto* source = find_scoped_binding(root->text)) {
                    source->borrowed_iteration_sources.push_back(iteration_path(statement.expression));
                }
            }
            push_scope();
            declare_binding(statement.name, std::move(element_type), !borrowed, false, false,
                            borrowed ? ValueOriginKind::borrowed_iteration_item : ValueOriginKind::none,
                            statement.line);
            ++loop_depth_;
            for (auto const& nested_statement : statement.nested_statements) {
                analyze_statement(nested_statement, in_async_function);
            }
            --loop_depth_;
            pop_scope();

            restore_scope_stack(merge_scope_snapshots({baseline_scope, snapshot_scope_stack()}));
            return;
        }

        if (statement.kind != syntax::StatementKind::assignment_statement &&
            statement.kind != syntax::StatementKind::return_statement) {
            analyze_expression(statement.assignment_target, in_async_function);
            analyze_expression(statement.expression, in_async_function);
        }

        if (statement.kind == syntax::StatementKind::if_statement) {
            validate_boolean_condition(statement, "if");
            auto baseline_scope = snapshot_scope_stack();
            std::vector<ScopeSnapshot> branch_results;

            restore_scope_stack(baseline_scope);
            push_scope();
            for (auto const& nested_statement : statement.nested_statements) {
                analyze_statement(nested_statement, in_async_function);
            }
            pop_scope();
            branch_results.push_back(snapshot_scope_stack());

            if (!statement.alternate_statements.empty()) {
                restore_scope_stack(baseline_scope);
                push_scope();
                for (auto const& alternate_statement : statement.alternate_statements) {
                    analyze_statement(alternate_statement, in_async_function);
                }
                pop_scope();
                branch_results.push_back(snapshot_scope_stack());
            } else {
                branch_results.push_back(baseline_scope);
            }

            restore_scope_stack(merge_scope_snapshots(branch_results));
            return;
        }

        if (statement.kind == syntax::StatementKind::guard_statement) {
            validate_boolean_condition(statement, "guard");
            auto baseline_scope = snapshot_scope_stack();

            restore_scope_stack(baseline_scope);
            push_scope();
            for (auto const& nested_statement : statement.nested_statements) {
                analyze_statement(nested_statement, in_async_function);
            }
            pop_scope();

            restore_scope_stack(baseline_scope);
            return;
        }

        if (statement.kind == syntax::StatementKind::unsafe_statement) {
            analyze_unsafe_statement(statement, in_async_function, false);
            return;
        }

        if (statement.kind == syntax::StatementKind::switch_statement) {
            analyze_switch_statement(statement, in_async_function, false);
            return;
        }

        if (statement.kind == syntax::StatementKind::while_statement) {
            validate_boolean_condition(statement, "while");
            auto baseline_scope = snapshot_scope_stack();

            restore_scope_stack(baseline_scope);
            push_scope();
            ++loop_depth_;
            for (auto const& nested_statement : statement.nested_statements) {
                analyze_statement(nested_statement, in_async_function);
            }
            --loop_depth_;
            pop_scope();
            auto body_result = snapshot_scope_stack();

            restore_scope_stack(merge_scope_snapshots({baseline_scope, body_result}));
            return;
        }

        if (statement.kind == syntax::StatementKind::repeat_statement) {
            validate_boolean_condition(statement, "repeat while");
            auto baseline_scope = snapshot_scope_stack();

            restore_scope_stack(baseline_scope);
            push_scope();
            ++loop_depth_;
            for (auto const& nested_statement : statement.nested_statements) {
                analyze_statement(nested_statement, in_async_function);
            }
            --loop_depth_;
            pop_scope();
            auto body_result = snapshot_scope_stack();

            restore_scope_stack(body_result);
            return;
        }

        push_scope();
        for (auto const& nested_statement : statement.nested_statements) {
            analyze_statement(nested_statement, in_async_function);
        }
        pop_scope();

        push_scope();
        for (auto const& alternate_statement : statement.alternate_statements) {
            analyze_statement(alternate_statement, in_async_function);
        }
        pop_scope();
    }

    auto contains_dynamic_array(std::string const& type, unsigned depth = 0) const -> bool {
        if (depth > 16) {
            return true;
        }
        auto resolved = resolve_type_alias_target_name(type).value_or(type);
        if (source_type_base_name(resolved) == "DynamicArray") {
            return true;
        }
        if (auto array = fixed_array_source_type(resolved)) {
            return contains_dynamic_array(array->element_type_name, depth + 1);
        }
        auto record = parse_rendered_type_name(resolved);
        if (!record || !is_source_declared_record_type_name(resolved)) {
            return false;
        }
        for (auto const& field : record_field_signatures_) {
            std::unordered_map<std::string, syntax::TypeSyntax> bindings;
            if (match_generic_type_pattern(field.record_type, *record, field.generic_parameters, bindings) &&
                contains_dynamic_array(render_type_name(substitute_generic_type_bindings(field.field_type, bindings)),
                                       depth + 1)) {
                return true;
            }
        }
        return false;
    }

    enum class ItemUse { value, scalar_read, write, address, iteration };

    auto literal_index(syntax::ExpressionSyntax const& index) const -> std::optional<std::uint64_t> {
        auto text = normalized_integer_literal_text(index.text);
        auto digits = std::string_view {text};
        auto base = 10;
        if (digits.starts_with("0x") || digits.starts_with("0X")) {
            base = 16;
            digits.remove_prefix(2);
        } else if (digits.starts_with("0b") || digits.starts_with("0B")) {
            base = 2;
            digits.remove_prefix(2);
        }
        std::uint64_t value = 0;
        auto end = digits.data() + digits.size();
        auto result = std::from_chars(digits.data(), end, value, base);
        return result.ec == std::errc {} && result.ptr == end ? std::optional {value} : std::nullopt;
    }

    auto index_limit(std::string const& type) const -> std::optional<std::uint64_t> {
        auto resolved = resolve_type_alias_target_name(type);
        if (!resolved || !is_integer_type_name(*resolved) || *resolved == "Char") {
            return std::nullopt;
        }
        // Keep the proof within the nonnegative 64-bit index domain.
        auto const width = *resolved == "Byte" || resolved->ends_with("Int8") ? 8 :
                           resolved->ends_with("16") ? 16 : resolved->ends_with("32") ? 32 : 64;
        auto const bits = width - is_signed_integer_type_name(*resolved);
        return std::numeric_limits<std::uint64_t>::max() >> (64 - bits);
    }

    auto known_index_value(syntax::ExpressionSyntax const& expression, std::string const& type) const
        -> std::optional<std::uint64_t> {
        using Kind = syntax::ExpressionKind;
        auto bound = index_limit(type);
        if (!bound) {
            return std::nullopt;
        }
        auto value = std::optional<std::uint64_t> {};
        if (expression.kind == Kind::integer_literal) {
            value = literal_index(expression);
        } else if (expression.kind == Kind::name) {
            if (auto const* binding = find_binding(expression.text)) {
                value = binding->known_index;
            }
        } else if (expression.kind == Kind::cast && expression.left) {
            auto operand = known_index_value(*expression.left, infer_expression_type_name(*expression.left));
            auto target = index_limit(expression.text);
            if (operand && target && *operand <= *target) {
                value = operand;
            }
        } else if (expression.kind == Kind::binary && expression.left && expression.right) {
            // Do not prove disjointness through wrapping or narrowing arithmetic.
            auto arithmetic_bound = index_limit(infer_expression_type_name(expression));
            if (!arithmetic_bound) {
                return std::nullopt;
            }
            auto limit = std::min(*bound, *arithmetic_bound);
            auto left = known_index_value(*expression.left, type);
            auto right = known_index_value(*expression.right, type);
            if (!left || !right || *left > limit || *right > limit) {
                return std::nullopt;
            }
            if (expression.text == "+" && *left <= limit - *right) {
                value = *left + *right;
            } else if (expression.text == "-" && *left >= *right) {
                value = *left - *right;
            } else if (expression.text == "*" && (*right == 0 || *left <= limit / *right)) {
                value = *left * *right;
            }
        }
        return value && *value <= *bound ? value : std::nullopt;
    }

    auto iteration_index(syntax::ExpressionSyntax const& index) const -> std::string {
        auto value = index.kind == syntax::ExpressionKind::integer_literal
            ? literal_index(index) : known_index_value(index, infer_expression_type_name(index));
        return value ? std::to_string(*value) : std::string {};
    }

    auto iteration_path(syntax::ExpressionSyntax const& expression) const -> IterationPath {
        auto* node = &expression;
        IterationPath path;
        while (node->left) {
            if (node->kind == syntax::ExpressionKind::member_access) {
                path.push_back({SemanticAggregatePathSegmentKind::member, node->text});
            } else if (node->kind == syntax::ExpressionKind::index_access && node->arguments.size() == 1) {
                path.push_back({SemanticAggregatePathSegmentKind::index, iteration_index(node->arguments.front())});
            } else {
                break;
            }
            node = node->left.get();
        }
        std::ranges::reverse(path);
        return path;
    }

    static auto iteration_paths_overlap(IterationPath const& left, IterationPath const& right) -> bool {
        // Compare only the shared prefix. An unknown index may match any element.
        for (std::size_t i = 0; i < std::min(left.size(), right.size()); ++i) {
            if (left[i].kind != right[i].kind) {
                return true;
            }
            if (!left[i].name.empty() && !right[i].name.empty() && left[i].name != right[i].name) {
                return false;
            }
        }
        return true;
    }

    static auto iteration_source_name(std::string root, IterationPath const& path) -> std::string {
        for (auto const& segment : path) {
            if (segment.kind == SemanticAggregatePathSegmentKind::member) {
                root += "." + segment.name;
            } else {
                root += segment.name.empty() ? "[...]" : "[" + segment.name + "]";
            }
        }
        return root;
    }

    void analyze_expression(
        syntax::ExpressionSyntax const& expression,
        bool in_async_function,
        bool allow_thread_value_name = false,
        ItemUse use = ItemUse::value,
        syntax::ExpressionSyntax const* projection = nullptr
    ) {
        if (expression.kind == syntax::ExpressionKind::cast) {
            auto cast_target = parse_rendered_type_name(expression.text);
            if (cast_target.has_value()) {
                validate_declared_type_reference(
                    *cast_target,
                    current_generic_scope_,
                    receiver_context_active_,
                    expression.line,
                    "cast target"
                );
            }
        }

        if (expression.kind == syntax::ExpressionKind::call && expression.left &&
            expression.left->kind == syntax::ExpressionKind::name &&
            is_unsafe_intrinsic_name(expression.left->text) && !unsafe_context_active_) {
            diagnostics_.error(
                expression.line,
                "unsafe intrinsic '" + expression.left->text +
                    "' is only valid inside unsafe functions or unsafe blocks"
            );
        }

        if (is_pointer_constructor_call(expression) && !unsafe_context_active_) {
            diagnostics_.error(
                expression.line,
                "Pointer construction is only valid inside unsafe functions or unsafe blocks"
            );
        }

        validate_pointer_constructor_operands(expression);
        validate_index_access_operands(expression);
        validate_member_access_operand(expression);
        validate_scalar_operator_operands(expression);
        validate_record_constructor_expression(expression);
        validate_call_argument_types(expression);

        if (is_declared_unsafe_call(expression) && !unsafe_context_active_) {
            auto diagnostic_subject = std::string {"unsafe function"};
            auto callee_name = std::string {};
            if (expression.left->kind == syntax::ExpressionKind::name) {
                callee_name = expression.left->text;
            } else {
                diagnostic_subject = "unsafe method";
                callee_name = expression.left->text;
            }

            diagnostics_.error(
                expression.line,
                "call to " + diagnostic_subject + " '" + callee_name +
                    "' is only valid inside unsafe functions or unsafe blocks"
            );
        }

        validate_unsafe_intrinsic_operands(expression);

        if (expression.kind == syntax::ExpressionKind::name) {
            if (expression.text == "this" && !receiver_context_active_) {
                diagnostics_.error(expression.line, "receiver 'this' is only valid inside implements or extend methods");
            }
            auto const* binding = find_binding(expression.text);
            if (binding && (!binding->borrowed_iteration_sources.empty() ||
                            binding->value_origin == ValueOriginKind::borrowed_iteration_item)) {
                auto const capture = !capture_contexts_.empty() &&
                    binding->scope_depth < capture_contexts_.back().scope_depth;
                auto const path = projection ? iteration_path(*projection) : IterationPath {};
                auto const& sources = binding->borrowed_iteration_sources;
                auto source = std::ranges::find_if(sources, [&](auto const& active) {
                    return capture || iteration_paths_overlap(active, path);
                });
                if (source != sources.end() || binding->value_origin == ValueOriginKind::borrowed_iteration_item) {
                    auto item = source != sources.end()
                        ? "borrowed loop source '" + iteration_source_name(expression.text, *source) + "'"
                        : "borrowed loop item '" + expression.text + "'";
                    if (capture) {
                        diagnostics_.error(expression.line, "cannot capture " + item);
                    } else if (use == ItemUse::write) {
                        diagnostics_.error(expression.line, "cannot modify " + item);
                    } else if (use == ItemUse::address) {
                        diagnostics_.error(expression.line, "cannot take the address of " + item);
                    } else if (use != ItemUse::scalar_read &&
                               !(use == ItemUse::iteration && source != sources.end() && path.size() == source->size())) {
                        diagnostics_.error(expression.line, "cannot transfer " + item + " or its owned fields");
                    }
                }
            }
            if (!allow_thread_value_name && binding != nullptr && binding->value_origin == ValueOriginKind::thread) {
                diagnostics_.error(expression.line, "thread value '" + expression.text + "' must be consumed with .join()");
            }
            record_concurrency_capture(expression);
        }

        if (expression.kind == syntax::ExpressionKind::unary && expression.text == "await" && !in_async_function) {
            diagnostics_.error(expression.line, "await expression is only valid inside async functions");
        }

        if (expression.kind == syntax::ExpressionKind::unary && expression.text == "await" && expression.left) {
            validate_await_operand(*expression.left, expression.line);
        }

        if (expression.kind == syntax::ExpressionKind::task && !in_async_function) {
            diagnostics_.error(expression.line, "task expression is only valid inside async functions");
        }

        if (expression.kind == syntax::ExpressionKind::call && expression.left &&
            expression.left->kind == syntax::ExpressionKind::member_access && expression.left->text == "join" &&
            expression.left->left) {
            validate_join_receiver(*expression.left->left, expression.line);
            analyze_expression(*expression.left->left, in_async_function, true);
            for (auto const& argument : expression.arguments) {
                analyze_expression(argument, in_async_function);
            }
            record_expression_summary(expression);
            return;
        }

        if (expression_requires_value_boundary(expression)) {
            auto const* final_statement =
                expression.nested_statements.empty() ? nullptr : expression.nested_statements.back().get();
            auto expression_kind = classify_concurrency_expression(expression);
            if (final_statement == nullptr ||
                (final_statement->kind != syntax::StatementKind::expression_statement &&
                 !is_value_return_statement(*final_statement))) {
                diagnostics_.error(
                    final_statement != nullptr ? final_statement->line : expression.line,
                    expression.text + " expression body must end with an expression statement or value return"
                );
            }

            capture_contexts_.push_back(ConcurrencyCaptureContext {
                .scope_depth = scope_stack_.size(),
                .expression_kind = expression_kind,
                .expression_line = expression.line,
            });
            concurrency_return_contexts_.push_back(ConcurrencyReturnContext {});

            push_scope();
            for (auto const& nested_statement : expression.nested_statements) {
                analyze_statement(*nested_statement, in_async_function);
            }
            auto return_statements = std::move(concurrency_return_contexts_.back().statements);
            concurrency_return_contexts_.pop_back();

            auto result_type_name = std::string {};
            if (final_statement != nullptr &&
                (final_statement->kind == syntax::StatementKind::expression_statement ||
                 is_value_return_statement(*final_statement))) {
                result_type_name = infer_statement_value_type_name(*final_statement);
                validate_concurrency_value_type(
                    final_statement->line,
                    result_type_name,
                    expression_kind,
                    "result"
                );
                for (auto const* return_statement : return_statements) {
                    validate_concurrency_return_expression(
                        *return_statement,
                        result_type_name,
                        expression.text
                    );
                }
            }
            pop_scope();

            capture_contexts_.pop_back();
            concurrency_expressions_.push_back(ConcurrencyExpressionSummary {
                .line = expression.line,
                .expression_kind = expression_kind,
                .result_type_name = std::move(result_type_name),
            });
            record_expression_summary(expression);
            return;
        }

        auto const address = expression.kind == syntax::ExpressionKind::call && expression.left &&
            expression.left->kind == syntax::ExpressionKind::name && expression.left->text == "address_of";
        for (auto const& argument : expression.arguments) {
            analyze_expression(argument, in_async_function, false, address ? ItemUse::address : ItemUse::value);
        }

        if (expression.kind == syntax::ExpressionKind::call && expression.left &&
            (expression.left->kind == syntax::ExpressionKind::member_access ||
             expression.left->kind == syntax::ExpressionKind::null_safe_member_access)) {
            if (expression.left->left) {
                analyze_expression(*expression.left->left, in_async_function, allow_thread_value_name);
            }
        } else if (expression.left) {
            auto left_allows_thread_value_name =
                allow_thread_value_name || (expression.kind == syntax::ExpressionKind::unary && expression.text == "await");
            // Only the projection base inherits the access. Index operands are independent reads.
            auto base_use = ItemUse::value;
            syntax::ExpressionSyntax const* base_projection = nullptr;
            if (expression.kind == syntax::ExpressionKind::member_access ||
                expression.kind == syntax::ExpressionKind::index_access) {
                base_projection = projection ? projection : &expression;
                base_use = use;
                if (use == ItemUse::value && is_primitive_scalar_type_name(infer_expression_type_name(expression))) {
                    base_use = ItemUse::scalar_read;
                }
            }
            analyze_expression(*expression.left, in_async_function, left_allows_thread_value_name,
                               base_use, base_projection);
        }

        if (expression.right) {
            auto right_allows_thread_value_name =
                expression.kind == syntax::ExpressionKind::ternary;
            analyze_expression(*expression.right, in_async_function, right_allows_thread_value_name);
        }

        if (expression.alternate) {
            auto alternate_allows_thread_value_name =
                expression.kind == syntax::ExpressionKind::ternary;
            analyze_expression(*expression.alternate, in_async_function, alternate_allows_thread_value_name);
        }

        record_expression_summary(expression);
    }

    void push_scope() {
        scope_stack_.emplace_back();
    }

    void pop_scope() {
        if (!scope_stack_.empty()) {
            collect_owned_cleanup_obligations(scope_stack_.back());
            scope_stack_.pop_back();
        }
    }

    void declare_binding(
        std::string const& name,
        std::string type_name,
        bool mutable_binding,
        bool receiver_binding = false,
        bool parameter_binding = false,
        ValueOriginKind value_origin = ValueOriginKind::none,
        std::size_t declaration_line = 0,
        std::optional<std::uint64_t> known_index = std::nullopt
    ) {
        if (scope_stack_.empty()) {
            push_scope();
        }

        record_ownership_summary(
            name,
            type_name,
            mutable_binding,
            receiver_binding,
            parameter_binding,
            false,
            value_origin,
            declaration_line
        );

        scope_stack_.back().push_back(Binding {
            .name = name,
            .type_name = std::move(type_name),
            .value_origin = value_origin,
            .mutable_binding = mutable_binding,
            .receiver_binding = receiver_binding,
            .parameter_binding = parameter_binding,
            .known_index = known_index,
            .scope_depth = scope_stack_.size() - 1,
            .declaration_line = declaration_line,
        });
    }

    void record_ownership_summary(
        std::string const& name,
        std::string const& type_name,
        bool mutable_binding,
        bool receiver_binding,
        bool parameter_binding,
        bool module_constant,
        ValueOriginKind value_origin,
        std::size_t declaration_line
    ) {
        if (name.empty()) {
            return;
        }

        auto origin_kind = SemanticOwnershipOriginKind::local_binding;
        if (value_origin == ValueOriginKind::borrowed_iteration_item) {
            origin_kind = SemanticOwnershipOriginKind::borrowed_iteration_item;
        } else if (module_constant) {
            origin_kind = SemanticOwnershipOriginKind::module_constant;
        } else if (receiver_binding) {
            origin_kind = SemanticOwnershipOriginKind::receiver_binding;
        } else if (parameter_binding) {
            origin_kind = SemanticOwnershipOriginKind::parameter_binding;
        } else if (value_origin == ValueOriginKind::function_call) {
            origin_kind = SemanticOwnershipOriginKind::returned_binding;
        }

        semantic_module_.ownership_facts.push_back(SemanticOwnershipSummary {
            .line = declaration_line,
            .owner_name = name,
            .type_name = type_name,
            .origin_kind = origin_kind,
            .mutable_binding = mutable_binding,
            .requires_drop = !module_constant && !receiver_binding &&
                             value_origin != ValueOriginKind::borrowed_iteration_item &&
                             value_origin != ValueOriginKind::task &&
                             value_origin != ValueOriginKind::thread &&
                             value_origin != ValueOriginKind::async_call &&
                             is_owned_drop_candidate_type_name(type_name),
        });
    }

    void add_owned_cleanup_obligation(OwnedCleanupSite const& site) {
        semantic_module_.owned_cleanup_obligations.push_back(SemanticOwnedCleanupObligationSummary {
            .line = site.site_line,
            .owner_name = site.owner_name,
            .source_type_name = site.source_type_name,
            .abi_symbol_name = site.abi_symbol_name,
        });
    }

    void add_dynamic_array_descriptor_summary(SemanticDynamicArrayDescriptorSummary descriptor) {
        semantic_module_.dynamic_array_descriptors.push_back(std::move(descriptor));
    }

    auto source_type_base_name(std::string const& type_name) const -> std::string {
        auto const generic_start = type_name.find('<');
        if (generic_start == std::string::npos) {
            return type_name;
        }
        return type_name.substr(0, generic_start);
    }

    auto is_source_declared_nominal_type(std::string const& type_name) const -> bool {
        auto const base_name = source_type_base_name(type_name);
        for (auto const& record : module_.records) {
            if (record.name == base_name) {
                return true;
            }
        }
        for (auto const& choice : module_.choices) {
            if (choice.name == base_name) {
                return true;
            }
        }
        for (auto const& record : options_.imported_record_declarations) {
            if (record.name == base_name) {
                return true;
            }
        }
        for (auto const& choice : options_.imported_choice_declarations) {
            if (choice.name == base_name) {
                return true;
            }
        }
        return false;
    }

    auto is_source_declared_record_type_name(std::string const& type_name) const -> bool {
        auto const base_name = source_type_base_name(type_name);
        return find_record_declaration_by_name(base_name) != nullptr ||
               std::ranges::any_of(
                   options_.imported_record_declarations,
                   [&](syntax::RecordSyntax const& record) {
                       return record.name == base_name;
                   }
               );
    }

    auto is_source_declared_choice_type_name(std::string const& type_name) const -> bool {
        auto parsed_type = parse_rendered_type_name(type_name);
        return parsed_type.has_value() && is_choice_type(*parsed_type);
    }

    auto maybe_payload_type_name(std::string const& type_name) const -> std::string {
        auto resolved_type_name = resolve_type_alias_target_name(type_name);
        if (!resolved_type_name.has_value() || source_type_base_name(*resolved_type_name) != "Maybe") {
            return {};
        }
        return first_generic_argument_type_name(*resolved_type_name);
    }

    auto record_layout_type_name_for_member_validation(std::string const& type_name) const -> std::string {
        auto resolved_type_name = resolve_type_alias_target_name(type_name);
        if (!resolved_type_name.has_value()) {
            return {};
        }
        if (is_source_declared_record_type_name(*resolved_type_name)) {
            return *resolved_type_name;
        }

        auto pointee_type_name = pointer_pointee_type_name(*resolved_type_name);
        if (!pointee_type_name.empty() && is_source_declared_record_type_name(pointee_type_name)) {
            return pointee_type_name;
        }

        return {};
    }

    auto record_layout_type_name_for_member_validation(
        syntax::ExpressionKind expression_kind,
        std::string const& type_name
    ) const -> std::string {
        if (expression_kind == syntax::ExpressionKind::null_safe_member_access) {
            auto payload_type_name = maybe_payload_type_name(type_name);
            if (!payload_type_name.empty()) {
                return record_layout_type_name_for_member_validation(payload_type_name);
            }
        }

        return record_layout_type_name_for_member_validation(type_name);
    }

    auto member_access_diagnostic_type_name(
        syntax::ExpressionKind expression_kind,
        std::string const& receiver_type_name
    ) const -> std::string {
        if (expression_kind == syntax::ExpressionKind::null_safe_member_access) {
            auto payload_type_name = maybe_payload_type_name(receiver_type_name);
            if (!payload_type_name.empty()) {
                return payload_type_name;
            }
        }
        return receiver_type_name;
    }

    auto is_owned_drop_candidate_type_name(std::string const& type_name) const -> bool {
        if (type_name.empty() || type_name == "Unit" || type_name == "Pointer" ||
            type_name.rfind("Pointer<", 0) == 0 || type_name.rfind("shared.", 0) == 0 ||
            type_name.rfind("exclusive.", 0) == 0 || is_obviously_safe_capture_type(type_name)) {
            return false;
        }

        auto const base_name = source_type_base_name(type_name);
        if (base_name == "DynamicArray" || base_name == "Box" || base_name == "Maybe" || base_name == "Outcome") {
            return true;
        }

        return is_source_declared_nominal_type(type_name);
    }

    auto dynamic_array_element_owned_drop_candidate_type_name(std::string const& type_name) const -> std::string {
        if (source_type_base_name(type_name) != "DynamicArray") {
            return {};
        }

        auto element_type_name = first_generic_argument_type_name(type_name);
        if (!is_owned_drop_candidate_type_name(element_type_name)) {
            return {};
        }
        return element_type_name;
    }

    auto dynamic_array_element_type_name(std::string const& type_name) const -> std::string {
        if (source_type_base_name(type_name) != "DynamicArray") {
            return {};
        }
        return first_generic_argument_type_name(type_name);
    }

    auto parse_size_literal(std::string const& text) const -> std::optional<std::size_t> {
        if (text.empty()) {
            return std::nullopt;
        }

        auto value = std::size_t {0};
        for (auto const character : text) {
            if (character < '0' || character > '9') {
                return std::nullopt;
            }
            auto const digit = static_cast<std::size_t>(character - '0');
            if (value > (std::numeric_limits<std::size_t>::max() - digit) / 10) {
                return std::nullopt;
            }
            value = value * 10 + digit;
        }
        return value;
    }

    auto fixed_array_source_type(std::string const& type_name) const -> std::optional<FixedArraySourceType> {
        auto parsed_type = parse_rendered_type_name(type_name);
        if (!parsed_type.has_value() || parsed_type->name != "Array" ||
            parsed_type->generic_arguments.size() != 2) {
            return std::nullopt;
        }

        auto length = parse_size_literal(parsed_type->generic_arguments[1].name);
        if (!length.has_value()) {
            return std::nullopt;
        }

        return FixedArraySourceType {
            .element_type_name = render_type_name(parsed_type->generic_arguments.front()),
            .length = *length,
        };
    }

    void collect_record_type_dynamic_array_drop_sites(
        std::string const& owner_name,
        std::string const& type_name,
        std::size_t declaration_line,
        DynamicArrayDescriptorBindingKind binding_kind,
        std::size_t depth = 0
    ) {
        if (depth > 16) {
            return;
        }

        auto direct_element_type_name = dynamic_array_element_owned_drop_candidate_type_name(type_name);
        if (!direct_element_type_name.empty()) {
            add_dynamic_array_descriptor_summary(SemanticDynamicArrayDescriptorSummary {
                .line = declaration_line,
                .owner_name = owner_name,
                .source_type_name = type_name,
                .element_source_type_name = direct_element_type_name,
                .binding_kind = binding_kind,
            });
            add_owned_cleanup_obligation(OwnedCleanupSite {
                .source_type_name = direct_element_type_name,
                .abi_symbol_name = owned_cleanup_abi_symbol_name(module_.package_name, direct_element_type_name),
                .owner_name = owner_name + ".element",
                .site_line = declaration_line,
            });
            collect_record_type_dynamic_array_drop_sites(
                owner_name + ".element",
                direct_element_type_name,
                declaration_line,
                binding_kind,
                depth + 1
            );
            return;
        }

        auto parsed_record_type = parse_rendered_type_name(type_name);
        if (auto array = fixed_array_source_type(type_name)) {
            for (auto index = std::size_t {0}; index < array->length; ++index) {
                auto element_owner_name = owner_name + ".element" + std::to_string(index);
                if (is_source_declared_choice_type_name(array->element_type_name)) {
                    add_owned_cleanup_obligation(OwnedCleanupSite {
                        .source_type_name = array->element_type_name,
                        .abi_symbol_name = owned_cleanup_abi_symbol_name(
                            module_.package_name,
                            array->element_type_name
                        ),
                        .owner_name = element_owner_name,
                        .site_line = declaration_line,
                    });
                }
                collect_record_type_dynamic_array_drop_sites(
                    element_owner_name,
                    array->element_type_name,
                    declaration_line,
                    binding_kind,
                    depth + 1
                );
            }
            return;
        }

        if (!parsed_record_type.has_value()) {
            return;
        }

        for (auto const& signature : record_field_signatures_) {
            std::unordered_map<std::string, syntax::TypeSyntax> bindings;
            if (!match_generic_type_pattern(
                    signature.record_type,
                    *parsed_record_type,
                    signature.generic_parameters,
                    bindings
                )) {
                continue;
            }

            auto field_type_name = render_type_name(substitute_generic_type_bindings(signature.field_type, bindings));
            auto field_owner_name = owner_name + "." + signature.field_name;
            auto element_type_name = dynamic_array_element_owned_drop_candidate_type_name(field_type_name);
            if (!element_type_name.empty()) {
                add_dynamic_array_descriptor_summary(SemanticDynamicArrayDescriptorSummary {
                    .line = declaration_line,
                    .owner_name = field_owner_name,
                    .source_type_name = field_type_name,
                    .element_source_type_name = element_type_name,
                    .binding_kind = binding_kind,
                });
                add_owned_cleanup_obligation(OwnedCleanupSite {
                    .source_type_name = element_type_name,
                    .abi_symbol_name = owned_cleanup_abi_symbol_name(module_.package_name, element_type_name),
                    .owner_name = field_owner_name + ".element",
                    .site_line = declaration_line,
                });
                collect_record_type_dynamic_array_drop_sites(
                    field_owner_name + ".element",
                    element_type_name,
                    declaration_line,
                    binding_kind,
                    depth + 1
                );
                continue;
            }

            collect_record_type_dynamic_array_drop_sites(
                field_owner_name,
                field_type_name,
                declaration_line,
                binding_kind,
                depth + 1
            );
        }
    }

    void collect_record_field_dynamic_array_drop_sites(Binding const& binding) {
        collect_record_type_dynamic_array_drop_sites(
            binding.name,
            binding.type_name,
            binding.declaration_line,
            dynamic_array_descriptor_binding_kind(binding)
        );
    }

    static auto dynamic_array_descriptor_binding_kind(Binding const& binding) -> DynamicArrayDescriptorBindingKind {
        if (binding.parameter_binding) {
            return DynamicArrayDescriptorBindingKind::parameter_binding;
        }
        if (binding.value_origin == ValueOriginKind::function_call) {
            return DynamicArrayDescriptorBindingKind::returned_binding;
        }
        return DynamicArrayDescriptorBindingKind::local_binding;
    }

    void collect_owned_cleanup_obligations(std::vector<Binding> const& bindings) {
        for (auto const& binding : bindings) {
            auto const fixed_array = fixed_array_source_type(binding.type_name);
            auto fixed_array_element = fixed_array;
            auto fixed_array_has_owned_element = false;
            while (fixed_array_element.has_value()) {
                if (is_owned_drop_candidate_type_name(fixed_array_element->element_type_name)) {
                    fixed_array_has_owned_element = true;
                    break;
                }
                fixed_array_element = fixed_array_source_type(fixed_array_element->element_type_name);
            }
            if (binding.module_constant || binding.receiver_binding ||
                binding.value_origin == ValueOriginKind::borrowed_iteration_item ||
                binding.value_origin == ValueOriginKind::task || binding.value_origin == ValueOriginKind::thread ||
                binding.value_origin == ValueOriginKind::async_call ||
                (!is_owned_drop_candidate_type_name(binding.type_name) && !fixed_array_has_owned_element)) {
                continue;
            }

            auto dynamic_array_element_type = dynamic_array_element_type_name(binding.type_name);
            if (!dynamic_array_element_type.empty()) {
                add_dynamic_array_descriptor_summary(SemanticDynamicArrayDescriptorSummary {
                    .line = binding.declaration_line,
                    .owner_name = binding.name,
                    .source_type_name = binding.type_name,
                    .element_source_type_name = dynamic_array_element_type,
                    .binding_kind = dynamic_array_descriptor_binding_kind(binding),
                });
            }
            if (!fixed_array.has_value()) {
                add_owned_cleanup_obligation(OwnedCleanupSite {
                    .source_type_name = binding.type_name,
                    .abi_symbol_name = owned_cleanup_abi_symbol_name(module_.package_name, binding.type_name),
                    .owner_name = binding.name,
                    .site_line = binding.declaration_line,
                });
            }
            auto element_type_name = dynamic_array_element_owned_drop_candidate_type_name(binding.type_name);
            if (!element_type_name.empty()) {
                add_owned_cleanup_obligation(OwnedCleanupSite {
                    .source_type_name = element_type_name,
                    .abi_symbol_name = owned_cleanup_abi_symbol_name(module_.package_name, element_type_name),
                    .owner_name = binding.name + ".element",
                    .site_line = binding.declaration_line,
                });
                collect_record_type_dynamic_array_drop_sites(
                    binding.name + ".element",
                    element_type_name,
                    binding.declaration_line,
                    dynamic_array_descriptor_binding_kind(binding)
                );
            }
            if (element_type_name.empty()) {
                collect_record_field_dynamic_array_drop_sites(binding);
            }
        }
    }

    auto find_binding(std::string const& name) const -> Binding const* {
        for (auto scope_index = scope_stack_.rbegin(); scope_index != scope_stack_.rend(); ++scope_index) {
            for (auto binding = scope_index->rbegin(); binding != scope_index->rend(); ++binding) {
                if (binding->name == name) {
                    return &*binding;
                }
            }
        }
        for (auto const& binding : module_constant_bindings_) {
            if (binding.name == name) {
                return &binding;
            }
        }
        return nullptr;
    }

    auto find_scoped_binding(std::string const& name) -> Binding* {
        for (auto scope_index = scope_stack_.rbegin(); scope_index != scope_stack_.rend(); ++scope_index) {
            for (auto binding = scope_index->rbegin(); binding != scope_index->rend(); ++binding) {
                if (binding->name == name) {
                    return &*binding;
                }
            }
        }
        return nullptr;
    }

    void update_binding(
        std::string const& name,
        std::string type_name,
        ValueOriginKind value_origin
    ) {
        if (auto* binding = find_scoped_binding(name)) {
            if (!type_name.empty()) {
                binding->type_name = std::move(type_name);
            }
            binding->value_origin = value_origin;
        }
    }

    void record_concurrency_capture(syntax::ExpressionSyntax const& expression) {
        if (capture_contexts_.empty()) {
            return;
        }

        auto const* binding = find_binding(expression.text);
        if (binding == nullptr || binding->module_constant) {
            return;
        }

        auto capture_kind = ConcurrencyCaptureKind::immutable_outer_local;
        if (binding->receiver_binding) {
            capture_kind = ConcurrencyCaptureKind::receiver;
        } else if (binding->parameter_binding) {
            capture_kind = ConcurrencyCaptureKind::parameter;
        } else if (binding->mutable_binding) {
            capture_kind = ConcurrencyCaptureKind::mutable_outer_local;
        }

        auto crossing_contexts = std::vector<ConcurrencyCaptureContext const*> {};
        for (auto const& context : capture_contexts_) {
            if (binding->scope_depth >= context.scope_depth) {
                continue;
            }
            crossing_contexts.push_back(&context);
            concurrency_captures.push_back(ConcurrencyCapture {
                .line = expression.line,
                .expression_line = context.expression_line,
                .name = expression.text,
                .type_name = binding->type_name,
                .expression_kind = context.expression_kind,
                .capture_kind = capture_kind,
            });
        }
        if (crossing_contexts.empty() || !binding->borrowed_iteration_sources.empty() ||
            binding->value_origin == ValueOriginKind::borrowed_iteration_item) {
            return;
        }

        if (capture_kind == ConcurrencyCaptureKind::receiver) {
            diagnostics_.error(expression.line, "concurrency expression cannot capture receiver 'this'");
            return;
        }

        if (capture_kind == ConcurrencyCaptureKind::mutable_outer_local) {
            diagnostics_.error(
                expression.line,
                "concurrency expression cannot capture mutable outer local '" + expression.text + "'"
            );
            return;
        }

        if ((capture_kind == ConcurrencyCaptureKind::parameter ||
             capture_kind == ConcurrencyCaptureKind::immutable_outer_local) &&
            !binding->type_name.empty()) {
            auto diagnosed_task = false;
            auto diagnosed_thread = false;
            for (auto const* context : crossing_contexts) {
                if (is_obviously_safe_capture_type(binding->type_name) ||
                    has_allowed_concurrency_marker(binding->type_name, context->expression_kind)) {
                    continue;
                }
                if (context->expression_kind == ConcurrencyExpressionKind::thread && !diagnosed_thread) {
                    diagnostics_.error(
                        expression.line,
                        "thread capture '" + expression.text + "' of type '" + binding->type_name +
                            "' requires future Transferable analysis"
                    );
                    diagnosed_thread = true;
                }
                if (context->expression_kind == ConcurrencyExpressionKind::task && !diagnosed_task) {
                    diagnostics_.error(
                        expression.line,
                        "task capture '" + expression.text + "' of type '" + binding->type_name +
                            "' requires future Transferable/Shareable analysis"
                    );
                    diagnosed_task = true;
                }
            }
        }
    }

    syntax::ModuleSyntax const& module_;
    SemanticAnalysisOptions const& options_;
    diagnostics::DiagnosticBag diagnostics_;
    std::vector<ConcurrencyCapture> concurrency_captures;
    std::vector<ConcurrencyExpressionSummary> concurrency_expressions_;
    SemanticModuleSummary semantic_module_;
    std::vector<std::string> async_callable_names_;
    std::vector<AsyncMethodSignature> async_method_signatures_;
    std::vector<std::string> unsafe_callable_names_;
    std::vector<UnsafeMethodSignature> unsafe_method_signatures_;
    std::vector<CallableSignature> callable_signatures_;
    std::vector<MethodReturnSignature> method_return_signatures_;
    std::vector<RecordFieldSignature> record_field_signatures_;
    std::unordered_map<std::string, std::size_t> choice_variant_arities_;
    std::vector<ChoiceVariantSignature> choice_variant_signatures_;
    std::vector<std::string> transferable_constraint_types_;
    std::vector<std::string> shareable_constraint_types_;
    std::vector<std::string> transferable_impl_types_;
    std::vector<std::string> shareable_impl_types_;
    std::vector<Binding> module_constant_bindings_;
    bool analyzing_constant_initializer_ = false;
    std::vector<std::vector<Binding>> scope_stack_;
    std::size_t loop_depth_ = 0;
    bool receiver_context_active_ = false;
    bool unsafe_context_active_ = false;
    bool current_function_returns_pointer_ = false;
    bool current_function_returns_address_ = false;
    std::string current_function_return_type_name_;
    std::vector<syntax::ParameterSyntax> const* current_function_parameters_ = nullptr;
    std::unordered_set<std::string> current_generic_scope_;
    std::string expected_pointer_type_name_;
    std::vector<ConcurrencyCaptureContext> capture_contexts_;
    std::vector<ConcurrencyReturnContext> concurrency_return_contexts_;
};

}  // namespace

auto ModuleSemanticAnalyzer::analyze(syntax::ModuleSyntax const& module) const -> SemanticAnalysisResult {
    return analyze(module, SemanticAnalysisOptions {});
}

auto ModuleSemanticAnalyzer::analyze(
    syntax::ModuleSyntax const& module,
    SemanticAnalysisOptions const& options
) const -> SemanticAnalysisResult {
    return Analyzer(module, options).analyze();
}

auto format_dynamic_array_descriptor_binding_kind(DynamicArrayDescriptorBindingKind binding_kind) -> std::string_view {
    switch (binding_kind) {
        case DynamicArrayDescriptorBindingKind::local_binding:
            return "local";
        case DynamicArrayDescriptorBindingKind::parameter_binding:
            return "parameter";
        case DynamicArrayDescriptorBindingKind::returned_binding:
            return "returned";
    }
    return "unknown";
}

auto format_dynamic_array_descriptor_summary(
    SemanticDynamicArrayDescriptorSummary const& descriptor
) -> std::string {
    auto output = std::string {"dynamic array descriptor summary "};
    output += descriptor.source_type_name;
    if (!descriptor.owner_name.empty()) {
        output += " owner ";
        output += descriptor.owner_name;
    }
    if (!descriptor.element_source_type_name.empty()) {
        output += " element ";
        output += descriptor.element_source_type_name;
    }
    if (descriptor.line != 0) {
        output += " at line ";
        output += std::to_string(descriptor.line);
    }
    output += " origin ";
    output += format_dynamic_array_descriptor_binding_kind(descriptor.binding_kind);
    output += " (metadata only)";
    return output;
}

auto format_dynamic_array_descriptor_summary_report(
    std::vector<SemanticDynamicArrayDescriptorSummary> const& descriptors
) -> std::vector<std::string> {
    auto report = std::vector<std::string> {};
    report.reserve(descriptors.size());
    for (auto const& descriptor : descriptors) {
        report.push_back(format_dynamic_array_descriptor_summary(descriptor));
    }
    return report;
}

auto format_semantic_owned_cleanup_obligation(SemanticOwnedCleanupObligationSummary const& obligation) -> std::string {
    auto output = std::string {"drop obligation "};
    output += obligation.abi_symbol_name;
    if (!obligation.source_type_name.empty()) {
        output += " for ";
        output += obligation.source_type_name;
    }
    if (!obligation.owner_name.empty()) {
        output += " owner ";
        output += obligation.owner_name;
    }
    if (obligation.line > 0) {
        output += " at line ";
        output += std::to_string(obligation.line);
    }
    return output;
}

auto format_semantic_owned_cleanup_obligation_report(
    std::vector<SemanticOwnedCleanupObligationSummary> const& obligations
) -> std::vector<std::string> {
    auto report = std::vector<std::string> {};
    report.reserve(obligations.size());
    for (auto const& obligation : obligations) {
        report.push_back(format_semantic_owned_cleanup_obligation(obligation));
    }
    return report;
}

auto project_semantic_owned_cleanup_obligations(
    SemanticModuleSummary const& summary
) -> std::vector<OwnedCleanupSite> {
    auto sites = std::vector<OwnedCleanupSite> {};
    sites.reserve(summary.owned_cleanup_obligations.size());
    for (auto const& obligation : summary.owned_cleanup_obligations) {
        sites.push_back(OwnedCleanupSite {
            .source_type_name = obligation.source_type_name,
            .abi_symbol_name = obligation.abi_symbol_name,
            .owner_name = obligation.owner_name,
            .site_line = obligation.line,
        });
    }
    return sites;
}

}  // namespace orison::semantics
