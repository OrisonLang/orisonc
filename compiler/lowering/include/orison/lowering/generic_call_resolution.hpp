#pragma once

#include "orison/lowering/function_signature.hpp"
#include "orison/lowering/lowering_context.hpp"
#include "orison/syntax/module_parser.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace orison::lowering {

struct FunctionLoweringState;

struct GenericCallSourceResolver {
    syntax::ModuleSyntax const* module = nullptr;
    std::unordered_map<std::string, syntax::FunctionSyntax const*> const* generic_functions = nullptr;
    std::unordered_map<std::string, LoweredFunctionSignature> const* functions = nullptr;
    std::unordered_map<std::string, std::string> const* local_source_types = nullptr;
    std::unordered_map<std::string, syntax::RecordSyntax const*> const* concrete_records = nullptr;
    std::unordered_map<std::string, syntax::RecordSyntax const*> const* generic_records = nullptr;
    std::unordered_set<std::string> const* record_names = nullptr;
    LoweringContext const* lowering_context = nullptr;
    FunctionLoweringState const* state = nullptr;
};

void resolve_array_argument(
    syntax::TypeSyntax const& pattern,
    syntax::TypeSyntax& actual,
    GenericCallSourceResolver const& resolver
);

auto generic_specialization_base_name(std::string_view symbol_name) -> std::optional<std::string>;

auto source_type_name_for_generic_call_argument(
    syntax::ExpressionSyntax const& expression,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::string>;

auto generic_call_argument_inference_failure_detail(
    syntax::ExpressionSyntax const& expression,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::string>;

auto bind_generic_function_call_substitutions(
    syntax::FunctionSyntax const& function,
    syntax::ExpressionSyntax const& call,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::unordered_map<std::string, syntax::TypeSyntax>>;

auto bind_generic_method_call_substitutions(
    syntax::TypeSyntax const& receiver_type,
    syntax::FunctionSyntax const& method,
    syntax::ExpressionSyntax const& call,
    GenericCallSourceResolver const& resolver
) -> std::optional<std::unordered_map<std::string, syntax::TypeSyntax>>;

auto call_arguments_match_source_types(
    syntax::ExpressionSyntax const& expression,
    LoweredFunctionSignature const& signature,
    GenericCallSourceResolver const& resolver
) -> bool;

auto find_matching_generic_specialization(
    std::string_view function_name,
    syntax::ExpressionSyntax const& expression,
    std::string_view expected_llvm_type,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> LoweredFunctionSignature const*;

auto infer_generic_function_specialization(
    std::string_view function_name,
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> LoweredFunctionSignature const*;

auto generic_specialization_source_ambiguity_detail(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> std::optional<std::string>;

auto generic_specialization_ambiguity_detail(
    std::string_view function_name,
    syntax::ExpressionSyntax const& expression,
    std::string_view expected_llvm_type,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> std::optional<std::string>;

auto find_matching_generic_method_specialization(
    std::string_view receiver_type_name,
    std::string_view method_name,
    syntax::ExpressionSyntax const& expression,
    std::string_view expected_llvm_type,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> LoweredFunctionSignature const*;

auto infer_generic_method_specialization(
    std::string_view receiver_type_name,
    std::string_view method_name,
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> LoweredFunctionSignature const*;

auto generic_method_specialization_ambiguity_detail(
    std::string_view receiver_type_name,
    std::string_view method_name,
    syntax::ExpressionSyntax const& expression,
    std::string_view expected_llvm_type,
    LoweringContext const& context,
    FunctionLoweringState const& state
) -> std::optional<std::string>;

}  // namespace orison::lowering
