#pragma once

#include "orison/diagnostics/diagnostic_bag.hpp"
#include "orison/semantics/drop_model.hpp"
#include "orison/semantics/package_interface.hpp"
#include "orison/syntax/module_parser.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace orison::semantics {

enum class ConcurrencyExpressionKind {
    task,
    thread,
};

enum class ConcurrencyCaptureKind {
    parameter,
    immutable_outer_local,
    mutable_outer_local,
    receiver,
};

struct ConcurrencyCapture {
    std::size_t line = 0;
    std::size_t expression_line = 0;
    std::string name;
    std::string type_name;
    ConcurrencyExpressionKind expression_kind = ConcurrencyExpressionKind::task;
    ConcurrencyCaptureKind capture_kind = ConcurrencyCaptureKind::parameter;
};

struct ConcurrencyExpressionSummary {
    std::size_t line = 0;
    ConcurrencyExpressionKind expression_kind = ConcurrencyExpressionKind::task;
    std::string result_type_name;
};

enum class DynamicArrayDescriptorBindingKind {
    local_binding,
    parameter_binding,
    returned_binding,
};

enum class SemanticFunctionKind {
    source_function,
    imported_source_function,
    foreign_import_function,
    foreign_export_function,
    implementation_method,
    extension_method,
};

struct SemanticParameterSummary {
    std::size_t line = 0;
    std::string name;
    std::string type_name;
};

struct SemanticFunctionSummary {
    std::size_t line = 0;
    std::string name;
    std::string source_package_name;
    std::string source_declaration_name;
    std::string owner_type_name;
    std::vector<std::string> generic_parameters;
    std::vector<SemanticParameterSummary> parameters;
    std::string return_type_name;
    SemanticFunctionKind kind = SemanticFunctionKind::source_function;
    bool foreign = false;
    bool async_function = false;
    bool unsafe_function = false;
};

struct SemanticRecordFieldSummary {
    std::size_t line = 0;
    std::string record_type_name;
    std::string field_name;
    std::string field_type_name;
};

struct SemanticChoiceVariantSummary {
    std::size_t line = 0;
    std::string choice_type_name;
    std::string variant_name;
    std::vector<SemanticParameterSummary> payloads;
};

enum class SemanticExpressionTargetKind {
    none,
    direct_function,
    method,
    record_constructor,
    choice_constructor,
    unsafe_intrinsic,
};

struct SemanticExpressionSummary {
    std::size_t line = 0;
    std::string text;
    std::string type_name;
    SemanticExpressionTargetKind target_kind = SemanticExpressionTargetKind::none;
    std::string target_name;
    std::string target_package_name;
    std::string target_declaration_name;
    std::string receiver_type_name;
    bool foreign = false;
};

enum class SemanticOwnershipOriginKind {
    borrowed_iteration_item,
    local_binding,
    parameter_binding,
    returned_binding,
    receiver_binding,
    module_constant,
};

struct SemanticOwnershipSummary {
    std::size_t line = 0;
    std::string owner_name;
    std::string type_name;
    SemanticOwnershipOriginKind origin_kind = SemanticOwnershipOriginKind::local_binding;
    bool mutable_binding = false;
    bool requires_drop = false;
};

struct SemanticOwnedCleanupObligationSummary {
    std::size_t line = 0;
    std::string owner_name;
    std::string source_type_name;
    std::string abi_symbol_name;
};

struct SemanticDynamicArrayDescriptorSummary {
    std::size_t line = 0;
    std::string owner_name;
    std::string source_type_name;
    std::string element_source_type_name;
    DynamicArrayDescriptorBindingKind binding_kind = DynamicArrayDescriptorBindingKind::local_binding;
};

enum class SemanticAggregatePathSegmentKind {
    member,
    index,
};

struct SemanticAggregatePathSegment {
    SemanticAggregatePathSegmentKind kind = SemanticAggregatePathSegmentKind::member;
    std::string name;
};

struct SemanticAggregatePathSummary {
    std::size_t line = 0;
    std::string expression_text;
    std::string root_owner_name;
    std::string root_type_name;
    std::string result_type_name;
    std::vector<SemanticAggregatePathSegment> segments;
    bool null_safe = false;
    bool computed_index = false;
};

struct SemanticModuleSummary {
    std::vector<SemanticFunctionSummary> functions;
    std::vector<SemanticRecordFieldSummary> record_fields;
    std::vector<SemanticChoiceVariantSummary> choice_variants;
    std::vector<SemanticExpressionSummary> expressions;
    std::vector<SemanticOwnershipSummary> ownership_facts;
    std::vector<SemanticOwnedCleanupObligationSummary> owned_cleanup_obligations;
    std::vector<SemanticDynamicArrayDescriptorSummary> dynamic_array_descriptors;
    std::vector<SemanticAggregatePathSummary> aggregate_paths;
};

struct SemanticAnalysisResult {
    diagnostics::DiagnosticBag diagnostics;
    SemanticModuleSummary semantic_module;
    std::vector<ConcurrencyCapture> concurrency_captures;
    std::vector<ConcurrencyExpressionSummary> concurrency_expressions;

    auto has_errors() const -> bool {
        return diagnostics.has_errors();
    }

    auto entries() const -> std::vector<diagnostics::Diagnostic> const& {
        return diagnostics.entries();
    }

    auto render(std::string_view path) const -> std::string {
        return diagnostics.render(path);
    }
};

struct SemanticAnalysisOptions {
    std::vector<ImportedTypeDeclarationMetadata> imported_type_declarations;
    std::vector<syntax::RecordSyntax> imported_record_declarations;
    std::vector<syntax::ChoiceSyntax> imported_choice_declarations;
    std::vector<ImportedFunctionDeclaration> imported_function_declarations;
    std::vector<ImportedConstantDeclaration> imported_constant_declarations;
};

auto format_dynamic_array_descriptor_summary(SemanticDynamicArrayDescriptorSummary const& descriptor)
    -> std::string;

auto format_dynamic_array_descriptor_summary_report(
    std::vector<SemanticDynamicArrayDescriptorSummary> const& descriptors
) -> std::vector<std::string>;

auto format_semantic_owned_cleanup_obligation(SemanticOwnedCleanupObligationSummary const& obligation) -> std::string;

auto format_semantic_owned_cleanup_obligation_report(
    std::vector<SemanticOwnedCleanupObligationSummary> const& obligations
) -> std::vector<std::string>;

auto project_semantic_owned_cleanup_obligations(
    SemanticModuleSummary const& summary
) -> std::vector<OwnedCleanupSite>;

class ModuleSemanticAnalyzer {
public:
    auto analyze(syntax::ModuleSyntax const& module) const -> SemanticAnalysisResult;
    auto analyze(
        syntax::ModuleSyntax const& module,
        SemanticAnalysisOptions const& options
    ) const -> SemanticAnalysisResult;
};

}  // namespace orison::semantics
