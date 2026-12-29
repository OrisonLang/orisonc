#include "orison/lowering/for_loop_lowering.hpp"

#include <llvm/ADT/APInt.h>
#include <llvm/ADT/StringRef.h>
#include <llvm/ADT/SmallString.h>

namespace orison::lowering {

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
