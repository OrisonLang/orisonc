#include "orison/lowering/concurrency_plan.hpp"
#include "orison/lowering/coroutine_plan.hpp"
#include "orison/lowering/lowering_context.hpp"
#include "orison/lowering/lowering_emission_context.hpp"
#include "orison/lowering/string_constants.hpp"
#include "orison/semantics/module_semantic_analyzer.hpp"
#include "orison/source/source_file.hpp"
#include "orison/syntax/module_parser.hpp"

#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <unistd.h>

int main() {
    auto original_temp_root = std::filesystem::temp_directory_path();
    auto smoke_temp_root =
        original_temp_root / ("orison_concurrency_plan_smoke_" + std::to_string(static_cast<long long>(::getpid())));
    std::filesystem::remove_all(smoke_temp_root);
    std::filesystem::create_directories(smoke_temp_root);
    auto smoke_temp_root_text = smoke_temp_root.string();
    assert(::setenv("TMPDIR", smoke_temp_root_text.c_str(), 1) == 0);

    auto path = std::filesystem::temp_directory_path() / "orison_concurrency_plan_smoke.or";
    {
        auto output = std::ofstream(path);
        output << "package demo.concurrency\n"
                  "\n"
                  "record Payload\n"
                  "    public value: Int64\n"
                  "\n"
                  "async function compute(value: Int64) -> Int64\n"
                  "    let pending = task\n"
                  "        value + value\n"
                  "\n"
                  "    await pending\n"
                  "\n"
                  "function on_thread(value: Int64) -> Int64\n"
                  "    let worker = thread\n"
                  "        value + value\n"
                  "\n"
                  "    worker.join()\n"
                  "\n"
                  "implements Shareable for Payload\n"
                  "    function placeholder(this: shared This) -> Unit\n"
                  "        return\n"
                  "\n"
                  "async function nested(outer_payload: Payload, inner_payload: Payload) -> Int64\n"
                  "    let outer = task\n"
                  "        let outer_value = outer_payload.value\n"
                  "        let inner = task\n"
                  "            inner_payload.value\n"
                  "        outer_value + await inner\n"
                  "    await outer\n";
    }

    auto source = orison::source::SourceFile::read(path);
    assert(source.has_value());
    auto parser = orison::syntax::ModuleParser {};
    auto parse_result = parser.parse(*source);
    assert(!parse_result.diagnostics.has_errors());

    auto semantic_result = orison::semantics::ModuleSemanticAnalyzer {}.analyze(parse_result.module);
    assert(!semantic_result.has_errors());

    auto diagnostics = orison::diagnostics::DiagnosticBag {};
    auto lowering = orison::lowering::build_lowering_context(parse_result.module, diagnostics);
    assert(!diagnostics.has_errors());
    auto context = orison::lowering::LoweringEmissionContext {
        .lowering = lowering,
        .string_constants = orison::lowering::collect_string_constants(parse_result.module),
        .options = {},
    };

    auto state = orison::lowering::FunctionLoweringState {};
    state.immutable_bindings.emplace("value", orison::lowering::LoweredExpression {
        .type = "i64",
        .value = "%value",
        .signedness = orison::lowering::IntegerSignedness::signed_integer,
    });
    state.source_type_names.emplace("value", "Int64");

    auto const& task_expression = parse_result.module.functions[0].body_statements[0].expression;
    auto task_plan = orison::lowering::plan_concurrency_expression(
        task_expression,
        "compute",
        0,
        context,
        state,
        semantic_result
    );
    assert(task_plan.has_value());
    assert(task_plan->kind == orison::lowering::ConcurrencyPlanKind::task);
    assert(task_plan->spawn_operation == orison::lowering::ConcurrencyRuntimeOperation::spawn_task);
    assert(task_plan->thunk_symbol_name == "__orison_task_thunk.compute.7.0");
    assert(task_plan->cleanup_symbol_name == "__orison_task_cleanup.compute.7.0");
    assert(task_plan->result_type.type == "i64");
    assert(task_plan->result_type.signedness == orison::lowering::IntegerSignedness::signed_integer);
    assert(task_plan->result_source_type_name == "Int64");
    assert(task_plan->captures.size() == 1);
    assert(task_plan->captures.front().name == "value");
    assert(task_plan->captures.front().source_type_name == "Int64");
    assert(task_plan->captures.front().llvm_type == "i64");
    assert(task_plan->captures.front().field_index == 0);
    assert(task_plan->environment_layout.llvm_type == "{ i64 }");
    assert(task_plan->environment_layout.size_bytes == 8);
    assert(task_plan->environment_layout.fields.size() == 1);
    assert(task_plan->environment_layout.fields.front().name == "value");
    assert(task_plan->environment_layout.fields.front().field_index == 0);
    assert(task_plan->cleanup.owned_cleanup_candidates.empty());
    assert(task_plan->cleanup.owned_cleanup.cleanup_symbol_name == "__orison_task_cleanup.compute.7.0");
    assert(task_plan->cleanup.owned_cleanup.actions.empty());
    assert(!orison::lowering::drop_calls_enabled(task_plan->cleanup.owned_cleanup));
    auto empty_drop_cleanup_report =
        orison::lowering::format_concurrency_drop_cleanup_plan(task_plan->cleanup.owned_cleanup);
    assert(empty_drop_cleanup_report.size() == 1);
    assert(
        empty_drop_cleanup_report.front() ==
        "drop cleanup plan __orison_task_cleanup.compute.7.0 actions 0 descriptor deallocation not-required "
        "drop calls disabled (metadata only)"
    );
    assert(task_plan->result_storage.llvm_type == "i64");
    assert(task_plan->result_storage.size_bytes == 8);

    auto const& thread_expression = parse_result.module.functions[1].body_statements[0].expression;
    auto thread_plan = orison::lowering::plan_concurrency_expression(
        thread_expression,
        "on_thread",
        0,
        context,
        state,
        semantic_result
    );
    assert(thread_plan.has_value());
    assert(thread_plan->kind == orison::lowering::ConcurrencyPlanKind::thread);
    assert(thread_plan->spawn_operation == orison::lowering::ConcurrencyRuntimeOperation::spawn_thread);
    assert(thread_plan->thunk_symbol_name == "__orison_thread_thunk.on_thread.13.0");
    assert(thread_plan->cleanup_symbol_name == "__orison_thread_cleanup.on_thread.13.0");
    assert(thread_plan->result_type.type == "i64");
    assert(thread_plan->result_source_type_name == "Int64");
    assert(thread_plan->captures.size() == 1);
    assert(thread_plan->captures.front().name == "value");
    assert(thread_plan->captures.front().capture_kind == orison::semantics::ConcurrencyCaptureKind::parameter);
    assert(thread_plan->captures.front().field_index == 0);
    assert(thread_plan->environment_layout.llvm_type == "{ i64 }");
    assert(thread_plan->environment_layout.size_bytes == 8);
    assert(thread_plan->environment_layout.fields.size() == 1);
    assert(thread_plan->cleanup.owned_cleanup_candidates.empty());
    assert(thread_plan->cleanup.owned_cleanup.cleanup_symbol_name == "__orison_thread_cleanup.on_thread.13.0");
    assert(thread_plan->cleanup.owned_cleanup.actions.empty());
    assert(!orison::lowering::drop_calls_enabled(thread_plan->cleanup.owned_cleanup));
    assert(thread_plan->result_storage.llvm_type == "i64");
    assert(thread_plan->result_storage.size_bytes == 8);

    auto record_thread_expression = orison::syntax::ExpressionSyntax {};
    record_thread_expression.kind = orison::syntax::ExpressionKind::thread;
    record_thread_expression.line = 20;
    auto record_thread_result = std::make_unique<orison::syntax::StatementSyntax>();
    record_thread_result->kind = orison::syntax::StatementKind::expression_statement;
    record_thread_result->line = 21;
    record_thread_result->expression.kind = orison::syntax::ExpressionKind::integer_literal;
    record_thread_result->expression.line = 21;
    record_thread_result->expression.text = "1";
    record_thread_expression.nested_statements.push_back(std::move(record_thread_result));

    auto record_semantics = orison::semantics::SemanticAnalysisResult {};
    record_semantics.concurrency_captures.push_back(orison::semantics::ConcurrencyCapture {
        .line = 21,
        .expression_line = 20,
        .name = "payload",
        .type_name = "Payload",
        .expression_kind = orison::semantics::ConcurrencyExpressionKind::thread,
        .capture_kind = orison::semantics::ConcurrencyCaptureKind::immutable_outer_local,
    });
    record_semantics.concurrency_captures.push_back(orison::semantics::ConcurrencyCapture {
        .line = 21,
        .expression_line = 20,
        .name = "payload",
        .type_name = "Payload",
        .expression_kind = orison::semantics::ConcurrencyExpressionKind::thread,
        .capture_kind = orison::semantics::ConcurrencyCaptureKind::immutable_outer_local,
    });
    record_semantics.concurrency_captures.push_back(orison::semantics::ConcurrencyCapture {
        .line = 23,
        .expression_line = 22,
        .name = "nested_payload",
        .type_name = "Payload",
        .expression_kind = orison::semantics::ConcurrencyExpressionKind::thread,
        .capture_kind = orison::semantics::ConcurrencyCaptureKind::immutable_outer_local,
    });

    auto record_plan = orison::lowering::plan_concurrency_expression(
        record_thread_expression,
        "record_worker",
        2,
        context,
        state,
        record_semantics
    );
    assert(record_plan.has_value());
    assert(record_plan->captures.size() == 1);
    assert(record_plan->captures.front().name == "payload");
    assert(record_plan->captures.front().source_type_name == "Payload");
    assert(record_plan->captures.front().llvm_type == "%record.Payload");
    assert(record_plan->environment_layout.llvm_type == "{ %record.Payload }");
    assert(record_plan->environment_layout.size_bytes == 8);
    assert(record_plan->cleanup.owned_cleanup_candidates.size() == 1);
    assert(record_plan->cleanup.owned_cleanup_candidates.front().name == "payload");
    assert(record_plan->cleanup.owned_cleanup_candidates.front().source_type_name == "Payload");
    assert(record_plan->cleanup.owned_cleanup_candidates.front().llvm_type == "%record.Payload");
    assert(
        record_plan->cleanup.owned_cleanup_candidates.front().owned_cleanup_symbol_name ==
        "__orison_owned_cleanup.Payload.demo.concurrency"
    );
    assert(record_plan->cleanup.owned_cleanup_candidates.front().field_index == 0);
    assert(
        record_plan->cleanup.owned_cleanup_candidates.front().capture_kind ==
        orison::semantics::ConcurrencyCaptureKind::immutable_outer_local
    );
    assert(record_plan->cleanup.owned_cleanup.cleanup_symbol_name == "__orison_thread_cleanup.record_worker.20.2");
    assert(record_plan->cleanup.owned_cleanup.actions.size() == 1);
    assert(record_plan->cleanup.owned_cleanup.actions.front().capture_name == "payload");
    assert(record_plan->cleanup.owned_cleanup.actions.front().source_type_name == "Payload");
    assert(
        record_plan->cleanup.owned_cleanup.actions.front().symbol_name ==
        "__orison_owned_cleanup.Payload.demo.concurrency"
    );
    assert(record_plan->cleanup.owned_cleanup.actions.front().field_index == 0);
    assert(record_plan->cleanup.owned_cleanup.actions.front().discovery_line == 20);
    assert(record_plan->cleanup.owned_cleanup.requires_semantic_authorization);
    assert(!orison::lowering::drop_calls_enabled(record_plan->cleanup.owned_cleanup));

    auto nested_cleanup_plans = orison::lowering::plan_concurrency_drop_cleanups(
        parse_result.module,
        context,
        semantic_result
    );
    assert(nested_cleanup_plans.size() == 2);
    assert(nested_cleanup_plans[0].cleanup_symbol_name == "__orison_task_cleanup.nested.23.0");
    assert(nested_cleanup_plans[0].actions.size() == 2);
    assert(nested_cleanup_plans[0].actions[0].capture_name == "outer_payload");
    assert(nested_cleanup_plans[0].actions[0].field_index == 0);
    assert(nested_cleanup_plans[0].actions[0].discovery_line == 23);
    assert(nested_cleanup_plans[0].actions[1].capture_name == "inner_payload");
    assert(nested_cleanup_plans[0].actions[1].field_index == 1);
    assert(nested_cleanup_plans[0].actions[1].discovery_line == 23);
    assert(nested_cleanup_plans[0].requires_semantic_authorization);
    assert(!orison::lowering::drop_calls_enabled(nested_cleanup_plans[0]));
    assert(
        nested_cleanup_plans[1].cleanup_symbol_name ==
        "__orison_task_cleanup.__orison_task_thunk_nested_23_0.25.0"
    );
    assert(nested_cleanup_plans[1].actions.size() == 1);
    assert(nested_cleanup_plans[1].actions[0].capture_name == "inner_payload");
    assert(nested_cleanup_plans[1].actions[0].field_index == 0);
    assert(nested_cleanup_plans[1].actions[0].discovery_line == 25);
    assert(nested_cleanup_plans[1].requires_semantic_authorization);
    assert(!orison::lowering::drop_calls_enabled(nested_cleanup_plans[1]));

    auto nested_cleanup_actions = orison::lowering::plan_concurrency_owned_cleanup_actions(
        parse_result.module,
        context,
        semantic_result
    );
    assert(nested_cleanup_actions.size() == 3);
    auto nested_payload_declaration = orison::lowering::OwnedCleanupDeclaration {
        .symbol_name = "__orison_owned_cleanup.Payload.demo.concurrency",
        .source_type_name = "Payload",
        .discovery_line = 23,
        .emit_declaration = true,
    };
    auto nested_declaration_only_readiness = orison::lowering::plan_owned_cleanup_readiness_snapshot(
        {},
        {nested_payload_declaration},
        nested_cleanup_plans
    );
    assert(nested_declaration_only_readiness.cleanup_authorizations.size() == 2);
    assert(!nested_declaration_only_readiness.cleanup_authorizations[0].authorization.authorized);
    assert(
        nested_declaration_only_readiness.cleanup_authorizations[0].authorization.semantic_unresolved_blockers.size() ==
        2
    );
    assert(nested_declaration_only_readiness.cleanup_authorizations[0].authorization.missing_declarations.empty());
    assert(!nested_declaration_only_readiness.cleanup_authorizations[1].authorization.authorized);
    assert(
        nested_declaration_only_readiness.cleanup_authorizations[1].authorization.semantic_unresolved_blockers.size() ==
        1
    );
    assert(nested_declaration_only_readiness.cleanup_authorizations[1].authorization.missing_declarations.empty());

    auto nested_payload_authorization = orison::semantics::OwnedCleanupLoweringAuthorization {
        .site = orison::semantics::OwnedCleanupSite {
            .source_type_name = "Payload",
            .abi_symbol_name = "__orison_owned_cleanup.Payload.demo.concurrency",
            .owner_name = "inner_payload",
            .site_line = 25,
        },
        .semantic_resolved = true,
        .semantic_owned_cleanup_lowering_enabled = true,
        .authorized = true,
    };
    auto nested_authorized_readiness = orison::lowering::plan_owned_cleanup_readiness_snapshot(
        {nested_payload_authorization},
        {nested_payload_declaration},
        nested_cleanup_plans
    );
    assert(nested_authorized_readiness.semantic_authorizations.size() == 1);
    assert(nested_authorized_readiness.emitted_declarations.size() == 1);
    assert(nested_authorized_readiness.cleanup_authorizations.size() == 2);
    assert(nested_authorized_readiness.cleanup_authorizations[0].authorization.authorized);
    assert(nested_authorized_readiness.cleanup_authorizations[1].authorization.authorized);
    auto nested_readiness_relations =
        orison::lowering::format_owned_cleanup_readiness_relation_report(nested_authorized_readiness);
    assert(nested_readiness_relations.size() == 2);
    assert(
        nested_readiness_relations[0] ==
        "drop readiness relation __orison_task_cleanup.nested.23.0 authorized semantic blockers 0 "
        "emitted declarations 1 missing declarations 0"
    );
    assert(
        nested_readiness_relations[1] ==
        "drop readiness relation __orison_task_cleanup.__orison_task_thunk_nested_23_0.25.0 authorized "
        "semantic blockers 0 emitted declarations 1 missing declarations 0"
    );

    auto authorized_plan = record_plan->cleanup.owned_cleanup;
    assert(!orison::lowering::authorize_drop_cleanup_calls_for_declared_abi(authorized_plan, {}));
    assert(!orison::lowering::drop_calls_enabled(authorized_plan));
    auto missing_authorization = orison::lowering::plan_owned_cleanup_authorization(
        authorized_plan,
        {},
        {nested_payload_authorization}
    );
    assert(!missing_authorization.authorized);
    assert(missing_authorization.missing_declarations.size() == 1);
    assert(
        missing_authorization.missing_declarations.front().symbol_name ==
        "__orison_owned_cleanup.Payload.demo.concurrency"
    );
    auto missing_authorization_report = orison::lowering::format_owned_cleanup_authorization_report(
        authorized_plan,
        missing_authorization
    );
    assert(missing_authorization_report.size() == 2);
    assert(
        missing_authorization_report[0] ==
        "drop cleanup authorization __orison_thread_cleanup.record_worker.20.2 blocked "
        "semantic blockers 0 missing declarations 1"
    );
    assert(
        missing_authorization_report[1] ==
        "missing drop declaration __orison_owned_cleanup.Payload.demo.concurrency for Payload capture payload field 0 "
        "discovered at line 20"
    );
    auto semantic_blocked_authorization = orison::lowering::plan_owned_cleanup_authorization(
        authorized_plan,
        {
            orison::lowering::OwnedCleanupDeclaration {
                .symbol_name = "__orison_owned_cleanup.Payload.demo.concurrency",
                .source_type_name = "Payload",
                .discovery_line = 20,
                .emit_declaration = true,
            },
        },
        {
            orison::semantics::OwnedCleanupLoweringAuthorization {
                .site = orison::semantics::OwnedCleanupSite {
                    .source_type_name = "Payload",
                    .abi_symbol_name = "__orison_owned_cleanup.Payload.demo.concurrency",
                    .owner_name = "payload",
                    .site_line = 20,
                },
                .semantic_resolved = true,
                .semantic_owned_cleanup_lowering_enabled = false,
                .authorized = false,
            },
        }
    );
    assert(!semantic_blocked_authorization.authorized);
    assert(semantic_blocked_authorization.semantic_lowering_blockers.size() == 1);
    assert(semantic_blocked_authorization.semantic_unresolved_blockers.empty());
    assert(semantic_blocked_authorization.semantic_owned_cleanup_lowering_blockers.size() == 1);
    assert(semantic_blocked_authorization.missing_declarations.empty());
    auto semantic_blocked_authorization_report = orison::lowering::format_owned_cleanup_authorization_report(
        authorized_plan,
        semantic_blocked_authorization
    );
    assert(semantic_blocked_authorization_report.size() == 3);
    assert(
        semantic_blocked_authorization_report[0] ==
        "drop cleanup authorization __orison_thread_cleanup.record_worker.20.2 blocked "
        "semantic blockers 1 missing declarations 0"
    );
    assert(
        semantic_blocked_authorization_report[1] ==
        "semantic drop lowering blocked __orison_owned_cleanup.Payload.demo.concurrency for Payload capture payload field 0 "
        "discovered at line 20"
    );
    assert(
        semantic_blocked_authorization_report[2] ==
        "semantic owned cleanup lowering not accepted __orison_owned_cleanup.Payload.demo.concurrency for Payload capture payload field 0 "
        "discovered at line 20"
    );
    auto semantic_blocked_readiness_snapshot = orison::lowering::plan_owned_cleanup_readiness_snapshot(
        {
            orison::semantics::OwnedCleanupLoweringAuthorization {
                .site = orison::semantics::OwnedCleanupSite {
                    .source_type_name = "Payload",
                    .abi_symbol_name = "__orison_owned_cleanup.Payload.demo.concurrency",
                    .owner_name = "payload",
                    .site_line = 20,
                },
                .semantic_resolved = true,
                .semantic_owned_cleanup_lowering_enabled = false,
                .authorized = false,
            },
        },
        {
            orison::lowering::OwnedCleanupDeclaration {
                .symbol_name = "__orison_owned_cleanup.Payload.demo.concurrency",
                .source_type_name = "Payload",
                .discovery_line = 20,
                .emit_declaration = true,
            },
        },
        {authorized_plan}
    );
    auto semantic_blocked_relation_report =
        orison::lowering::format_owned_cleanup_readiness_relation_report(semantic_blocked_readiness_snapshot);
    assert(semantic_blocked_relation_report.size() == 2);
    assert(
        semantic_blocked_relation_report[0] ==
        "drop readiness relation __orison_thread_cleanup.record_worker.20.2 blocked "
        "semantic blockers 1 emitted declarations 1 missing declarations 0"
    );
    assert(
        semantic_blocked_relation_report[1] ==
        "drop readiness relation semantic blocker __orison_owned_cleanup.Payload.demo.concurrency for Payload capture "
        "payload field 0 "
        "discovered at line 20"
    );
    auto readiness_snapshot = orison::lowering::plan_owned_cleanup_readiness_snapshot(
        {
            orison::semantics::OwnedCleanupLoweringAuthorization {
                .site = orison::semantics::OwnedCleanupSite {
                    .source_type_name = "Payload",
                    .abi_symbol_name = "__orison_owned_cleanup.Payload.demo.concurrency",
                    .owner_name = "payload",
                    .site_line = 20,
                },
                .semantic_resolved = true,
                .semantic_owned_cleanup_lowering_enabled = true,
                .authorized = true,
            },
        },
        {
            orison::lowering::OwnedCleanupDeclaration {
                .symbol_name = "__orison_owned_cleanup.Payload.demo.concurrency",
                .source_type_name = "Payload",
                .discovery_line = 20,
                .emit_declaration = true,
            },
        },
        {authorized_plan}
    );
    assert(readiness_snapshot.semantic_authorizations.size() == 1);
    assert(readiness_snapshot.emitted_declarations.size() == 1);
    assert(readiness_snapshot.cleanup_authorizations.size() == 1);
    assert(readiness_snapshot.cleanup_authorizations.front().authorization.authorized);
    auto readiness_snapshot_report = orison::lowering::format_owned_cleanup_readiness_snapshot_report(readiness_snapshot);
    assert(readiness_snapshot_report.size() == 4);
    assert(
        readiness_snapshot_report[0] ==
        "drop readiness snapshot semantic authorizations 1 emitted declarations 1 cleanup authorizations 1"
    );
    assert(
        readiness_snapshot_report[1] ==
        "semantic readiness __orison_owned_cleanup.Payload.demo.concurrency for Payload authorized"
    );
    assert(
        readiness_snapshot_report[2] ==
        "emitted declaration readiness __orison_owned_cleanup.Payload.demo.concurrency for Payload"
    );
    assert(
        readiness_snapshot_report[3] ==
        "cleanup readiness __orison_thread_cleanup.record_worker.20.2 authorized"
    );
    auto readiness_summary = orison::lowering::summarize_owned_cleanup_readiness(readiness_snapshot);
    assert(readiness_summary.semantic_authorized == 1);
    assert(readiness_summary.semantic_blocked == 0);
    assert(readiness_summary.emitted_declarations == 1);
    assert(readiness_summary.cleanup_authorized == 1);
    assert(readiness_summary.cleanup_blocked == 0);
    assert(
        orison::lowering::format_owned_cleanup_readiness_summary(readiness_summary) ==
        "drop readiness summary semantic authorized 1 blocked 0 emitted declarations 1 cleanup authorized 1 blocked 0"
    );
    auto readiness_relation_report = orison::lowering::format_owned_cleanup_readiness_relation_report(readiness_snapshot);
    assert(readiness_relation_report.size() == 1);
    assert(
        readiness_relation_report.front() ==
        "drop readiness relation __orison_thread_cleanup.record_worker.20.2 authorized "
        "semantic blockers 0 emitted declarations 1 missing declarations 0"
    );
    assert(!orison::lowering::authorize_drop_cleanup_calls_for_declared_abi(
        authorized_plan,
        {
            orison::lowering::OwnedCleanupDeclaration {
                .symbol_name = "__orison_owned_cleanup.Payload.demo.concurrency",
                .source_type_name = "Payload",
                .discovery_line = 20,
            },
        }
    ));
    assert(!orison::lowering::drop_calls_enabled(authorized_plan));
    assert(orison::lowering::authorize_drop_cleanup_calls_for_declared_abi(
        authorized_plan,
        {
            orison::lowering::OwnedCleanupDeclaration {
                .symbol_name = "__orison_owned_cleanup.Payload.demo.concurrency",
                .source_type_name = "Payload",
                .discovery_line = 20,
                .emit_declaration = true,
            },
        }
    ));
    assert(orison::lowering::drop_calls_enabled(authorized_plan));
    auto successful_authorization = orison::lowering::plan_owned_cleanup_authorization(
        authorized_plan,
        {
            orison::lowering::OwnedCleanupDeclaration {
                .symbol_name = "__orison_owned_cleanup.Payload.demo.concurrency",
                .source_type_name = "Payload",
                .discovery_line = 20,
                .emit_declaration = true,
            },
        },
        {nested_payload_authorization}
    );
    assert(successful_authorization.authorized);
    assert(successful_authorization.missing_declarations.empty());
    auto successful_authorization_report = orison::lowering::format_owned_cleanup_authorization_report(
        authorized_plan,
        successful_authorization
    );
    assert(successful_authorization_report.size() == 1);
    assert(
        successful_authorization_report.front() ==
        "drop cleanup authorization __orison_thread_cleanup.record_worker.20.2 authorized"
    );
    auto authorized_drop_cleanup_report =
        orison::lowering::format_concurrency_drop_cleanup_plan(authorized_plan);
    assert(authorized_drop_cleanup_report.size() == 2);
    assert(
        authorized_drop_cleanup_report[0] ==
        "drop cleanup plan __orison_thread_cleanup.record_worker.20.2 actions 1 "
        "descriptor deallocation not-required drop calls enabled"
    );
    auto record_drop_cleanup_report =
        orison::lowering::format_concurrency_drop_cleanup_plan(record_plan->cleanup.owned_cleanup);
    assert(record_drop_cleanup_report.size() == 2);
    assert(
        record_drop_cleanup_report[0] ==
        "drop cleanup plan __orison_thread_cleanup.record_worker.20.2 actions 1 "
        "descriptor deallocation not-required drop calls disabled (metadata only)"
    );
    assert(
        record_drop_cleanup_report[1] ==
        "planned drop action __orison_owned_cleanup.Payload.demo.concurrency for capture payload: Payload field 0 "
        "discovered at line 20 (metadata only)"
    );

    auto not_concurrency = orison::syntax::ExpressionSyntax {
        .kind = orison::syntax::ExpressionKind::name,
        .text = "value",
    };
    assert(!orison::lowering::plan_concurrency_expression(
        not_concurrency,
        "on_thread",
        1,
        context,
        state,
        semantic_result
    ).has_value());
    using orison::lowering::plan_coroutine;
    auto const& functions = parse_result.module.functions;
    auto simple = plan_coroutine(functions[0], semantic_result, lowering);
    assert(simple && simple->suspensions.size() == 1);
    assert(simple->suspensions.front().live_values.empty());
    assert(!plan_coroutine(functions[1], semantic_result, lowering));
    assert(!plan_coroutine(functions[2], semantic_result, lowering));

    {
        auto output = std::ofstream(path);
        output << "package demo.resume\n"
                  "async function sequence(seed: Int64, offset: Int64) -> Int64\n"
                  "    let base = seed + seed\n"
                  "    let first = task\n"
                  "        seed\n"
                  "    let unused = task\n"
                  "        seed\n"
                  "    let left = await first\n"
                  "    let second = task\n"
                  "        offset\n"
                  "    let right = await second\n"
                  "    base + left + right\n"
                  "\n"
                  "async function immediate(value: Int64) -> Int64\n"
                  "    value\n"
                  "\n"
                  "async function composed(value: Int64) -> Int64\n"
                  "    let pending = task\n"
                  "        value\n"
                  "    value + await pending\n"
                  "\n"
                  "async function main() -> Int32\n"
                  "    let work = task\n"
                  "        unit\n"
                  "    await work\n"
                  "    0 as Int32\n"
                  "\n"
                  "record LocalPair\n"
                  "    public value: Int32\n"
                  "\n"
                  "async function locals() -> Int32\n"
                  "    let before = LocalPair(7 as Int32)\n"
                  "    let seed = before.value\n"
                  "    let live = LocalPair(10 as Int32)\n"
                  "    let pause = task\n"
                  "        unit\n"
                  "    await pause\n"
                  "    let items: Array<Int32, 2> = [seed, 2 as Int32]\n"
                  "    live.value + items[0]\n";
    }
    auto resume_source = orison::source::SourceFile::read(path);
    assert(resume_source);
    auto parsed = parser.parse(*resume_source);
    assert(!parsed.diagnostics.has_errors());
    auto checked = orison::semantics::ModuleSemanticAnalyzer {}.analyze(parsed.module);
    assert(!checked.has_errors());
    auto resume_context = orison::lowering::LoweringEmissionContext {
        .lowering = orison::lowering::build_lowering_context(parsed.module, diagnostics),
        .string_constants = orison::lowering::collect_string_constants(parsed.module),
        .options = {},
    };
    assert(!diagnostics.has_errors());
    auto sequence = plan_coroutine(parsed.module.functions[0], checked, resume_context.lowering);
    assert(sequence && sequence->suspensions.size() == 3);
    auto const& first = sequence->suspensions[0];
    assert(first.statement_index == 3 && first.line == 8);
    assert(first.awaited_task.name == "first" && first.awaited_task.source_type == "Int64");
    assert(first.live_values.size() == 2);
    assert(first.live_values[0].name == "offset");
    assert(first.live_values[1].name == "base");
    assert(first.other_pending_tasks.size() == 1 && first.other_pending_tasks[0].name == "unused");
    auto const& second = sequence->suspensions[1];
    assert(second.statement_index == 5 && second.line == 11);
    assert(second.awaited_task.name == "second");
    assert(second.live_values.size() == 2);
    assert(second.live_values[0].name == "base");
    assert(second.live_values[1].name == "left");
    assert(second.other_pending_tasks.size() == 1 && second.other_pending_tasks[0].name == "unused");
    auto const& cleanup = sequence->suspensions[2];
    assert(!first.scope_exit && !second.scope_exit && cleanup.scope_exit);
    assert(cleanup.awaited_task.name == "unused");
    assert(cleanup.live_values.empty() && cleanup.other_pending_tasks.empty());
    using orison::lowering::CoroutineFieldKind;
    using orison::lowering::layout_coroutine_frame;
    std::unordered_map<std::string, orison::lowering::ConcurrencyExpressionPlan> tasks;
    for (auto const& statement : parsed.module.functions[0].body_statements) {
        if (statement.expression.kind != orison::syntax::ExpressionKind::task) {
            continue;
        }
        auto producer = orison::lowering::plan_concurrency_expression(
            statement.expression, "sequence", tasks.size(), resume_context, {}, checked);
        assert(producer);
        tasks.emplace(statement.name, std::move(*producer));
    }
    auto frame = layout_coroutine_frame(*sequence, tasks, resume_context.lowering, orison::lowering::TargetLayout {});
    assert(frame && frame->fields.size() == 13);
    assert(frame->fields[0].kind == CoroutineFieldKind::resume_state);
    assert(frame->fields[1].kind == CoroutineFieldKind::task_handle);
    assert(frame->fields[2].kind == CoroutineFieldKind::task_result);
    assert(frame->fields[3].kind == CoroutineFieldKind::task_environment);
    assert(frame->fields[4].binding == "unused");
    assert(frame->fields[7].binding == "offset");
    assert(frame->fields[8].binding == "base");
    assert(frame->fields[9].binding == "second");
    assert(frame->fields[12].binding == "left");
    assert(frame->fields[12].kind == CoroutineFieldKind::live_value);
    assert(frame->storage.size_bytes == 104 && frame->storage.alignment_bytes == 8);
    assert(frame->storage.field_offsets[1] == 8);
    assert(frame->live_fields.size() == 3);
    assert((frame->live_fields[2] == std::vector<std::size_t> {0, 4, 5, 6}));
    assert((frame->live_fields[0] == std::vector<std::size_t> {0, 1, 2, 3, 4, 5, 6, 7, 8}));
    assert((frame->live_fields[1] == std::vector<std::size_t> {0, 9, 10, 11, 4, 5, 6, 8, 12}));
    auto narrow = layout_coroutine_frame(
        *sequence, tasks, resume_context.lowering, {.pointer_size_bytes = 4, .pointer_alignment_bytes = 4});
    assert(narrow && narrow->storage.field_offsets[1] == 4);
    assert(narrow->storage.size_bytes == 96);
    tasks.at("second").kind = orison::lowering::ConcurrencyPlanKind::thread;
    assert(!layout_coroutine_frame(*sequence, tasks, resume_context.lowering));
    tasks.erase("second");
    assert(!layout_coroutine_frame(*sequence, tasks, resume_context.lowering));
    auto immediate = plan_coroutine(parsed.module.functions[1], checked, resume_context.lowering);
    assert(immediate && immediate->suspensions.empty());
    auto empty = layout_coroutine_frame(*immediate, {}, resume_context.lowering);
    assert(empty && empty->fields.empty() && empty->storage.size_bytes == 0);
    assert(!plan_coroutine(parsed.module.functions[2], checked, resume_context.lowering));
    auto locals = plan_coroutine(parsed.module.functions[4], checked, resume_context.lowering);
    assert(locals && locals->suspensions.size() == 1);
    auto const& live_locals = locals->suspensions.front().live_values;
    assert(live_locals.size() == 2);
    assert(live_locals[0].name == "seed");
    assert(live_locals[1].name == "live" && live_locals[1].source_type == "LocalPair");
    auto const& entry = parsed.module.functions[3];
    auto unit_plan = orison::lowering::plan_async_main(entry, checked, resume_context.lowering);
    assert(unit_plan && unit_plan->suspensions.size() == 1);
    assert(!unit_plan->suspensions[0].scope_exit);
    auto work = orison::lowering::plan_concurrency_expression(
        entry.body_statements[0].expression, "main", 0, resume_context, {}, checked);
    assert(work && work->result_storage.size_bytes == 0);
    auto unit_frame = layout_coroutine_frame(*unit_plan, {{"work", *work}}, resume_context.lowering);
    assert(unit_frame && unit_frame->fields.size() == 2);
    assert(unit_frame->fields[0].kind == CoroutineFieldKind::resume_state);
    assert(unit_frame->fields[1].kind == CoroutineFieldKind::task_handle);
    work->result_storage.size_bytes = 1;
    assert(!layout_coroutine_frame(*unit_plan, {{"work", *work}}, resume_context.lowering));

    auto records = orison::lowering::LoweringContext {};
    records.records["Inner"] = {
        .name = "Inner", .llvm_type_name = "%record.Inner",
        .fields = {{"value", "UInt64", "i64", 0}},
    };
    records.records["Outer"] = {
        .name = "Outer", .llvm_type_name = "%record.Outer",
        .fields = {{"active", "Bool", "i1", 0}, {"inner", "Inner", "%record.Inner", 1}},
    };
    unit_plan->suspensions.front().awaited_task.source_type = "Outer";
    work->result_source_type_name = "Outer";
    work->result_type.type = "%record.Outer";
    work->result_storage = { "%record.Outer", 16 };
    auto record_frame = layout_coroutine_frame(*unit_plan, {{"work", *work}}, records);
    assert(record_frame && record_frame->fields.size() == 3);
    assert(record_frame->fields[2].llvm_type == "%record.Outer");
    assert(record_frame->storage.field_offsets[2] == 16 && record_frame->storage.size_bytes == 32);
    unit_plan->suspensions.front().awaited_task.source_type = "Array<Outer, 2>";
    work->result_source_type_name = "Array<Outer, 2>";
    work->result_type.type = "[2 x %record.Outer]";
    work->result_storage = {"[2 x %record.Outer]", 32};
    auto array_frame = layout_coroutine_frame(*unit_plan, {{"work", *work}}, records);
    assert(array_frame && array_frame->storage.size_bytes == 48);
    assert(array_frame->fields[2].llvm_type == "[2 x %record.Outer]");
    auto& inner = records.records.at("Inner").fields.front();
    inner = {"value", "Array<Array<UInt64, 1>, 1>", "[1 x [1 x i64]]", 0};
    assert(layout_coroutine_frame(*unit_plan, {{"work", *work}}, records));
    inner = {"value", "Array<Array<Pointer<Byte>, 2>, 2>", "[2 x [2 x ptr]]", 0};
    assert(!layout_coroutine_frame(*unit_plan, {{"work", *work}}, records));
    inner = {"value", "Array<View<Byte>, 2>", "[2 x { ptr, i64 }]", 0};
    assert(!layout_coroutine_frame(*unit_plan, {{"work", *work}}, records));
    inner = {"value", "Array<DynamicArray<Int32>, 2>", "[2 x { ptr, i64, i64 }]", 0};
    assert(!layout_coroutine_frame(*unit_plan, {{"work", *work}}, records));
    inner = {"value", "Pointer<Byte>", "ptr", 0};
    assert(!layout_coroutine_frame(*unit_plan, {{"work", *work}}, records));
    inner = {"value", "DynamicArray<Int32>", "{ ptr, i64, i64 }", 0};
    assert(!layout_coroutine_frame(*unit_plan, {{"work", *work}}, records));
    unit_plan->suspensions.front().awaited_task.source_type = "Outer";
    work->result_source_type_name = "Outer";
    work->result_type.type = "%record.Outer";
    work->result_storage = {"%record.Outer", 16};
    assert(!layout_coroutine_frame(*unit_plan, {{"work", *work}}, records));
    inner = {"value", "Pointer<Byte>", "ptr", 0};
    assert(!layout_coroutine_frame(*unit_plan, {{"work", *work}}, records));
    records.choices["Reading"] = {
        .name = "Reading", .source_type_name = "Reading",
        .llvm_type_name = "{ i32, [8 x i8] }", .abi_size_bytes = 12,
        .variants = {
            {"Error", "i32", 0, {{"code", "Int32", "i32", 0}}},
            {"Value", "i64", 1, {{"data", "UInt64", "i64", 0}}},
        },
    };
    unit_plan->suspensions.front().awaited_task.source_type = "Reading";
    work->result_source_type_name = "Reading";
    work->result_type.type = "{ i32, [8 x i8] }";
    work->result_storage = {"{ i32, [8 x i8] }", 12};
    auto choice_frame = layout_coroutine_frame(*unit_plan, {{"work", *work}}, records);
    assert(choice_frame && choice_frame->fields[2].llvm_type == "{ i32, [8 x i8] }");
    auto& payload = records.choices.at("Reading").variants.back().payloads.front();
    payload = {"data", "Pointer<Byte>", "ptr", 0};
    assert(!layout_coroutine_frame(*unit_plan, {{"work", *work}}, records));
    payload = {"data", "DynamicArray<Int32>", "{ ptr, i64, i64 }", 0};
    assert(!layout_coroutine_frame(*unit_plan, {{"work", *work}}, records));
    auto& variant = records.choices.at("Reading").variants.back();
    variant.lowered_payload_type = "[1 x %record.Inner]";
    payload = {"data", "Array<Inner, 1>", variant.lowered_payload_type, 0};
    assert(!layout_coroutine_frame(*unit_plan, {{"work", *work}}, records));
    inner = {"value", "DynamicArray<Int32>", "{ ptr, i64, i64 }", 0};
    assert(!layout_coroutine_frame(*unit_plan, {{"work", *work}}, records));
    inner = {"value", "UInt64", "i64", 0};
    assert(layout_coroutine_frame(*unit_plan, {{"work", *work}}, records));
    records.choices["Message"] = {
        .name = "Message", .source_type_name = "Message",
        .llvm_type_name = "{ i32, { i32, [8 x i8] } }", .abi_size_bytes = 16,
        .variants = {
            {"Absent", "", 0, {}},
            {"Received", "{ i32, [8 x i8] }", 1, {{"sample", "Reading", "{ i32, [8 x i8] }", 0}}},
        },
    };
    unit_plan->suspensions.front().awaited_task.source_type = "Message";
    work->result_source_type_name = "Message";
    work->result_type.type = "{ i32, { i32, [8 x i8] } }";
    work->result_storage = {"{ i32, { i32, [8 x i8] } }", 16};
    auto nested_choice_frame = layout_coroutine_frame(*unit_plan, {{"work", *work}}, records);
    assert(nested_choice_frame && nested_choice_frame->storage.size_bytes == 32);
    auto& reading = records.choices.at("Reading");
    reading.unsupported_abi_reason = "unsupported payload";
    assert(!layout_coroutine_frame(*unit_plan, {{"work", *work}}, records));
    reading.unsupported_abi_reason.clear();
    inner = {"value", "Pointer<Byte>", "ptr", 0};
    assert(!layout_coroutine_frame(*unit_plan, {{"work", *work}}, records));
    inner = {"value", "View<Byte>", "{ ptr, i64 }", 0};
    assert(!layout_coroutine_frame(*unit_plan, {{"work", *work}}, records));
    inner = {"value", "DynamicArray<Int32>", "{ ptr, i64, i64 }", 0};
    assert(!layout_coroutine_frame(*unit_plan, {{"work", *work}}, records));
    checked.concurrency_expressions.clear();
    assert(!plan_coroutine(parsed.module.functions[0], checked, resume_context.lowering));
    {
        auto output = std::ofstream(path);
        output << "package demo.conditional\n"
                  "async function main() -> Int32\n"
                  "    let enabled: Bool = false\n"
                  "    let earlier = task\n"
                  "        unit\n"
                  "    let pending = task\n"
                  "        true\n"
                  "    let result = enabled and (await pending)\n"
                  "    0 as Int32\n";
    }
    auto logical_source = orison::source::SourceFile::read(path);
    assert(logical_source);
    auto logical = parser.parse(*logical_source);
    assert(!logical.diagnostics.has_errors());
    auto analysis = orison::semantics::ModuleSemanticAnalyzer {}.analyze(logical.module);
    assert(!analysis.has_errors());
    auto conditional = orison::lowering::plan_async_main(
        logical.module.functions.front(), analysis, orison::lowering::build_lowering_context(logical.module, diagnostics));
    assert(conditional && conditional->suspensions.size() == 3);
    auto const& points = conditional->suspensions;
    assert(points[0].conditional && !points[0].scope_exit && points[0].awaited_task.name == "pending");
    assert(points[0].other_pending_tasks.size() == 1 && points[0].other_pending_tasks.front().name == "earlier");
    assert(points[1].scope_exit && !points[1].conditional && points[1].awaited_task.name == "earlier");
    assert(points[2].scope_exit && points[2].conditional && points[2].awaited_task.name == "pending");
    std::filesystem::remove_all(smoke_temp_root);
    return 0;
}
