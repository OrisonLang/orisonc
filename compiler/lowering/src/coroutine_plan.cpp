#include "orison/lowering/coroutine_plan.hpp"
#include "orison/lowering/type_lowering.hpp"

#include <algorithm>
#include <unordered_map>

namespace orison::lowering {
namespace {

auto scalar(std::string const& name) -> bool {
    auto type = llvm_type_for(syntax::TypeSyntax {.name = name});
    return type && *type != "void" && *type != "ptr";
}

}  // namespace

auto plan_coroutine(
    syntax::FunctionSyntax const& function,
    semantics::SemanticAnalysisResult const& analysis
) -> std::optional<CoroutinePlan> {
    using syntax::ExpressionKind;
    using syntax::StatementKind;
    if (!function.is_async || analysis.has_errors() || !function.generic_parameters.empty()) {
        return std::nullopt;
    }

    std::vector<CoroutineBinding> values;
    std::vector<CoroutineBinding> pending;
    std::unordered_map<std::string, std::size_t> last_use;
    for (auto const& parameter : function.parameters) {
        if (!scalar(parameter.type.name) || !parameter.type.generic_arguments.empty()) {
            return std::nullopt;
        }
        values.push_back({parameter.name, parameter.type.name});
    }

    CoroutinePlan plan;
    for (std::size_t i = 0; i < function.body_statements.size(); ++i) {
        auto const& statement = function.body_statements[i];
        auto const& expression = statement.expression;
        bool const binding = statement.kind == StatementKind::let_binding;
        if (!binding && (i + 1 != function.body_statements.size() ||
            (statement.kind != StatementKind::return_statement &&
             statement.kind != StatementKind::expression_statement))) {
            return std::nullopt;
        }

        if (expression.kind == ExpressionKind::task && binding) {
            auto const& results = analysis.concurrency_expressions;
            auto result = std::ranges::find_if(results, [&](auto const& fact) {
                return fact.line == expression.line &&
                       fact.expression_kind == semantics::ConcurrencyExpressionKind::task;
            });
            if (result == results.end() || !scalar(result->result_type_name)) {
                return std::nullopt;
            }
            pending.push_back({statement.name, result->result_type_name});
            // Task bodies execute separately. Only their captures are uses here.
            for (auto const& capture : analysis.concurrency_captures) {
                if (capture.expression_line == expression.line) {
                    last_use[capture.name] = i;
                }
            }
            continue;
        }

        if (expression.kind == ExpressionKind::unary && expression.text == "await") {
            if (!expression.left || expression.left->kind != ExpressionKind::name) {
                return std::nullopt;
            }
            auto task = std::ranges::find(pending, expression.left->text, &CoroutineBinding::name);
            if (task == pending.end()) {
                return std::nullopt;
            }
            auto awaited = *task;
            pending.erase(task);
            plan.suspensions.push_back({i, expression.line, awaited, values, pending});
            if (binding) {
                values.push_back({statement.name, awaited.source_type});
            }
            continue;
        }

        std::vector<syntax::ExpressionSyntax const*> work {&expression};
        while (!work.empty()) {
            auto const* current = work.back();
            work.pop_back();
            switch (current->kind) {
            case ExpressionKind::name:
                if (std::ranges::find(pending, current->text, &CoroutineBinding::name) != pending.end()) {
                    return std::nullopt;
                }
                last_use[current->text] = i;
                break;
            case ExpressionKind::binary:
            case ExpressionKind::unary:
                if (current->text == "await") {
                    return std::nullopt;
                }
                if (current->left) work.push_back(current->left.get());
                if (current->right) work.push_back(current->right.get());
                break;
            case ExpressionKind::integer_literal:
            case ExpressionKind::float_literal:
            case ExpressionKind::boolean_literal:
                break;
            default:
                return std::nullopt;
            }
        }
        if (binding) {
            auto const& facts = analysis.semantic_module.ownership_facts;
            auto fact = std::ranges::find_if(facts, [&](auto const& value) {
                return value.line == statement.line && value.owner_name == statement.name;
            });
            if (fact == facts.end() || fact->requires_drop || !scalar(fact->type_name)) {
                return std::nullopt;
            }
            values.push_back({statement.name, fact->type_name});
        }
    }
    for (auto& point : plan.suspensions) {
        std::erase_if(point.live_values, [&](auto const& value) {
            auto use = last_use.find(value.name);
            return use == last_use.end() || use->second <= point.statement_index;
        });
    }
    return plan;
}

}  // namespace orison::lowering
