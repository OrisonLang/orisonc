#pragma once

#include "orison/syntax/module_parser.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace orison::semantics {

struct OwnedCleanupLoweringAuthorization;

enum class PackageTypeDeclarationKind {
    type_alias,
    record,
    choice,
    interface_declaration,
};

struct GenericSpecializationTypeIdentity {
    std::string package_name;
    std::string declaration_name;
    std::vector<GenericSpecializationTypeIdentity> generic_arguments;

    auto operator==(GenericSpecializationTypeIdentity const&) const -> bool = default;
};

struct PackageTypeDeclaration {
    PackageTypeDeclarationKind kind = PackageTypeDeclarationKind::type_alias;
    std::string name;
    std::size_t generic_arity = 0;
    std::vector<std::string> generic_parameters;
    std::optional<syntax::TypeSyntax> aliased_type;
    std::optional<GenericSpecializationTypeIdentity> aliased_type_identity;
    std::vector<syntax::FieldSyntax> public_record_fields;
    std::vector<GenericSpecializationTypeIdentity> public_record_field_type_identities;
    std::vector<syntax::ChoiceVariantSyntax> choice_variants;
    std::vector<std::vector<GenericSpecializationTypeIdentity>> choice_variant_payload_type_identities;
};

struct PackageFunctionDeclaration {
    std::string name;
    std::vector<std::string> generic_parameters;
    std::vector<syntax::ParameterSyntax> parameters;
    syntax::TypeSyntax return_type;
    std::vector<syntax::WhereConstraintSyntax> where_constraints;
    bool is_async = false;
    bool is_unsafe = false;
};

struct PackageConstantDeclaration {
    std::string name;
    syntax::TypeSyntax type;
    GenericSpecializationTypeIdentity type_identity;
    std::string initializer_text;
};

struct PackageOwnedCleanupDeclaration {
    std::string source_type_name;
    std::string abi_symbol_name;
};

struct PackageInterface {
    std::string package_name;
    std::vector<PackageTypeDeclaration> exported_type_declarations;
    std::vector<PackageFunctionDeclaration> exported_functions;
    std::vector<PackageConstantDeclaration> exported_constants;
    std::vector<PackageOwnedCleanupDeclaration> exported_owned_cleanups;
};

struct PackageInterfaceParseResult {
    std::optional<PackageInterface> package_interface;
    std::string error_message;

    auto has_error() const -> bool {
        return !error_message.empty();
    }
};

struct PackageImportValidationResult {
    std::size_t error_line = 0;
    std::string error_message;

    auto has_error() const -> bool {
        return !error_message.empty();
    }
};

struct ImportedTypeDeclarationMetadata {
    std::string package_name;
    std::string declaration_name;
    std::string local_name;
    std::size_t generic_arity = 0;
    std::optional<syntax::TypeSyntax> lowering_alias_target;
};

struct ImportedAggregateDeclarations {
    std::vector<syntax::RecordSyntax> records;
    std::vector<syntax::ChoiceSyntax> choices;
    std::size_t error_line = 0;
    std::string error_message;

    auto has_error() const -> bool {
        return !error_message.empty();
    }
};

struct ImportedFunctionDeclaration {
    std::string package_name;
    std::string declaration_name;
    std::string local_name;
    PackageFunctionDeclaration declaration;
};

struct ImportedConstantDeclaration {
    std::string package_name;
    std::string declaration_name;
    std::string local_name;
    syntax::TypeSyntax type;
    std::string initializer_text;
};

struct ImportedOwnedCleanupDeclaration {
    std::string local_source_type_name;
    std::string abi_symbol_name;
};

struct GenericFunctionSpecializationRequest {
    std::string package_name;
    std::string declaration_name;
    std::vector<syntax::TypeSyntax> type_arguments;
    std::vector<GenericSpecializationTypeIdentity> type_identities;
};

struct GenericFunctionSpecializationRequestParseResult {
    std::vector<GenericFunctionSpecializationRequest> requests;
    std::string error_message;

    auto has_error() const -> bool {
        return !error_message.empty();
    }
};

auto build_package_interface(syntax::ModuleSyntax const& module) -> PackageInterface;

auto build_package_interface(
    syntax::ModuleSyntax const& module,
    std::vector<OwnedCleanupLoweringAuthorization> const& owned_cleanup_authorizations
) -> PackageInterface;

auto serialize_package_interface(PackageInterface const& package_interface) -> std::string;

auto parse_package_interface(std::string_view text) -> PackageInterfaceParseResult;

auto validate_package_imports(
    syntax::ModuleSyntax const& module,
    std::vector<PackageInterface> const& package_interfaces
) -> PackageImportValidationResult;

auto serialize_generic_function_specialization_requests(
    std::vector<GenericFunctionSpecializationRequest> const& requests
) -> std::string;

auto parse_generic_function_specialization_requests(std::string_view text)
    -> GenericFunctionSpecializationRequestParseResult;

auto resolve_imported_type_declarations(
    syntax::ModuleSyntax const& module,
    std::vector<PackageInterface> const& package_interfaces
) -> std::vector<ImportedTypeDeclarationMetadata>;

auto resolve_imported_aggregate_declarations(
    syntax::ModuleSyntax const& module,
    std::vector<PackageInterface> const& package_interfaces
) -> ImportedAggregateDeclarations;

auto resolve_imported_function_declarations(
    syntax::ModuleSyntax const& module,
    std::vector<PackageInterface> const& package_interfaces
) -> std::vector<ImportedFunctionDeclaration>;

auto resolve_imported_constant_declarations(
    syntax::ModuleSyntax const& module,
    std::vector<PackageInterface> const& package_interfaces
) -> std::vector<ImportedConstantDeclaration>;

auto resolve_imported_owned_cleanup_declarations(
    syntax::ModuleSyntax const& module,
    std::vector<PackageInterface> const& package_interfaces
) -> std::vector<ImportedOwnedCleanupDeclaration>;

auto materialize_imported_constant(
    ImportedConstantDeclaration const& declaration
) -> std::optional<syntax::ConstantSyntax>;

}  // namespace orison::semantics
