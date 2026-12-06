#pragma once

#include "orison/diagnostics/diagnostic_bag.hpp"
#include "orison/source/source_file.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace orison::syntax {

enum class Visibility {
    public_visibility,
    package_visibility,
    private_visibility,
};

struct TypeSyntax {
    std::string name;
    std::vector<TypeSyntax> generic_arguments;
};

struct ImportSyntax {
    std::size_t line = 0;
    std::string name;
    std::string alias;
    std::string from_package;
};

struct TypeAliasSyntax {
    Visibility visibility = Visibility::package_visibility;
    std::size_t line = 0;
    std::string name;
    TypeSyntax aliased_type;
};

struct NamedTypeSyntax {
    std::size_t line = 0;
    std::string name;
    TypeSyntax type;
};

struct FieldSyntax {
    Visibility visibility = Visibility::private_visibility;
    std::size_t line = 0;
    std::string name;
    TypeSyntax type;
};

struct ParameterSyntax {
    std::size_t line = 0;
    std::string name;
    TypeSyntax type;
};

struct WhereConstraintSyntax {
    std::size_t line = 0;
    std::string parameter_name;
    std::vector<TypeSyntax> requirements;
    std::vector<std::size_t> requirement_lines;
};

struct ForeignImportFunctionSyntax {
    std::size_t line = 0;
    std::string name;
    std::vector<ParameterSyntax> parameters;
    TypeSyntax return_type;
    std::string external_name;
};

struct ForeignImportBlockSyntax {
    std::size_t line = 0;
    std::string abi;
    std::string library_name;
    std::vector<ForeignImportFunctionSyntax> functions;
};

struct StatementSyntax;

enum class ExpressionKind {
    name,
    integer_literal,
    float_literal,
    string_literal,
    boolean_literal,
    array_literal,
    task,
    thread,
    unary,
    cast,
    call,
    member_access,
    null_safe_member_access,
    index_access,
    binary,
    ternary,
};

struct ExpressionSyntax {
    ExpressionKind kind = ExpressionKind::name;
    std::size_t line = 0;
    bool is_tail_call = false;
    std::string text;
    std::vector<TypeSyntax> generic_arguments;
    std::vector<ExpressionSyntax> arguments;
    std::vector<std::unique_ptr<StatementSyntax>> nested_statements;
    std::unique_ptr<ExpressionSyntax> left;
    std::unique_ptr<ExpressionSyntax> right;
    std::unique_ptr<ExpressionSyntax> alternate;
};

struct ConstantSyntax {
    Visibility visibility = Visibility::package_visibility;
    std::size_t line = 0;
    std::string name;
    TypeSyntax type;
    ExpressionSyntax initializer;
};

struct SwitchCaseSyntax {
    bool is_default = false;
    ExpressionSyntax pattern;
    std::vector<std::unique_ptr<StatementSyntax>> statements;
};

enum class StatementKind {
    let_binding,
    var_binding,
    assignment_statement,
    return_statement,
    recur_statement,
    break_statement,
    continue_statement,
    switch_statement,
    guard_statement,
    if_statement,
    while_statement,
    repeat_statement,
    for_statement,
    unsafe_statement,
    defer_statement,
    expression_statement,
};

struct StatementSyntax {
    StatementKind kind = StatementKind::expression_statement;
    std::size_t line = 0;
    bool valid = true;
    std::string name;
    TypeSyntax annotated_type;
    ExpressionSyntax assignment_target;
    std::string assignment_operator = "=";
    ExpressionSyntax expression;
    std::vector<ExpressionSyntax> arguments;
    std::vector<StatementSyntax> nested_statements;
    std::vector<StatementSyntax> alternate_statements;
    std::vector<SwitchCaseSyntax> switch_cases;
};

struct RecordSyntax {
    Visibility visibility = Visibility::package_visibility;
    std::size_t line = 0;
    std::string name;
    std::vector<std::string> generic_parameters;
    std::vector<std::size_t> generic_parameter_lines;
    std::vector<FieldSyntax> fields;
};

struct ChoiceVariantSyntax {
    std::size_t line = 0;
    std::string name;
    std::vector<NamedTypeSyntax> payloads;
};

struct ChoiceSyntax {
    Visibility visibility = Visibility::package_visibility;
    std::size_t line = 0;
    std::string name;
    std::vector<std::string> generic_parameters;
    std::vector<std::size_t> generic_parameter_lines;
    std::vector<ChoiceVariantSyntax> variants;
};

struct InterfaceMethodSyntax {
    std::size_t line = 0;
    std::string name;
    std::vector<std::string> generic_parameters;
    std::vector<std::size_t> generic_parameter_lines;
    std::vector<ParameterSyntax> parameters;
    TypeSyntax return_type;
    std::vector<WhereConstraintSyntax> where_constraints;
};

struct InterfaceSyntax {
    Visibility visibility = Visibility::package_visibility;
    std::size_t line = 0;
    std::string name;
    std::vector<std::string> generic_parameters;
    std::vector<std::size_t> generic_parameter_lines;
    std::vector<InterfaceMethodSyntax> methods;
};

struct FunctionSyntax {
    Visibility visibility = Visibility::package_visibility;
    std::size_t line = 0;
    bool is_async = false;
    bool is_unsafe = false;
    bool has_exclusive_receiver_parameter = false;
    bool has_shared_receiver_parameter = false;
    std::string name;
    std::vector<std::string> generic_parameters;
    std::vector<std::size_t> generic_parameter_lines;
    std::vector<ParameterSyntax> parameters;
    TypeSyntax return_type;
    std::vector<WhereConstraintSyntax> where_constraints;
    std::vector<StatementSyntax> body_statements;
};

struct ForeignExportSyntax {
    std::string abi;
    std::string external_name;
    FunctionSyntax function;
};

struct ImplementationSyntax {
    std::size_t line = 0;
    TypeSyntax interface_type;
    TypeSyntax receiver_type;
    std::vector<FunctionSyntax> methods;
};

struct ExtensionSyntax {
    std::size_t line = 0;
    TypeSyntax receiver_type;
    std::vector<FunctionSyntax> methods;
};

struct ModuleSyntax {
    std::string package_name;
    std::vector<ImportSyntax> imports;
    std::vector<ForeignImportBlockSyntax> foreign_imports;
    std::vector<ForeignExportSyntax> foreign_exports;
    std::vector<ConstantSyntax> constants;
    std::vector<TypeAliasSyntax> type_aliases;
    std::vector<RecordSyntax> records;
    std::vector<ChoiceSyntax> choices;
    std::vector<InterfaceSyntax> interfaces;
    std::vector<ImplementationSyntax> implementations;
    std::vector<ExtensionSyntax> extensions;
    std::vector<FunctionSyntax> functions;
    std::size_t top_level_declaration_count = 0;
};

struct ParseResult {
    ModuleSyntax module;
    diagnostics::DiagnosticBag diagnostics;
};

class ModuleParser {
public:
    auto parse(source::SourceFile const& source_file) const -> ParseResult;
};

}  // namespace orison::syntax
