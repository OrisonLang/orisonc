#include "orison/lowering/coroutine_plan.hpp"
#include "orison/lowering/source_type_queries.hpp"
#include "orison/lowering/type_lowering.hpp"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace orison::lowering {
namespace {

auto scalar(std::string const& name) -> bool {
    auto type = llvm_type_for(syntax::TypeSyntax {.name = name});
    return type && *type != "void" && *type != "ptr";
}

auto plain_frame_value(std::string const& source_type, LoweringContext const& context) -> bool {
    if (scalar(source_type)) {
        return true;
    }
    if (!is_trivially_finalizable_source_type(source_type, context)) {
        return false;
    }
    // Trivial finalization alone also admits borrowed views and pointers.
    std::vector<std::string> pending {source_type};
    std::unordered_set<std::string> seen;
    while (!pending.empty()) {
        auto name = std::move(pending.back());
        pending.pop_back();
        while (auto element = array_element_source_type_name(name)) {
            name = std::move(*element);
        }
        if (scalar(name) || !seen.insert(name).second) {
            continue;
        }
        if (auto choice = context.choices.find(name); choice != context.choices.end()) {
            auto const& layout = choice->second;
            if (layout.llvm_type_name.empty() || !layout.unsupported_abi_reason.empty()) {
                return false;
            }
            for (auto const& variant : layout.variants) {
                for (auto const& payload : variant.payloads) {
                    pending.push_back(payload.source_type_name);
                }
            }
            continue;
        }
        auto record = context.records.find(name);
        if (record == context.records.end()) {
            return false;
        }
        for (auto const& field : record->second.fields) {
            pending.push_back(field.source_type_name);
        }
    }
    return true;
}

auto frame_value_type(std::string const& name, LoweringContext const& context)
    -> std::optional<std::string> {
    if (!plain_frame_value(name, context)) {
        return std::nullopt;
    }
    return llvm_type_for_source_type_name(name, context);
}

}  // namespace

auto plan_coroutine(
    syntax::FunctionSyntax const& function,
    semantics::SemanticAnalysisResult const& analysis,
    LoweringContext const& context
) -> std::optional<CoroutinePlan> {
    using syntax::ExpressionKind;
    using syntax::StatementKind;
    if (!function.is_async || analysis.has_errors() || !function.generic_parameters.empty()) {
        return std::nullopt;
    }

    std::vector<CoroutineBinding> values;
    std::vector<CoroutineBinding> pending;
    std::unordered_set<std::string> conditional_tasks;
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
        bool const await = expression.kind == ExpressionKind::unary && expression.text == "await";
        bool const standalone_await = await && statement.kind == StatementKind::expression_statement;
        if (!binding && !standalone_await && (i + 1 != function.body_statements.size() ||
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
            if (result == results.end() ||
                (result->result_type_name != "Unit" && !frame_value_type(result->result_type_name, context))) {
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

        std::vector<syntax::ExpressionSyntax const*> awaits;
        bool const comparison = binding && expression.kind == ExpressionKind::binary &&
            (expression.text == "==" || expression.text == "!=" || expression.text == "<" ||
             expression.text == "<=" || expression.text == ">" || expression.text == ">=");
        bool const negation = binding && expression.kind == ExpressionKind::unary && expression.text == "not";
        bool const conditional = binding && function.name == "main" && expression.kind == ExpressionKind::binary &&
            (expression.text == "and" || expression.text == "or") &&
            expression.left && expression.left->kind == ExpressionKind::name &&
            expression.right && expression.right->kind == ExpressionKind::unary && expression.right->text == "await";
        bool const boolean_result = comparison || negation || conditional;
        bool const allow_bool = conditional || negation || (comparison && (expression.text == "==" || expression.text == "!="));
        bool requires_bool = negation;
        bool arithmetic = false;
        auto operand_type = binding ? statement.annotated_type.name : std::string{"Int32"};
        if (boolean_result) {
            operand_type.clear();
        }
        bool integer_literal = false;
        bool float_literal = false;
        if (await) {
            awaits.push_back(&expression);
        } else if (conditional) {
            auto left = std::ranges::find(values, expression.left->text, &CoroutineBinding::name);
            if (left == values.end() || left->source_type != "Bool") {
                return std::nullopt;
            }
            last_use[left->name] = i;
            operand_type = "Bool";
            awaits.push_back(expression.right.get());
        } else if ((binding || i + 1 == function.body_statements.size()) && function.name == "main" &&
                   (expression.kind == ExpressionKind::binary || negation)) {
            // Only eager, side-effect-free operands can be delayed until all awaits resume.
            std::vector<syntax::ExpressionSyntax const*> operands {&expression};
            while (!operands.empty()) {
                auto const* node = operands.back();
                operands.pop_back();
                if (node->kind == ExpressionKind::binary && node->left && node->right &&
                    ((comparison && node == &expression) || node->text == "+" || node->text == "-" ||
                     node->text == "*" || (allow_bool && (node->text == "==" || node->text == "!=")))) {
                    if (node->text == "+" || node->text == "-" || node->text == "*") {
                        arithmetic = true;
                    } else if (node != &expression) {
                        requires_bool = true;
                    }
                    operands.push_back(node->right.get());
                    operands.push_back(node->left.get());
                } else if (allow_bool && node->kind == ExpressionKind::unary && node->text == "not" && node->left) {
                    requires_bool = true;
                    operands.push_back(node->left.get());
                } else if (allow_bool && node->kind == ExpressionKind::boolean_literal) {
                    requires_bool = true;
                } else if (node->kind == ExpressionKind::unary && node->text == "await") {
                    awaits.push_back(node);
                } else if (node->kind == ExpressionKind::name) {
                    auto local = std::ranges::find(values, node->text, &CoroutineBinding::name);
                    if (local == values.end() || (!operand_type.empty() && local->source_type != operand_type)) {
                        awaits.clear();
                        break;
                    }
                    operand_type = local->source_type;
                    last_use[node->text] = i + 1;
                } else if (node->kind == ExpressionKind::integer_literal) {
                    integer_literal = true;
                } else if (node->kind == ExpressionKind::float_literal) {
                    float_literal = true;
                } else {
                    awaits.clear();
                    break;
                }
            }
        }
        if (!awaits.empty()) {
            if (boolean_result && !statement.annotated_type.name.empty() && statement.annotated_type.name != "Bool") {
                return std::nullopt;
            }
            for (auto const* operand : awaits) {
                if (!operand->left || operand->left->kind != ExpressionKind::name) {
                    return std::nullopt;
                }
                auto task = std::ranges::find(pending, operand->left->text, &CoroutineBinding::name);
                if (task == pending.end() || conditional_tasks.contains(task->name) ||
                    (binding && task->source_type == "Unit") ||
                    (!binding && i + 1 < function.body_statements.size() && task->source_type != "Unit")) {
                    return std::nullopt;
                }
                if (!await) {
                    if (operand_type.empty()) {
                        operand_type = task->source_type;
                    }
                    bool const boolean = allow_bool && !arithmetic && operand_type == "Bool";
                    bool const floating = operand_type == "Float32" || operand_type == "Float64";
                    bool const integer = integer_signedness_for(syntax::TypeSyntax{.name = operand_type}) !=
                                         IntegerSignedness::not_integer;
                    if (task->source_type != operand_type || (requires_bool && !boolean) ||
                        (!integer && !floating && !boolean) ||
                        (integer_literal && !integer) || (float_literal && !floating)) {
                        return std::nullopt;
                    }
                }
                auto awaited = *task;
                if (conditional) {
                    // Keep the skipped handle in launch order for scope exit.
                    conditional_tasks.insert(task->name);
                } else {
                    pending.erase(task);
                }
                plan.suspensions.push_back({i, operand->line, awaited, values, pending});
                if (conditional) {
                    auto& point = plan.suspensions.back();
                    point.conditional = true;
                    point.other_pending_tasks.erase(point.other_pending_tasks.begin() + (task - pending.begin()));
                }
            }
            if (binding) {
                // The initializer has no value to spill between its own awaits.
                auto& last = plan.suspensions.back();
                last.binding_source_type = boolean_result ? "Bool" : last.awaited_task.source_type;
                values.push_back({statement.name, last.binding_source_type});
            }
            continue;
        }

        std::vector<syntax::ExpressionSyntax const*> work {&expression};
        while (!work.empty()) {
            auto const* current = work.back();
            work.pop_back();
            switch (current->kind) {
            case ExpressionKind::call: {
                if (!binding || !current->left || current->left->kind != ExpressionKind::name) {
                    return std::nullopt;
                }
                auto const& callee = current->left->text;
                if (!context.records.contains(callee) &&
                    std::ranges::none_of(context.choices, [&](auto const& choice) {
                        auto const& variants = choice.second.variants;
                        return std::ranges::find(variants, callee, &LoweredChoiceVariant::name) != variants.end();
                    })) {
                    return std::nullopt;
                }
                [[fallthrough]];
            }
            case ExpressionKind::array_literal:
                for (auto const& argument : current->arguments) {
                    work.push_back(&argument);
                }
                break;
            case ExpressionKind::name:
                if (std::ranges::find(pending, current->text, &CoroutineBinding::name) != pending.end()) {
                    return std::nullopt;
                }
                last_use[current->text] = i;
                break;
            case ExpressionKind::index_access:
                if (!current->left || current->arguments.size() != 1) {
                    return std::nullopt;
                }
                work.push_back(current->left.get());
                work.push_back(&current->arguments.front());
                break;
            case ExpressionKind::member_access:
                if (!current->left) {
                    return std::nullopt;
                }
                work.push_back(current->left.get());
                break;
            case ExpressionKind::cast:
                if (!scalar(current->text) || !current->left) {
                    return std::nullopt;
                }
                work.push_back(current->left.get());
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
            // Nominal locals are cleanup candidates even when every field is trivial.
            if (fact == facts.end() || !frame_value_type(fact->type_name, context)) {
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
    // Scope exit synchronizes unconsumed handles in the same order as normal cleanup.
    for (std::size_t i = 0; i < pending.size(); ++i) {
        plan.suspensions.push_back(CoroutineSuspensionPoint {
            .statement_index = function.body_statements.size() - 1,
            .line = function.body_statements.back().line,
            .awaited_task = pending[i],
            .other_pending_tasks = {pending.begin() + i + 1, pending.end()},
            .scope_exit = true,
            .conditional = conditional_tasks.contains(pending[i].name),
        });
    }
    return plan;
}

auto plan_async_main(
    syntax::FunctionSyntax const& function,
    semantics::SemanticAnalysisResult const& analysis,
    LoweringContext const& context
) -> std::optional<CoroutinePlan> {
    if (function.name != "main" || !function.parameters.empty() || function.return_type.name != "Int32") {
        return std::nullopt;
    }
    auto plan = plan_coroutine(function, analysis, context);
    if (!plan || plan->suspensions.empty()) {
        return std::nullopt;
    }
    auto const& body = function.body_statements;
    if (body.back().kind != syntax::StatementKind::expression_statement &&
        body.back().kind != syntax::StatementKind::return_statement) {
        return std::nullopt;
    }
    for (auto const& point : plan->suspensions) {
        if (point.scope_exit) {
            continue;
        }
        if (point.statement_index + 1 == body.size()) {
            if (point.awaited_task.source_type != "Int32") {
                return std::nullopt;
            }
            continue;
        }
        auto expected = point.awaited_task.source_type == "Unit"
            ? syntax::StatementKind::expression_statement : syntax::StatementKind::let_binding;
        if (body[point.statement_index].kind != expected) {
            return std::nullopt;
        }
    }
    return plan;
}

auto layout_coroutine_frame(
    CoroutinePlan const& plan,
    std::unordered_map<std::string, ConcurrencyExpressionPlan> const& tasks,
    LoweringContext const& context,
    TargetLayout const& target
) -> std::optional<CoroutineFrameLayout> {
    using Kind = CoroutineFieldKind;
    CoroutineFrameLayout frame;
    if (plan.suspensions.empty()) {
        return frame;
    }
    frame.fields.push_back({Kind::resume_state, {}, "i32"});
    for (auto const& point : plan.suspensions) {
        auto& live = frame.live_fields.emplace_back();
        live.push_back(0);
        auto add = [&](Kind kind, std::string const& name, std::string_view type) {
            auto field = std::ranges::find_if(frame.fields, [&](auto const& candidate) {
                return candidate.kind == kind && candidate.binding == name;
            });
            auto index = static_cast<std::size_t>(field - frame.fields.begin());
            if (field == frame.fields.end()) {
                frame.fields.push_back({kind, name, std::string(type)});
            } else if (field->llvm_type != type) {
                return false;
            }
            live.push_back(index);
            return true;
        };
        auto add_task = [&](CoroutineBinding const& binding) {
            auto found = tasks.find(binding.name);
            if (found == tasks.end()) {
                return false;
            }
            auto const& task = found->second;
            auto type = binding.source_type == "Unit" ? std::optional<std::string>{"void"}
                                                      : frame_value_type(binding.source_type, context);
            if (task.kind != ConcurrencyPlanKind::task || task.result_source_type_name != binding.source_type ||
                !type || task.result_storage.llvm_type != *type ||
                (*type == "void" && task.result_storage.size_bytes != 0)) {
                return false;
            }
            // Unit needs synchronization and captures, but has no result address.
            return add(Kind::task_handle, binding.name, "ptr") &&
                   (*type == "void" || add(Kind::task_result, binding.name, *type)) &&
                   (task.captures.empty() ||
                    add(Kind::task_environment, binding.name, task.environment_layout.llvm_type));
        };
        if (!add_task(point.awaited_task)) {
            return std::nullopt;
        }
        for (auto const& pending : point.other_pending_tasks) {
            if (!add_task(pending)) {
                return std::nullopt;
            }
        }
        for (auto const& value : point.live_values) {
            auto type = frame_value_type(value.source_type, context);
            if (!type || !add(Kind::live_value, value.name, *type)) {
                return std::nullopt;
            }
        }
    }
    std::vector<std::string_view> types;
    for (auto const& field : frame.fields) {
        types.push_back(field.llvm_type);
    }
    auto storage = lowered_struct_layout_bytes(types, context, target);
    if (!storage) {
        return std::nullopt;
    }
    frame.storage = std::move(*storage);
    return frame;
}

}  // namespace orison::lowering
