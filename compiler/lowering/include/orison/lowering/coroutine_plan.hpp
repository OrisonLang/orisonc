#pragma once

#include "orison/lowering/concurrency_plan.hpp"
#include "orison/lowering/target_layout.hpp"
#include "orison/semantics/module_semantic_analyzer.hpp"
#include "orison/syntax/module_parser.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <unordered_map>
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
    bool scope_exit = false;
    std::string binding_source_type;
    bool conditional = false;
};

struct CoroutinePlan {
    std::vector<CoroutineSuspensionPoint> suspensions;
};

enum class CoroutineFieldKind {
    resume_state,
    live_value,
    task_handle,
    task_result,
    task_environment,
};

struct CoroutineFrameField {
    CoroutineFieldKind kind;
    std::string binding;
    std::string llvm_type;
};

struct CoroutineFrameLayout {
    std::vector<CoroutineFrameField> fields;
    LoweredStructLayout storage;
    // Indexed in suspension order. State zero is initial entry.
    std::vector<std::vector<std::size_t>> live_fields;
};

auto layout_coroutine_frame(
    CoroutinePlan const& plan,
    std::unordered_map<std::string, ConcurrencyExpressionPlan> const& tasks,
    LoweringContext const& context,
    TargetLayout const& target = native_target_layout()
) -> std::optional<CoroutineFrameLayout>;

auto plan_async_main(
    syntax::FunctionSyntax const& function,
    semantics::SemanticAnalysisResult const& analysis,
    LoweringContext const& context
) -> std::optional<CoroutinePlan>;

// No plan means unsupported; an empty plan has no explicit or implicit waits.
auto plan_coroutine(
    syntax::FunctionSyntax const& function,
    semantics::SemanticAnalysisResult const& analysis,
    LoweringContext const& context
) -> std::optional<CoroutinePlan>;

}  // namespace orison::lowering
