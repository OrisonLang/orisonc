#pragma once

#include "orison/lowering/concurrency_runtime.hpp"
#include "orison/lowering/function_lowering_state.hpp"
#include "orison/lowering/lowered_value.hpp"
#include "orison/lowering/lowering_emission_context.hpp"
#include "orison/lowering/drop_metadata.hpp"
#include "orison/semantics/module_semantic_analyzer.hpp"
#include "orison/syntax/module_parser.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace orison::lowering {

enum class ConcurrencyPlanKind {
    task,
    thread,
};

enum class OwnedCleanupCallEmissionEligibility {
    metadata_only,
    declared_drop_abi,
};

struct ConcurrencyCapturePlan {
    std::string name;
    std::string source_type_name;
    std::string llvm_type;
    std::size_t field_index = 0;
    semantics::ConcurrencyCaptureKind capture_kind =
        semantics::ConcurrencyCaptureKind::parameter;
};

struct ConcurrencyEnvironmentLayout {
    std::string llvm_type;
    std::size_t size_bytes = 0;
    std::vector<ConcurrencyCapturePlan> fields;
};

struct ConcurrencyResultStorageLayout {
    std::string llvm_type;
    std::size_t size_bytes = 0;
};

struct ConcurrencyCleanupFieldPlan {
    std::string name;
    std::string source_type_name;
    std::string llvm_type;
    std::string owned_cleanup_symbol_name;
    std::size_t field_index = 0;
    semantics::ConcurrencyCaptureKind capture_kind =
        semantics::ConcurrencyCaptureKind::parameter;
};

struct ConcurrencyDropCleanupPlan {
    std::string cleanup_symbol_name;
    std::vector<OwnedCleanupAction> actions;
    OwnedCleanupCallEmissionEligibility owned_cleanup_call_emission =
        OwnedCleanupCallEmissionEligibility::metadata_only;
    bool requires_semantic_authorization = false;
    bool requires_descriptor_deallocation = false;
};

struct OwnedCleanupAuthorizationReport {
    bool authorized = false;
    std::vector<OwnedCleanupAction> semantic_lowering_blockers;
    std::vector<OwnedCleanupAction> semantic_unresolved_blockers;
    std::vector<OwnedCleanupAction> semantic_owned_cleanup_lowering_blockers;
    std::vector<OwnedCleanupAction> missing_declarations;
};

struct OwnedCleanupReadiness {
    std::string cleanup_symbol_name;
    OwnedCleanupAuthorizationReport authorization;
};

struct OwnedCleanupReadinessSnapshot {
    std::vector<semantics::OwnedCleanupLoweringAuthorization> semantic_authorizations;
    std::vector<OwnedCleanupDeclaration> emitted_declarations;
    std::vector<OwnedCleanupReadiness> cleanup_authorizations;
};

struct OwnedCleanupReadinessSummary {
    std::size_t semantic_authorized = 0;
    std::size_t semantic_blocked = 0;
    std::size_t emitted_declarations = 0;
    std::size_t cleanup_authorized = 0;
    std::size_t cleanup_blocked = 0;
};

struct OwnedCleanupReadinessBlockerSummary {
    std::size_t blocked_cleanups = 0;
    std::vector<OwnedCleanupAction> semantic_lowering_blockers;
    std::vector<OwnedCleanupAction> semantic_unresolved_blockers;
    std::vector<OwnedCleanupAction> semantic_owned_cleanup_lowering_blockers;
    std::vector<OwnedCleanupAction> missing_declarations;
};

struct ConcurrencyCleanupPlan {
    std::vector<ConcurrencyCleanupFieldPlan> owned_cleanup_candidates;
    ConcurrencyDropCleanupPlan owned_cleanup;
};

struct ConcurrencyExpressionPlan {
    ConcurrencyPlanKind kind = ConcurrencyPlanKind::task;
    ConcurrencyRuntimeOperation spawn_operation = ConcurrencyRuntimeOperation::spawn_task;
    std::string thunk_symbol_name;
    std::string cleanup_symbol_name;
    LoweredType result_type;
    std::string result_source_type_name;
    ConcurrencyEnvironmentLayout environment_layout;
    ConcurrencyResultStorageLayout result_storage;
    ConcurrencyCleanupPlan cleanup;
    std::vector<ConcurrencyCapturePlan> captures;
};

auto format_concurrency_drop_cleanup_plan(
    ConcurrencyDropCleanupPlan const& plan
) -> std::vector<std::string>;

auto drop_calls_enabled(ConcurrencyDropCleanupPlan const& plan) -> bool;

auto plan_owned_cleanup_authorization(
    ConcurrencyDropCleanupPlan const& plan,
    std::vector<OwnedCleanupDeclaration> const& declarations
) -> OwnedCleanupAuthorizationReport;

auto plan_owned_cleanup_authorization(
    ConcurrencyDropCleanupPlan const& plan,
    std::vector<OwnedCleanupDeclaration> const& declarations,
    std::vector<semantics::OwnedCleanupLoweringAuthorization> const& semantic_authorizations
) -> OwnedCleanupAuthorizationReport;

auto format_owned_cleanup_authorization_report(
    ConcurrencyDropCleanupPlan const& plan,
    OwnedCleanupAuthorizationReport const& report
) -> std::vector<std::string>;

auto plan_owned_cleanup_readiness_snapshot(
    std::vector<semantics::OwnedCleanupLoweringAuthorization> const& semantic_authorizations,
    std::vector<OwnedCleanupDeclaration> const& declarations,
    std::vector<ConcurrencyDropCleanupPlan> const& cleanups
) -> OwnedCleanupReadinessSnapshot;

auto format_owned_cleanup_readiness_snapshot_report(
    OwnedCleanupReadinessSnapshot const& snapshot
) -> std::vector<std::string>;

auto summarize_owned_cleanup_readiness(
    OwnedCleanupReadinessSnapshot const& snapshot
) -> OwnedCleanupReadinessSummary;

auto format_owned_cleanup_readiness_summary(
    OwnedCleanupReadinessSummary const& summary
) -> std::string;

auto summarize_owned_cleanup_readiness_blockers(
    OwnedCleanupReadinessSnapshot const& snapshot
) -> OwnedCleanupReadinessBlockerSummary;

auto format_owned_cleanup_readiness_blocker_report(
    OwnedCleanupReadinessBlockerSummary const& summary
) -> std::vector<std::string>;

auto format_owned_cleanup_readiness_relation_report(
    OwnedCleanupReadinessSnapshot const& snapshot
) -> std::vector<std::string>;

auto authorize_drop_cleanup_calls_for_declared_abi(
    ConcurrencyDropCleanupPlan& plan,
    std::vector<OwnedCleanupDeclaration> const& declarations
) -> bool;

auto apply_drop_cleanup_authorization_options(
    ConcurrencyDropCleanupPlan& plan,
    LlvmIrEmissionOptions const& options
) -> bool;

auto semantic_concurrency_result_type(
    syntax::ExpressionSyntax const& expression,
    LoweringEmissionContext const& context,
    semantics::SemanticAnalysisResult const* semantics
) -> std::optional<LoweredType>;

auto plan_concurrency_expression(
    syntax::ExpressionSyntax const& expression,
    std::string_view enclosing_symbol_name,
    std::size_t ordinal,
    LoweringEmissionContext const& context,
    FunctionLoweringState const& state,
    semantics::SemanticAnalysisResult const& semantics
) -> std::optional<ConcurrencyExpressionPlan>;

auto plan_concurrency_planned_drops(
    syntax::ModuleSyntax const& module,
    LoweringEmissionContext const& context,
    semantics::SemanticAnalysisResult const& semantics
) -> std::vector<OwnedCleanupDeclaration>;

auto plan_concurrency_drop_cleanups(
    syntax::ModuleSyntax const& module,
    LoweringEmissionContext const& context,
    semantics::SemanticAnalysisResult const& semantics
) -> std::vector<ConcurrencyDropCleanupPlan>;

auto plan_concurrency_owned_cleanup_actions(
    syntax::ModuleSyntax const& module,
    LoweringEmissionContext const& context,
    semantics::SemanticAnalysisResult const& semantics
) -> std::vector<OwnedCleanupAction>;

}  // namespace orison::lowering
