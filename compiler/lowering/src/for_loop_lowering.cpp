#include "orison/lowering/for_loop_lowering.hpp"
#include "orison/lowering/syntax_traversal.hpp"

#include <llvm/ADT/APInt.h>
#include <llvm/ADT/StringRef.h>
#include <llvm/ADT/SmallString.h>
#include <unordered_set>

namespace orison::lowering {

auto temporary_array_item_uses_are_scalar(
    syntax::StatementSyntax const& statement,
    LoweringEmissionContext const& context,
    FunctionLoweringState const& state
) -> bool {
    using Kind = syntax::ExpressionKind;
    // Standalone lowering and unresolved specializations may lack a checked binding.
    for (auto const& item : context.lowering.borrowed_iteration_items) {
        if (item.line == statement.line && item.owner_name == statement.name &&
            item.type_name == state.source_type_names.at(statement.name)) {
            return true;
        }
    }
    // The item aliases the owner. Only a scalar projection can escape the loop.
    for (auto const& child : statement.nested_statements) {
        bool safe = true;
        std::unordered_set<syntax::ExpressionSyntax const*> scalar_roots;
        walk_statement_expressions(child, [&](syntax::ExpressionSyntax const& expression) {
            if (expression.kind == Kind::task || expression.kind == Kind::thread ||
                (expression.kind == Kind::call &&
                 (expression.text == "address_of" || (expression.left && expression.left->text == "address_of")))) {
                walk_expression_tree(expression, [&](syntax::ExpressionSyntax const& nested) {
                    if (nested.kind == Kind::name && nested.text == statement.name) {
                        safe = false;
                    }
                });
            }
            if (expression.kind == Kind::name && expression.text == statement.name) {
                safe = safe && scalar_roots.contains(&expression);
                return;
            }
            auto root = &expression;
            while (root->left && (root->kind == Kind::member_access || root->kind == Kind::index_access)) {
                root = root->left.get();
            }
            if (root == &expression || root->kind != Kind::name || root->text != statement.name) {
                return;
            }
            auto type = source_type_name_for_expression(expression, context.lowering, state);
            if (type && llvm_type_for(syntax::TypeSyntax {*type, {}}).has_value()) {
                scalar_roots.insert(root);
            }
        });
        if (!safe) {
            return false;
        }
    }
    return true;
}

auto integer_literal_array_initializer(
    std::vector<syntax::ExpressionSyntax> const& elements,
    LoweredType const& type
) -> std::optional<std::string> {
    using Kind = syntax::ExpressionKind;
    auto const signed_value = type.signedness == IntegerSignedness::signed_integer;
    unsigned width = 0;
    if (type.signedness == IntegerSignedness::not_integer || !type.type.starts_with("i") ||
        llvm::StringRef(type.type).drop_front().getAsInteger(10, width) || width == 0) {
        return std::nullopt;
    }

    // Never evaluate calls or binding reads ahead of the loop body.
    auto result = std::ostringstream {};
    result << "[" << elements.size() << " x " << type.type << "] [";
    for (auto const& element : elements) {
        auto const* literal = &element;
        if (literal->kind == Kind::cast && literal->left) {
            literal = literal->left.get();
        }
        auto const negative = literal->kind == Kind::unary && literal->text == "-";
        if (negative && signed_value && literal->left) {
            literal = literal->left.get();
        }
        if (literal->kind != Kind::integer_literal) {
            return std::nullopt;
        }
        auto digits = llvm::StringRef(literal->text);
        auto const base = digits.consume_front_insensitive("0x") ? 16 :
                          digits.consume_front_insensitive("0b") ? 2 : 10;
        llvm::APInt magnitude;
        if (digits.getAsInteger(base, magnitude) ||
            (magnitude.getActiveBits() > width - signed_value &&
             !(negative && magnitude.getActiveBits() == width && magnitude.isPowerOf2()))) {
            return std::nullopt;
        }
        llvm::SmallString<40> decimal;
        magnitude.toStringUnsigned(decimal);
        if (&element != &elements.front()) {
            result << ", ";
        }
        result << type.type << " " << (negative ? "-" : "") << decimal.c_str();
    }
    result << "]";
    return result.str();
}

auto plan_for_loop_blocks(FunctionLoweringState& state, std::size_t iteration_count)
    -> ForLoopBlockPlan {
    auto const block_index = next_llvm_block_index(state.next_block_index);
    auto plan = ForLoopBlockPlan {
        .exit_block = llvm_block_name("for.exit", block_index),
        .iteration_blocks = {},
    };
    plan.iteration_blocks.reserve(iteration_count);
    for (auto index = std::size_t {0}; index < iteration_count; ++index) {
        plan.iteration_blocks.push_back(llvm_block_name("for.iteration", block_index, index));
    }
    return plan;
}

auto next_for_iteration_target(ForLoopBlockPlan const& plan, std::size_t index)
    -> std::string const& {
    return index + 1 < plan.iteration_blocks.size() ? plan.iteration_blocks[index + 1]
                                                    : plan.exit_block;
}

}  // namespace orison::lowering
