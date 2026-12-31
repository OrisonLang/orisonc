#pragma once

#include "orison/diagnostics/diagnostic_bag.hpp"
#include "orison/lowering/function_signature.hpp"
#include "orison/lowering/lowered_value.hpp"
#include "orison/semantics/module_semantic_analyzer.hpp"
#include "orison/syntax/module_parser.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace orison::lowering {

struct LoweredMethodSignature {
    std::string receiver_type_name;
    std::string method_name;
    syntax::FunctionSyntax const* source_method = nullptr;
    LoweredFunctionSignature signature;
};

struct LoweredInterfaceExistentialAbi {
    std::string llvm_type = "{ ptr, ptr }";
    std::size_t concrete_storage_pointer_index = 0;
    std::size_t dispatch_table_pointer_index = 1;
};

enum class LoweredInterfaceReceiverAccess {
    shared,
    exclusive,
};

struct LoweredInterfaceDispatchSlot {
    std::size_t index = 0;
    std::string method_name;
    LoweredInterfaceReceiverAccess receiver_access = LoweredInterfaceReceiverAccess::shared;
    std::string thunk_symbol_name;
    LoweredFunctionSignature thunk_signature;
    LoweredFunctionSignature concrete_method_signature;
};

struct LoweredInterfaceDispatchTable {
    std::string interface_type_name;
    std::string receiver_type_name;
    std::string symbol_name;
    std::vector<LoweredInterfaceDispatchSlot> slots;
};

struct GenericMethodSpecialization {
    std::string receiver_type_name;
    std::string method_name;
    std::string symbol_name;
    syntax::FunctionSyntax const* source_method = nullptr;
    std::shared_ptr<syntax::FunctionSyntax> method;
};

struct LoweredRecordField {
    std::string name;
    std::string source_type_name;
    std::string llvm_type;
    std::size_t index = 0;
};

struct LoweredRecordLayout {
    std::string name;
    std::string llvm_type_name;
    std::vector<LoweredRecordField> fields;
};

struct LoweredChoicePayload {
    std::string name;
    std::string source_type_name;
    std::string llvm_type;
    std::size_t index = 0;
};

struct LoweredChoiceVariant {
    std::string name;
    std::string lowered_payload_type;
    std::size_t tag = 0;
    std::vector<LoweredChoicePayload> payloads;
};

struct LoweredChoiceLayout {
    std::string name;
    std::string source_type_name;
    std::string llvm_type_name;
    std::string unsupported_abi_reason;
    std::size_t abi_size_bytes = 0;
    std::vector<std::string> generic_parameters;
    std::vector<LoweredChoiceVariant> variants;
};

struct LoweredModuleConstant {
    std::string source_type_name;
    LoweredExpression value;
};

struct LoweringContext {
    std::string package_name;
    std::vector<semantics::SemanticOwnershipSummary> borrowed_iteration_items;
    std::unordered_map<std::string, std::string> type_aliases;
    std::unordered_map<std::string, LoweredModuleConstant> constants;
    std::unordered_map<std::string, LoweredFunctionSignature> functions;
    std::unordered_map<std::string, syntax::FunctionSyntax const*> source_functions;
    std::unordered_map<std::string, LoweredRecordLayout> records;
    std::unordered_map<std::string, std::vector<std::string>> generic_record_parameters;
    std::unordered_map<std::string, LoweredChoiceLayout> choices;
    std::vector<LoweredMethodSignature> methods;
    LoweredInterfaceExistentialAbi interface_existential_abi;
    std::vector<LoweredInterfaceDispatchTable> interface_dispatch_tables;
    std::vector<LoweredFunctionSignature> foreign_declarations;
    std::vector<LoweredFunctionSignature> imported_declarations;
    std::vector<std::shared_ptr<syntax::FunctionSyntax>> generic_function_specializations;
    std::unordered_set<std::string> imported_generic_function_specialization_names;
    std::vector<semantics::GenericFunctionSpecializationRequest> generic_function_specialization_requests;
    std::vector<GenericMethodSpecialization> generic_method_specializations;
};

enum class LoweredMethodLookupResult {
    not_found,
    found,
    ambiguous,
};

struct LoweredMethodLookup {
    LoweredMethodLookupResult result = LoweredMethodLookupResult::not_found;
    LoweredMethodSignature const* method = nullptr;
};

auto specialization_symbol_name(semantics::GenericFunctionSpecializationRequest const& request) -> std::string;
auto specialization_display_name(semantics::GenericFunctionSpecializationRequest const& request) -> std::string;

auto build_lowering_context(
    syntax::ModuleSyntax const& module,
    semantics::SemanticModuleSummary const& semantic_module,
    diagnostics::DiagnosticBag& diagnostics,
    std::vector<semantics::GenericFunctionSpecializationRequest> const& specialization_requests = {},
    std::vector<syntax::RecordSyntax> const& imported_records = {},
    std::vector<syntax::ChoiceSyntax> const& imported_choices = {},
    std::vector<semantics::ImportedTypeDeclarationMetadata> const& imported_types = {},
    std::vector<semantics::ImportedConstantDeclaration> const& imported_constants = {}
) -> LoweringContext;

auto build_lowering_context(
    syntax::ModuleSyntax const& module,
    diagnostics::DiagnosticBag& diagnostics
) -> LoweringContext;

auto find_lowered_method_signature(
    LoweringContext const& context,
    std::string_view receiver_type_name,
    std::string_view method_name
) -> LoweredMethodLookup;

auto lowered_method_symbol_name(
    std::string_view receiver_type_name,
    std::string_view method_name
) -> std::string;

auto lowered_package_method_symbol_name(
    std::string_view package_name,
    std::string_view method_symbol_name
) -> std::string;

auto lowered_interface_dispatch_table_symbol_name(
    std::string_view package_name,
    std::string_view interface_type_name,
    std::string_view receiver_type_name
) -> std::string;

auto lowered_interface_dispatch_thunk_symbol_name(
    std::string_view package_name,
    std::string_view interface_type_name,
    std::string_view receiver_type_name,
    std::string_view method_name
) -> std::string;

auto lowered_record_type_name(std::string_view record_name) -> std::string;

auto find_lowered_choice_layout_by_llvm_type(
    LoweringContext const& context,
    std::string_view llvm_type
) -> LoweredChoiceLayout const*;

}  // namespace orison::lowering
