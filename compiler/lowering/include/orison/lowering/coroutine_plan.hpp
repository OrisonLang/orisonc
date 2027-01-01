#pragma once

#include "orison/semantics/module_semantic_analyzer.hpp"
#include "orison/syntax/module_parser.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace orison::lowering {

struct CoroutineBinding {
    std::string name;
    std::string source_type;
};

struct CoroutineSuspensionPoint {
    std::size_t statement_index;
    std::size_t line;
    CoroutineBinding awaited_task;
    std::vector<CoroutineBinding> live_values;
    std::vector<CoroutineBinding> other_pending_tasks;
};

struct CoroutinePlan {
    std::vector<CoroutineSuspensionPoint> suspensions;
};

// No plan means unsupported; an empty plan means no explicit suspension points.
auto plan_coroutine(
    syntax::FunctionSyntax const& function,
    semantics::SemanticAnalysisResult const& analysis
) -> std::optional<CoroutinePlan>;

}  // namespace orison::lowering
