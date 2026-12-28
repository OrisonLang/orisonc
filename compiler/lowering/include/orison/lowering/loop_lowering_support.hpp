#pragma once

#include "orison/lowering/function_lowering_state.hpp"

#include <utility>

namespace orison::lowering {

enum class StatementFlow {
    falls_through,
    terminated,
    returns_from_function,
    failed,
};

constexpr auto terminates_current_block(StatementFlow flow) -> bool {
    return flow == StatementFlow::terminated || flow == StatementFlow::returns_from_function;
}

class LoopTargetScope {
public:
    LoopTargetScope(FunctionLoweringState& state, LoopTargets targets)
        : state_(state) {
        targets.concurrency_baseline = state.concurrency_baseline();
        state_.loop_targets.push_back(std::move(targets));
    }

    ~LoopTargetScope() {
        state_.loop_targets.pop_back();
    }

    LoopTargetScope(LoopTargetScope const&) = delete;
    auto operator=(LoopTargetScope const&) -> LoopTargetScope& = delete;

private:
    FunctionLoweringState& state_;
};

}  // namespace orison::lowering
