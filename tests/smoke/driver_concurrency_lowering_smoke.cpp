#include "orison/driver/compiler_app.hpp"

#include <array>
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <unistd.h>

namespace {

void write_fixture(
    std::filesystem::path const& path,
    std::string_view package_name,
    std::initializer_list<std::string_view> lines
) {
    std::ofstream output(path);
    output << "package " << package_name << "\n";
    for (auto line : lines) {
        output << line << "\n";
    }
}

auto run_emit_llvm(orison::driver::CompilerApp const& app, std::filesystem::path const& path)
    -> orison::driver::CompileResult {
    auto path_text = path.string();
    std::array<char const*, 3> argv {
        "orisonc",
        "--emit-llvm",
        path_text.c_str()
    };
    return app.run(std::span<char const* const>(argv.data(), argv.size()));
}

auto run_program(orison::driver::CompilerApp const& app, std::filesystem::path const& path)
    -> orison::driver::CompileResult {
    auto path_text = path.string();
    std::array<char const*, 3> argv {
        "orisonc",
        "run",
        path_text.c_str()
    };
    return app.run(std::span<char const* const>(argv.data(), argv.size()));
}

void assert_success_with_stdout_contains(
    orison::driver::CompileResult const& result,
    std::initializer_list<std::string_view> expected_fragments
) {
    assert(result.exit_code == 0);
    assert(result.stderr_text.empty());
    for (auto expected_fragment : expected_fragments) {
        assert(result.stdout_text.find(expected_fragment) != std::string::npos);
    }
}

}  // namespace

auto main(int argc, char** argv) -> int {
    assert(argc == 25);
    auto for_body_thread_fixture = std::filesystem::path(argv[1]);
    auto defer_body_thread_fixture = std::filesystem::path(argv[2]);
    auto while_repeat_body_thread_fixture = std::filesystem::path(argv[3]);
    auto unsafe_body_thread_fixture = std::filesystem::path(argv[4]);
    auto if_switch_body_thread_fixture = std::filesystem::path(argv[5]);
    auto guard_body_thread_fixture = std::filesystem::path(argv[6]);
    auto guard_body_task_cleanup_fixture = std::filesystem::path(argv[7]);
    auto unit_results_fixture = std::filesystem::path(argv[8]);
    auto abandoned_unit_results_fixture = std::filesystem::path(argv[9]);
    auto unit_capture_local_cleanup_fixture = std::filesystem::path(argv[10]);
    auto unit_guard_cleanup_fixture = std::filesystem::path(argv[11]);
    auto nested_unit_cleanup_fixture = std::filesystem::path(argv[12]);
    auto nested_unit_guard_cleanup_fixture = std::filesystem::path(argv[13]);
    auto nested_unit_branch_cleanup_fixture = std::filesystem::path(argv[14]);
    auto nested_unit_branch_handle_merge_fixture = std::filesystem::path(argv[15]);
    auto nested_unit_short_circuit_handle_merge_fixture = std::filesystem::path(argv[16]);
    auto nested_short_circuit_handle_merge_fixture = std::filesystem::path(argv[17]);
    auto ternary_short_circuit_handle_merge_fixture = std::filesystem::path(argv[18]);
    auto branch_short_circuit_condition_handle_merge_fixture = std::filesystem::path(argv[19]);
    auto guard_short_circuit_condition_handle_merge_fixture = std::filesystem::path(argv[20]);
    auto loop_short_circuit_condition_handle_merge_fixture = std::filesystem::path(argv[21]);
    auto loop_control_short_circuit_condition_handle_merge_fixture = std::filesystem::path(argv[22]);
    auto nested_loop_control_handle_merge_fixture = std::filesystem::path(argv[23]);
    auto loop_carried_handle_state_fixture = std::filesystem::path(argv[24]);
    auto original_temp_root = std::filesystem::temp_directory_path();
    auto smoke_temp_root = original_temp_root /
        ("orison_driver_concurrency_lowering_smoke_" + std::to_string(static_cast<long long>(::getpid())));
    std::filesystem::remove_all(smoke_temp_root);
    std::filesystem::create_directories(smoke_temp_root);
    auto smoke_temp_root_text = smoke_temp_root.string();
    assert(::setenv("TMPDIR", smoke_temp_root_text.c_str(), 1) == 0);

    auto app = orison::driver::CompilerApp {};

    auto resume_fixture = unit_results_fixture.parent_path() / "concurrency_scalar_resume_run.or";
    auto resume_ir = run_emit_llvm(app, resume_fixture);
    assert_success_with_stdout_contains(resume_ir, {
        "call i32 @__orison_task_register_continuation(",
        "switch i32 %coro.status.1, label %coro.failed",
        "coro.ready.1:",
        "call void @__orison_async_main_wait(ptr %coro.done)",
        "define internal void @__orison_task_thunk.main.",
        "%coro.live.4.1 = load i32",
        "call void @__orison_concurrency_handle_destroy(ptr %coro.handle.1)",
        "call void @__orison_async_main_complete(ptr %coro.done)",
    });
    assert(resume_ir.stdout_text.find("call void @__orison_task_await") == std::string::npos);
    auto resume_run = run_program(app, resume_fixture);
    assert(resume_run.exit_code == 0 && resume_run.stderr_text.empty());

    for (auto const* final_statement : {"    await answer", "    return await answer"}) {
        auto final_only = smoke_temp_root / "final_only.or";
        write_fixture(final_only, "tests.final_only", {
            "async function main() -> Int32",
            "    let answer = task",
            "        23 as Int32",
            final_statement,
        });
        auto final_only_ir = run_emit_llvm(app, final_only);
        assert_success_with_stdout_contains(final_only_ir, {
            "%coro.status.1 = call i32 @__orison_task_register_continuation",
            "call void @__orison_concurrency_handle_destroy(ptr %coro.handle.1)",
            "call void @__orison_async_main_complete(ptr %coro.done)",
        });
        assert(final_only_ir.stdout_text.find("call void @__orison_task_await") == std::string::npos);
        auto final_only_run = run_program(app, final_only);
        assert(final_only_run.exit_code == 23 && final_only_run.stderr_text.empty());
    }

    for (auto [expression, expected] : {std::pair{"(await pending) + 1", 22}, std::pair{"2 * (await pending)", 42}}) {
        auto composed = smoke_temp_root / "composed.or";
        write_fixture(composed, "tests.composed", {
            "async function main() -> Int32",
            "    let pending = task",
            "        21 as Int32",
            std::string("    ") + expression,
        });
        auto composed_ir = run_emit_llvm(app, composed);
        assert_success_with_stdout_contains(composed_ir, {
            "%coro.status.1 = call i32 @__orison_task_register_continuation",
            "call void @__orison_concurrency_handle_destroy(ptr %coro.handle.1)",
        });
        assert(composed_ir.stdout_text.find("call void @__orison_task_await") == std::string::npos);
        auto composed_run = run_program(app, composed);
        assert(composed_run.exit_code == expected && composed_run.stderr_text.empty());
    }

    for (auto [expression, expected] : {std::pair{"(await first) + (await second)", 13},
                                        std::pair{"(await first) * (await second)", 42}}) {
        auto two_awaits = smoke_temp_root / "two_awaits.or";
        write_fixture(two_awaits, "tests.two_awaits", {
            "async function main() -> Int32",
            "    let first = task",
            "        6 as Int32",
            "    let second = task",
            "        7 as Int32",
            std::string("    ") + expression,
        });
        auto two_ir = run_emit_llvm(app, two_awaits);
        assert_success_with_stdout_contains(two_ir, {
            "%coro.status.1 = call i32 @__orison_task_register_continuation",
            "%coro.status.2 = call i32 @__orison_task_register_continuation",
        });
        auto const& text = two_ir.stdout_text;
        auto left_release = text.find("call void @__orison_concurrency_handle_destroy(ptr %coro.handle.1)");
        auto right_wait = text.find("%coro.status.2 =");
        auto right_release = text.find("call void @__orison_concurrency_handle_destroy(ptr %coro.handle.2)");
        assert(text.find("coro.ready.1:") < left_release && left_release < right_wait);
        assert(right_wait < right_release && right_release < text.find("call void @__orison_async_main_complete"));
        assert(text.find("call void @__orison_concurrency_handle_destroy(ptr null)") == std::string::npos);
        assert(text.find("call void @__orison_task_await") == std::string::npos);
        auto two_run = run_program(app, two_awaits);
        assert(two_run.exit_code == expected && two_run.stderr_text.empty());
    }

    auto arithmetic_let = unit_results_fixture.parent_path() / "concurrency_arithmetic_let_resume_run.or";
    auto let_ir = run_emit_llvm(app, arithmetic_let);
    assert_success_with_stdout_contains(let_ir, {
        "%coro.status.4 = call i32 @__orison_task_register_continuation",
        "store i32 %subtotal, ptr %coro.slot.",
        "sub i32 %coro.live.",
        "store i32 %total, ptr %coro.slot.",
        "store i32 %coro.live.",
    });
    auto const& let_text = let_ir.stdout_text;
    auto product = let_text.find(" = mul i32 ");
    assert(let_text.find("coro.ready.2:") < product && product < let_text.find("%coro.status.3 ="));
    assert(let_text.find(" = mul i32 ", product + 1) == std::string::npos);
    assert(let_text.find("call void @__orison_task_await") == std::string::npos);
    auto let_run = run_program(app, arithmetic_let);
    assert(let_run.exit_code == 42 && let_run.stderr_text.empty());

    auto numeric_let = unit_results_fixture.parent_path() / "concurrency_numeric_let_resume_run.or";
    auto numeric_ir = run_emit_llvm(app, numeric_let);
    assert_success_with_stdout_contains(numeric_ir, {
        "fadd float ",
        "fmul float ",
        "fadd double ",
        "%coro.status.7 = call i32 @__orison_task_register_continuation",
        "sext i8 %coro.live.",
        "zext i8 %coro.live.",
    });
    assert(numeric_ir.stdout_text.find("call void @__orison_task_await") == std::string::npos);
    auto numeric_run = run_program(app, numeric_let);
    assert(numeric_run.exit_code == 42 && numeric_run.stderr_text.empty());

    auto comparison_let = unit_results_fixture.parent_path() / "concurrency_comparison_let_resume_run.or";
    auto comparison_ir = run_emit_llvm(app, comparison_let);
    assert_success_with_stdout_contains(comparison_ir, {
        "icmp slt i8 ",
        "icmp ugt i8 ",
        "fcmp oeq float ",
        "fcmp ole double ",
        "fcmp une double ",
        "icmp uge i16 7, ",
        "store i1 %negative, ptr %coro.slot.",
        "store i1 %equal, ptr %coro.slot.",
        "store i1 %coro.live.",
        "%coro.status.9 = call i32 @__orison_task_register_continuation",
    });
    assert(comparison_ir.stdout_text.find("call void @__orison_task_await") == std::string::npos);
    auto comparison_run = run_program(app, comparison_let);
    assert(comparison_run.exit_code == 42 && comparison_run.stderr_text.empty());

    auto boolean_let = unit_results_fixture.parent_path() / "concurrency_boolean_let_resume_run.or";
    auto boolean_ir = run_emit_llvm(app, boolean_let);
    assert_success_with_stdout_contains(boolean_ir, {
        "xor i1 ",
        "icmp eq i1 ",
        "icmp ne i1 ",
        "store i1 %inverted, ptr %coro.slot.",
        "store i1 %nested, ptr %coro.slot.",
        "%coro.status.7 = call i32 @__orison_task_register_continuation",
    });
    assert(boolean_ir.stdout_text.find("call void @__orison_task_await") == std::string::npos);
    auto boolean_run = run_program(app, boolean_let);
    assert(boolean_run.exit_code == 42 && boolean_run.stderr_text.empty());

    auto logical_let = unit_results_fixture.parent_path() / "concurrency_short_circuit_let_resume_run.or";
    auto logical_ir = run_emit_llvm(app, logical_let);
    assert_success_with_stdout_contains(logical_ir, {
        "label %coro.register.3, label %coro.skip.3",
        "label %coro.skip.5, label %coro.register.5",
        "%coro.bool.3 = phi i1 [ false, %coro.skip.3 ]",
        "%coro.bool.5 = phi i1 [ true, %coro.skip.5 ]",
        "store i1 %coro.bool.3, ptr %coro.slot.",
        "store ptr null, ptr %coro.slot.",
        "%coro.consumed.8 = icmp eq ptr %coro.pending.8, null",
        "br i1 %coro.consumed.8, label %coro.merge.8, label %coro.register.8",
        "call void @__orison_concurrency_handle_destroy(ptr %coro.handle.8)",
        "call void @__orison_concurrency_handle_destroy(ptr %coro.handle.10)",
    });
    assert(logical_ir.stdout_text.find("call void @__orison_task_await") == std::string::npos);
    auto logical_run = run_program(app, logical_let);
    assert(logical_run.exit_code == 42 && logical_run.stderr_text.empty());

    auto trailing_let = smoke_temp_root / "trailing_let.or";
    write_fixture(trailing_let, "tests.trailing_let", {
        "async function main() -> Int32",
        "    let pending = task",
        "        20 as Int32",
        "    let subtotal = (await pending) + 1",
        "    let total = subtotal * 2",
        "    total",
    });
    auto trailing_ir = run_emit_llvm(app, trailing_let);
    assert_success_with_stdout_contains(trailing_ir, {
        "%coro.status.1 = call i32 @__orison_task_register_continuation",
        "mul i32 %subtotal, 2",
    });
    auto trailing_run = run_program(app, trailing_let);
    assert(trailing_run.exit_code == 42 && trailing_run.stderr_text.empty());

    auto nested_arithmetic = unit_results_fixture.parent_path() / "concurrency_nested_arithmetic_resume_run.or";
    auto nested_ir = run_emit_llvm(app, nested_arithmetic);
    assert_success_with_stdout_contains(nested_ir, {
        "store ptr %coro.task.4, ptr %coro.slot.1",
        "store ptr %coro.task.3, ptr %coro.slot.7",
        "store ptr %coro.task.1, ptr %coro.slot.3",
        "%coro.pending.1 = load ptr, ptr %coro.slot.1",
        "%coro.pending.2 = load ptr, ptr %coro.slot.7",
        "%coro.pending.3 = load ptr, ptr %coro.slot.3",
        "%coro.status.4 = call i32 @__orison_task_register_continuation",
    });
    auto const& arithmetic_ir = nested_ir.stdout_text;
    for (auto index : {1, 2, 3}) {
        auto release = arithmetic_ir.find("call void @__orison_concurrency_handle_destroy(ptr %coro.handle." +
                                          std::to_string(index) + ")");
        assert(release < arithmetic_ir.find("%coro.pending." + std::to_string(index + 1) + " ="));
    }
    auto difference = arithmetic_ir.find(" = sub i32 ", arithmetic_ir.find("coro.ready.3:"));
    auto exit_store = arithmetic_ir.find(", ptr %coro.exit.slot\n", difference);
    assert(difference < exit_store && exit_store < arithmetic_ir.find("%coro.pending.4 ="));
    assert(arithmetic_ir.find("call void @__orison_task_await") == std::string::npos);
    auto nested_run = run_program(app, nested_arithmetic);
    assert(nested_run.exit_code == 42 && nested_run.stderr_text.empty());

    auto four_awaits = smoke_temp_root / "four_awaits.or";
    write_fixture(four_awaits, "tests.four_awaits", {
        "async function main() -> Int32",
        "    let a = task",
        "        10 as Int32",
        "    let b = task",
        "        4 as Int32",
        "    let c = task",
        "        5 as Int32",
        "    let d = task",
        "        2 as Int32",
        "    ((await a) - (await b)) * ((await c) + (await d))",
    });
    auto four_ir = run_emit_llvm(app, four_awaits);
    assert_success_with_stdout_contains(four_ir, {
        "%coro.status.4 = call i32 @__orison_task_register_continuation",
        "call void @__orison_concurrency_handle_destroy(ptr %coro.handle.4)",
    });
    assert(four_ir.stdout_text.find("call void @__orison_task_await") == std::string::npos);
    auto four_run = run_program(app, four_awaits);
    assert(four_run.exit_code == 42 && four_run.stderr_text.empty());

    for (auto const* filename : {"concurrency_final_await_resume_run.or", "concurrency_return_await_resume_run.or",
                                 "concurrency_composed_final_resume_run.or", "concurrency_two_await_resume_run.or"}) {
        auto final_fixture = unit_results_fixture.parent_path() / filename;
        auto final_ir = run_emit_llvm(app, final_fixture);
        assert_success_with_stdout_contains(final_ir, {
            "%coro.status.2 = call i32 @__orison_task_register_continuation",
            "%coro.status.3 = call i32 @__orison_task_register_continuation",
            "call void @__orison_async_main_complete(ptr %coro.done)",
        });
        auto const& final_text = final_ir.stdout_text;
        auto answer_release = final_text.find("call void @__orison_concurrency_handle_destroy(ptr %coro.handle.2)");
        auto answer_save = final_text.find(", ptr %coro.exit.slot\n", final_text.find("coro.ready.2:"));
        auto unused_wait = final_text.find("%coro.status.3 =");
        auto unused_release = final_text.find("call void @__orison_concurrency_handle_destroy(ptr %coro.handle.3)");
        assert(answer_release < answer_save && answer_save < unused_wait);
        assert(unused_wait < unused_release && unused_release < final_text.find("call void @__orison_async_main_complete"));
        assert(final_text.find(", ptr %coro.exit.slot\n", answer_save + 1) == std::string::npos);
        assert(final_text.find("call void @__orison_task_await") == std::string::npos);
        auto final_run = run_program(app, final_fixture);
        assert(final_run.exit_code == 42 && final_run.stderr_text.empty());
    }

    auto sequential_fixture = unit_results_fixture.parent_path() / "concurrency_sequential_resume_run.or";
    auto sequential = run_emit_llvm(app, sequential_fixture);
    assert_success_with_stdout_contains(sequential, {
        "switch i32 %coro.state, label %coro.failed",
        "i32 3, label %coro.ready.3",
        "coro.suspended:\n  ret void",
        "%coro.pending.1 = load ptr, ptr %coro.slot.1",
        "%coro.pending.2 = load ptr, ptr %coro.slot.4",
        "store i32 2, ptr %coro.frame",
        "store i32 3, ptr %coro.frame",
        "call void @__orison_async_main_complete(ptr %coro.done)",
    });
    auto const& sequence_ir = sequential.stdout_text;
    assert(sequence_ir.find("call void @__orison_task_await") == std::string::npos);
    for (auto index : {1, 2, 3}) {
        auto number = std::to_string(index);
        auto registration = sequence_ir.find("%coro.status." + number + " = call i32 @__orison_task_register_continuation");
        auto ready = sequence_ir.find("coro.ready." + number + ":");
        auto release = sequence_ir.find("call void @__orison_concurrency_handle_destroy(ptr %coro.handle." + number + ")");
        assert(registration < ready && ready < release && release != std::string::npos);
    }
    auto sequential_run = run_program(app, sequential_fixture);
    assert(sequential_run.exit_code == 0 && sequential_run.stderr_text.empty());

    auto cleanup_fixture = unit_results_fixture.parent_path() / "concurrency_scope_exit_resume_run.or";
    auto cleanup_ir = run_emit_llvm(app, cleanup_fixture);
    assert_success_with_stdout_contains(cleanup_ir, {
        "%coro.pending.2 = load ptr, ptr %coro.slot.4",
        "call void @__orison_concurrency_handle_destroy(ptr %coro.handle.2)",
        "call void @__orison_concurrency_handle_destroy(ptr %coro.handle.3)",
        "call void @__orison_async_main_complete(ptr %coro.done)",
    });
    auto const& cleanup_text = cleanup_ir.stdout_text;
    auto saved = cleanup_text.find(", ptr %coro.exit.slot\n", cleanup_text.find("coro.ready.1:"));
    auto first_cleanup = cleanup_text.find("%coro.pending.2 =");
    auto last_release = cleanup_text.find("call void @__orison_concurrency_handle_destroy(ptr %coro.handle.3)");
    assert(saved < first_cleanup && first_cleanup < last_release);
    assert(last_release < cleanup_text.find("call void @__orison_async_main_complete"));
    assert(cleanup_text.find("call void @__orison_task_await") == std::string::npos);
    auto cleanup_run = run_program(app, cleanup_fixture);
    assert(cleanup_run.exit_code == 37 && cleanup_run.stderr_text.empty());

    auto implicit_fixture = unit_results_fixture.parent_path() / "concurrency_implicit_resume_run.or";
    auto implicit_ir = run_emit_llvm(app, implicit_fixture);
    assert_success_with_stdout_contains(implicit_ir, {
        "call i32 @__orison_task_register_continuation(",
        "call void @__orison_concurrency_handle_destroy(ptr %coro.handle.1)",
    });
    assert(implicit_ir.stdout_text.find("call void @__orison_task_await") == std::string::npos);
    auto implicit_run = run_program(app, implicit_fixture);
    assert(implicit_run.exit_code == 17 && implicit_run.stderr_text.empty());

    auto choice_resume_fixture = unit_results_fixture.parent_path() / "concurrency_choice_resume_run.or";
    auto choice_resume_ir = run_emit_llvm(app, choice_resume_fixture);
    assert_success_with_stdout_contains(choice_resume_ir, {
        "load { i32, i32 }, ptr %coro.slot.",
        "store i32 %coro.live.",
        "store { i32, i32 } %coro.live.",
        "call i32 @offset(i32 ",
        "call i32 @unpack({ i32, i32 } ",
        "%coro.status.5 = call i32 @__orison_task_register_continuation",
        "call void @__orison_concurrency_handle_destroy(ptr %coro.handle.5)",
    });
    assert(choice_resume_ir.stdout_text.find("call void @__orison_task_await") == std::string::npos);
    auto choice_resume_run = run_program(app, choice_resume_fixture);
    assert(choice_resume_run.exit_code == 0 && choice_resume_run.stderr_text.empty());

    auto aggregate_choice_fixture = unit_results_fixture.parent_path() / "concurrency_aggregate_choice_resume_run.or";
    auto aggregate_choice_ir = run_emit_llvm(app, aggregate_choice_fixture);
    assert_success_with_stdout_contains(aggregate_choice_ir, {
        "load { i32, [8 x i8] }, ptr %coro.slot.",
        "store { i32, [8 x i8] } %coro.live.",
        "call i32 @read_sample({ i32, [8 x i8] } ",
        "%coro.status.5 = call i32 @__orison_task_register_continuation",
        "call void @__orison_concurrency_handle_destroy(ptr %coro.handle.5)",
    });
    assert(aggregate_choice_ir.stdout_text.find("call void @__orison_task_await") == std::string::npos);
    auto aggregate_choice_run = run_program(app, aggregate_choice_fixture);
    assert(aggregate_choice_run.exit_code == 0 && aggregate_choice_run.stderr_text.empty());

    auto nested_choice_fixture = unit_results_fixture.parent_path() / "concurrency_nested_choice_resume_run.or";
    auto nested_choice_ir = run_emit_llvm(app, nested_choice_fixture);
    assert_success_with_stdout_contains(nested_choice_ir, {
        "load { i32, { i32, [8 x i8] } }, ptr %coro.slot.",
        "store { i32, { i32, [8 x i8] } } %coro.live.",
        "call i32 @read_message({ i32, { i32, [8 x i8] } } ",
        "call i32 @read_sample({ i32, [8 x i8] } ",
        "%coro.status.5 = call i32 @__orison_task_register_continuation",
        "call void @__orison_concurrency_handle_destroy(ptr %coro.handle.5)",
    });
    assert(nested_choice_ir.stdout_text.find("call void @__orison_task_await") == std::string::npos);
    auto nested_choice_run = run_program(app, nested_choice_fixture);
    assert(nested_choice_run.exit_code == 0 && nested_choice_run.stderr_text.empty());

    auto local_fixture = unit_results_fixture.parent_path() / "concurrency_local_aggregate_resume_run.or";
    auto local_ir = run_emit_llvm(app, local_fixture);
    assert_success_with_stdout_contains(local_ir, {
        "insertvalue %record.Pair undef, i32 %coro.live.",
        "store { i32, i32 } %coro.live.",
        "%coro.status.3 = call i32 @__orison_task_register_continuation",
        "extractvalue %record.Pair %coro.live.",
        "extractvalue [2 x i32] %coro.live.",
    });
    assert(local_ir.stdout_text.find("call void @__orison_task_await") == std::string::npos);
    auto local_run = run_program(app, local_fixture);
    assert(local_run.exit_code == 0 && local_run.stderr_text.empty());

    auto array_resume_fixture = unit_results_fixture.parent_path() / "concurrency_array_resume_run.or";
    auto array_resume_ir = run_emit_llvm(app, array_resume_fixture);
    assert_success_with_stdout_contains(array_resume_ir, {
        "load [2 x i32], ptr %coro.slot.",
        "store [2 x i32] %coro.live.",
        "load [2 x %record.Pair], ptr %coro.slot.",
        "store [2 x %record.Pair]",
        "call void @__orison_dynamic_array_bounds_failed()",
        "%coro.status.4 = call i32 @__orison_task_register_continuation",
        "call void @__orison_concurrency_handle_destroy(ptr %coro.handle.4)",
    });
    assert(array_resume_ir.stdout_text.find("call void @__orison_task_await") == std::string::npos);
    auto array_resume_run = run_program(app, array_resume_fixture);
    assert(array_resume_run.exit_code == 0 && array_resume_run.stderr_text.empty());

    auto nested_array_fixture = unit_results_fixture.parent_path() / "concurrency_nested_array_resume_run.or";
    auto nested_array_ir = run_emit_llvm(app, nested_array_fixture);
    assert_success_with_stdout_contains(nested_array_ir, {
        "%coro.status.3 = call i32 @__orison_task_register_continuation",
        "extractvalue [2 x [2 x i32]] %coro.live.",
        "extractvalue %record.Row %coro.live.",
        "icmp ult i64 %coro.live.",
        "declare void @__orison_dynamic_array_bounds_failed()",
        "call void @__orison_dynamic_array_bounds_failed()",
    });
    assert(nested_array_ir.stdout_text.find("call void @__orison_task_await") == std::string::npos);
    auto nested_array_run = run_program(app, nested_array_fixture);
    assert(nested_array_run.exit_code == 0 && nested_array_run.stderr_text.empty());

    auto resumed_bounds = smoke_temp_root / "resumed_bounds.or";
    write_fixture(resumed_bounds, "tests.resumed_bounds", {
        "implements Shareable for Array<Int32, 2>",
        "    function placeholder(this: shared This) -> Unit",
        "        return",
        "",
        "async function main() -> Int32",
        "    let numbers = task",
        "        [20 as Int32, 22 as Int32]",
        "    let values = await numbers",
        "    let position = task",
        "        2 as UIntSize",
        "    let index = await position",
        "    values[index]",
    });
    auto resumed_bounds_ir = run_emit_llvm(app, resumed_bounds);
    assert_success_with_stdout_contains(resumed_bounds_ir, {
        "%coro.status.2 = call i32 @__orison_task_register_continuation",
        "call void @__orison_dynamic_array_bounds_failed()",
    });
    auto resumed_bounds_run = run_program(app, resumed_bounds);
    assert(resumed_bounds_run.exit_code == 134);

    auto unmarked_array = smoke_temp_root / "unmarked_array.or";
    write_fixture(unmarked_array, "tests.unmarked_array", {
        "record Item",
        "    public value: Int32",
        "",
        "async function main() -> Int32",
        "    let pending = task",
        "        [Item(1 as Int32), Item(2 as Int32)]",
        "    0 as Int32",
    });
    auto unmarked_ir = run_emit_llvm(app, unmarked_array);
    assert(unmarked_ir.exit_code != 0);
    assert(unmarked_ir.stderr_text.find(
        "task result type 'Array<Item, 2>' requires future Transferable/Shareable analysis"
    ) != std::string::npos);

    auto record_resume_fixture = unit_results_fixture.parent_path() / "concurrency_record_resume_run.or";
    auto record_resume_ir = run_emit_llvm(app, record_resume_fixture);
    assert_success_with_stdout_contains(record_resume_ir, {
        "ptr null, ptr %coro.slot.2, i64 8, ptr null",
        "%coro.live.4.2 = load %record.Pair, ptr %coro.slot.4",
        "store %record.Pair %coro.live.4.2, ptr %tmp",
        "extractvalue %record.Pair %coro.live.4.3, 0",
        "%coro.status.4 = call i32 @__orison_task_register_continuation",
        "call void @__orison_concurrency_handle_destroy(ptr %coro.handle.4)",
    });
    assert(record_resume_ir.stdout_text.find("load %record.Pair, ptr %coro.slot.9") == std::string::npos);
    assert(record_resume_ir.stdout_text.find("call void @__orison_task_await") == std::string::npos);
    auto record_resume_run = run_program(app, record_resume_fixture);
    assert(record_resume_run.exit_code == 0 && record_resume_run.stderr_text.empty());

    auto unit_resume_fixture = unit_results_fixture.parent_path() / "concurrency_unit_resume_run.or";
    auto unit_resume_ir = run_emit_llvm(app, unit_resume_fixture);
    assert_success_with_stdout_contains(unit_resume_ir, {
        "ptr %coro.slot.2, ptr null, i64 0, ptr @__orison_task_cleanup.",
        "ptr null, ptr null, i64 0, ptr null",
        "call void @__orison_dynamic_array_deallocate(",
        "%coro.status.4 = call i32 @__orison_task_register_continuation",
        "call void @__orison_concurrency_handle_destroy(ptr %coro.handle.4)",
    });
    for (auto forbidden : {"alloca void", "load void", "store void", "call void @__orison_task_await"}) {
        assert(unit_resume_ir.stdout_text.find(forbidden) == std::string::npos);
    }
    auto unit_resume_run = run_program(app, unit_resume_fixture);
    assert(unit_resume_run.exit_code == 37 && unit_resume_run.stderr_text.empty());

    auto implicit_unit = smoke_temp_root / "implicit_unit.or";
    write_fixture(implicit_unit, "tests.implicit_unit", {
        "async function main() -> Int32",
        "    let pending = task",
        "        unit",
        "    19 as Int32",
    });
    auto implicit_unit_ir = run_emit_llvm(app, implicit_unit);
    assert_success_with_stdout_contains(implicit_unit_ir, {
        "ptr null, ptr null, i64 0, ptr null",
        "call i32 @__orison_task_register_continuation",
        "call void @__orison_concurrency_handle_destroy(ptr %coro.handle.1)",
    });
    auto implicit_unit_run = run_program(app, implicit_unit);
    assert(implicit_unit_run.exit_code == 19 && implicit_unit_run.stderr_text.empty());

    auto mixed_scalar_fixture = unit_results_fixture.parent_path() / "concurrency_mixed_scalar_resume_run.or";
    auto mixed_scalar_ir = run_emit_llvm(app, mixed_scalar_fixture);
    assert_success_with_stdout_contains(mixed_scalar_ir, {
        "sext i8 ", "zext i8 ", "load float, ptr %coro.slot.", "load i1, ptr %coro.slot.",
        "%coro.status.6 = call i32 @__orison_task_register_continuation",
    });
    assert(mixed_scalar_ir.stdout_text.find("load double, ptr %coro.slot.") == std::string::npos);
    auto mixed_scalar_run = run_program(app, mixed_scalar_fixture);
    assert(mixed_scalar_run.exit_code == 0 && mixed_scalar_run.stderr_text.empty());

    struct ScalarCase {
        std::string_view source_type;
        std::string_view llvm_type;
    };
    constexpr ScalarCase scalar_cases[] {
        {"Bool", "i1"}, {"Byte", "i8"}, {"Address", "i64"},
        {"IntSize", "i64"}, {"UIntSize", "i64"},
        {"Int8", "i8"}, {"UInt8", "i8"}, {"Int16", "i16"}, {"UInt16", "i16"},
        {"Int32", "i32"}, {"UInt32", "i32"}, {"Int64", "i64"}, {"UInt64", "i64"},
        {"Int128", "i128"}, {"UInt128", "i128"}, {"Float32", "float"}, {"Float64", "double"},
    };
    for (auto [source_type, llvm_type] : scalar_cases) {
        auto fixture = smoke_temp_root / ("resume_" + std::string(source_type) + ".or");
        auto expression = source_type == "Bool" ? std::string("true") :
                          source_type == "Address" ? std::string("location") :
                          (source_type.starts_with("Float") ? "1.5 as " : "1 as ") + std::string(source_type);
        write_fixture(fixture, "tests.scalar_resume", {
            "const location: Address = 0x4000_1000",
            "async function main() -> Int32",
            "    let pending = task",
            "        " + expression,
            "    let value = await pending",
            "    let unused = task",
            "        value",
            "    0 as Int32",
        });
        auto ir = run_emit_llvm(app, fixture);
        assert_success_with_stdout_contains(ir, {
            "load " + std::string(llvm_type) + ", ptr %coro.slot.2",
            "%coro.status.2 = call i32 @__orison_task_register_continuation",
            "call void @__orison_concurrency_handle_destroy(ptr %coro.handle.2)",
        });
        assert(ir.stdout_text.find("call void @__orison_task_await") == std::string::npos);
        assert(ir.stdout_text.find("load " + std::string(llvm_type) + ", ptr %coro.slot.4") == std::string::npos);
        auto run = run_program(app, fixture);
        assert(run.exit_code == 0 && run.stderr_text.empty());
    }

    for (auto [source_type, llvm_type] : scalar_cases) {
        if (source_type == "Bool" || source_type == "Address") {
            continue;
        }
        auto type = std::string(source_type);
        auto fixture = smoke_temp_root / ("arithmetic_" + type + ".or");
        bool const floating = source_type.starts_with("Float");
        write_fixture(fixture, "tests.arithmetic_resume", {
            "async function main() -> Int32",
            "    let pending = task",
            (floating ? "        1.5 as " : "        3 as ") + type,
            floating ? "    let result = (await pending) * 2.0" : "    let result = (await pending) * 2",
            "    let unused = task",
            "        result",
            "    0 as Int32",
        });
        auto ir = run_emit_llvm(app, fixture);
        assert_success_with_stdout_contains(ir, {
            (floating ? "fmul " : "mul ") + std::string(llvm_type) + " ",
            "%coro.status.2 = call i32 @__orison_task_register_continuation",
        });
        assert(ir.stdout_text.find("call void @__orison_task_await") == std::string::npos);
    }

    auto no_capture = smoke_temp_root / "scalar_resume_no_capture.or";
    write_fixture(no_capture, "tests.resume_no_capture", {
        "async function main() -> Int32",
        "    let pending = task",
        "        42 as Int32",
        "    let value = await pending",
        "    return value - 42 as Int32",
    });
    auto no_capture_ir = run_emit_llvm(app, no_capture);
    assert_success_with_stdout_contains(no_capture_ir, {
        "call i32 @__orison_task_register_continuation(",
        "ptr null, ptr %coro.slot.2, i64 4, ptr null",
    });
    auto no_capture_run = run_program(app, no_capture);
    assert(no_capture_run.exit_code == 0 && no_capture_run.stderr_text.empty());

    auto unit_results_ir = run_emit_llvm(app, unit_results_fixture);
    assert_success_with_stdout_contains(
        unit_results_ir,
        {
            "define void @join_unit()",
            "define void @await_unit()",
            "define private void @__orison_thread_thunk.join_unit.",
            "define private void @__orison_task_thunk.await_unit.",
            "call ptr @__orison_thread_spawn(ptr ",
            "ptr null, i64 0, ptr null)",
            "call void @__orison_thread_join(ptr %worker)",
            "call void @__orison_task_await(ptr %pending)",
            "call void @__orison_concurrency_handle_destroy(ptr %worker)",
            "call void @__orison_concurrency_handle_destroy(ptr %pending)",
        }
    );
    assert(unit_results_ir.stdout_text.find("alloca void") == std::string::npos);
    assert(unit_results_ir.stdout_text.find("load void") == std::string::npos);
    assert(unit_results_ir.stdout_text.find("store void") == std::string::npos);
    auto unit_results_run = run_program(app, unit_results_fixture);
    assert(unit_results_run.exit_code == 0);
    assert(unit_results_run.stdout_text.empty());
    assert(unit_results_run.stderr_text.empty());

    auto abandoned_unit_results_ir = run_emit_llvm(app, abandoned_unit_results_fixture);
    assert_success_with_stdout_contains(
        abandoned_unit_results_ir,
        {
            "call ptr @__orison_task_spawn(ptr ",
            "call ptr @__orison_thread_spawn(ptr ",
            "ptr null, i64 0, ptr null)",
            "call void @__orison_concurrency_handle_destroy(ptr %worker)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  ret i32 0",
        }
    );
    assert(abandoned_unit_results_ir.stdout_text.find("call void @__orison_thread_join") ==
           std::string::npos);
    assert(abandoned_unit_results_ir.stdout_text.find("call void @__orison_task_await") ==
           std::string::npos);
    assert(abandoned_unit_results_ir.stdout_text.find("alloca void") == std::string::npos);
    assert(abandoned_unit_results_ir.stdout_text.find("load void") == std::string::npos);
    assert(abandoned_unit_results_ir.stdout_text.find("store void") == std::string::npos);
    auto abandoned_unit_results_run = run_program(app, abandoned_unit_results_fixture);
    assert(abandoned_unit_results_run.exit_code == 0);
    assert(abandoned_unit_results_run.stdout_text.empty());
    assert(abandoned_unit_results_run.stderr_text.empty());

    auto unit_capture_local_cleanup_ir = run_emit_llvm(app, unit_capture_local_cleanup_fixture);
    assert_success_with_stdout_contains(
        unit_capture_local_cleanup_ir,
        {
            "ptr null, i64 0, ptr @__orison_thread_cleanup.join_captured_unit.4.0)",
            "ptr null, i64 0, ptr @__orison_task_cleanup.await_captured_unit.12.0)",
            "define private void @__orison_thread_cleanup.join_captured_unit.4.0(ptr %environment)",
            "define private void @__orison_task_cleanup.await_captured_unit.12.0(ptr %environment)",
            "call void @__orison_thread_join(ptr %worker)",
            "call void @__orison_task_await(ptr %pending)",
        }
    );
    auto const& unit_capture_ir = unit_capture_local_cleanup_ir.stdout_text;
    auto unit_thread_thunk = unit_capture_ir.find(
        "define private void @__orison_thread_thunk.join_captured_unit.4.0"
    );
    auto unit_thread_thunk_end = unit_capture_ir.find("\n}\n", unit_thread_thunk);
    auto unit_thread_capture_load = unit_capture_ir.find("load i32, ptr %tmp0", unit_thread_thunk);
    auto unit_thread_local_cleanup = unit_capture_ir.find(
        "call void @__orison_dynamic_array_deallocate(",
        unit_thread_capture_load
    );
    auto unit_task_thunk = unit_capture_ir.find(
        "define private void @__orison_task_thunk.await_captured_unit.12.0"
    );
    auto unit_task_thunk_end = unit_capture_ir.find("\n}\n", unit_task_thunk);
    auto unit_task_capture_load = unit_capture_ir.find("load i32, ptr %tmp0", unit_task_thunk);
    auto unit_task_local_cleanup = unit_capture_ir.find(
        "call void @__orison_dynamic_array_deallocate(",
        unit_task_capture_load
    );
    assert(unit_thread_thunk != std::string::npos);
    assert(unit_thread_thunk_end != std::string::npos);
    assert(unit_thread_capture_load != std::string::npos);
    assert(unit_thread_local_cleanup != std::string::npos);
    assert(unit_thread_capture_load < unit_thread_local_cleanup);
    assert(unit_thread_local_cleanup < unit_thread_thunk_end);
    assert(unit_task_thunk != std::string::npos);
    assert(unit_task_thunk_end != std::string::npos);
    assert(unit_task_capture_load != std::string::npos);
    assert(unit_task_local_cleanup != std::string::npos);
    assert(unit_task_capture_load < unit_task_local_cleanup);
    assert(unit_task_local_cleanup < unit_task_thunk_end);
    assert(unit_capture_ir.find("alloca void") == std::string::npos);
    assert(unit_capture_ir.find("load void") == std::string::npos);
    assert(unit_capture_ir.find("store void") == std::string::npos);
    auto unit_capture_local_cleanup_run = run_program(app, unit_capture_local_cleanup_fixture);
    assert(unit_capture_local_cleanup_run.exit_code == 0);
    assert(unit_capture_local_cleanup_run.stdout_text.empty());
    assert(unit_capture_local_cleanup_run.stderr_text.empty());

    auto unit_guard_cleanup_ir = run_emit_llvm(app, unit_guard_cleanup_fixture);
    assert_success_with_stdout_contains(
        unit_guard_cleanup_ir,
        {
            "ptr null, i64 0, ptr @__orison_thread_cleanup.join_guard_unit.4.0)",
            "ptr null, i64 0, ptr @__orison_task_cleanup.await_guard_unit.16.0)",
            "call void @join_guard_unit(i1 0, i32 11)",
            "call void @join_guard_unit(i1 1, i32 13)",
            "call void @await_guard_unit(i1 0, i32 17)",
            "call void @await_guard_unit(i1 1, i32 19)",
        }
    );
    auto const& unit_guard_ir = unit_guard_cleanup_ir.stdout_text;
    auto unit_guard_thread_thunk = unit_guard_ir.find(
        "define private void @__orison_thread_thunk.join_guard_unit.4.0"
    );
    auto unit_guard_thread_end = unit_guard_ir.find("\n}\n", unit_guard_thread_thunk);
    auto unit_guard_thread_failure = unit_guard_ir.find("guard.failure.1:", unit_guard_thread_thunk);
    auto unit_guard_thread_failure_cleanup = unit_guard_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%scratch.dynamic_array_cleanup5.cleanup.data",
        unit_guard_thread_failure
    );
    auto unit_guard_thread_failure_return = unit_guard_ir.find(
        "  ret void",
        unit_guard_thread_failure_cleanup
    );
    auto unit_guard_thread_merge = unit_guard_ir.find(
        "guard.merge.1:",
        unit_guard_thread_failure_return
    );
    auto unit_guard_thread_merge_cleanup = unit_guard_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%scratch.dynamic_array_cleanup8.cleanup.data",
        unit_guard_thread_merge
    );
    auto unit_guard_thread_merge_return = unit_guard_ir.find(
        "  ret void",
        unit_guard_thread_merge_cleanup
    );
    assert(unit_guard_thread_thunk != std::string::npos);
    assert(unit_guard_thread_end != std::string::npos);
    assert(unit_guard_thread_failure != std::string::npos);
    assert(unit_guard_thread_failure_cleanup != std::string::npos);
    assert(unit_guard_thread_failure_return != std::string::npos);
    assert(unit_guard_thread_merge != std::string::npos);
    assert(unit_guard_thread_merge_cleanup != std::string::npos);
    assert(unit_guard_thread_merge_return != std::string::npos);
    assert(unit_guard_thread_failure < unit_guard_thread_failure_cleanup);
    assert(unit_guard_thread_failure_cleanup < unit_guard_thread_failure_return);
    assert(unit_guard_thread_failure_return < unit_guard_thread_merge);
    assert(unit_guard_thread_merge < unit_guard_thread_merge_cleanup);
    assert(unit_guard_thread_merge_cleanup < unit_guard_thread_merge_return);
    assert(unit_guard_thread_merge_return < unit_guard_thread_end);

    auto unit_guard_task_thunk = unit_guard_ir.find(
        "define private void @__orison_task_thunk.await_guard_unit.16.0"
    );
    auto unit_guard_task_end = unit_guard_ir.find("\n}\n", unit_guard_task_thunk);
    auto unit_guard_task_failure = unit_guard_ir.find("guard.failure.1:", unit_guard_task_thunk);
    auto unit_guard_task_failure_cleanup = unit_guard_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%scratch.dynamic_array_cleanup5.cleanup.data",
        unit_guard_task_failure
    );
    auto unit_guard_task_failure_return = unit_guard_ir.find(
        "  ret void",
        unit_guard_task_failure_cleanup
    );
    auto unit_guard_task_merge = unit_guard_ir.find(
        "guard.merge.1:",
        unit_guard_task_failure_return
    );
    auto unit_guard_task_merge_cleanup = unit_guard_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%scratch.dynamic_array_cleanup8.cleanup.data",
        unit_guard_task_merge
    );
    auto unit_guard_task_merge_return = unit_guard_ir.find(
        "  ret void",
        unit_guard_task_merge_cleanup
    );
    assert(unit_guard_task_thunk != std::string::npos);
    assert(unit_guard_task_end != std::string::npos);
    assert(unit_guard_task_failure != std::string::npos);
    assert(unit_guard_task_failure_cleanup != std::string::npos);
    assert(unit_guard_task_failure_return != std::string::npos);
    assert(unit_guard_task_merge != std::string::npos);
    assert(unit_guard_task_merge_cleanup != std::string::npos);
    assert(unit_guard_task_merge_return != std::string::npos);
    assert(unit_guard_task_failure < unit_guard_task_failure_cleanup);
    assert(unit_guard_task_failure_cleanup < unit_guard_task_failure_return);
    assert(unit_guard_task_failure_return < unit_guard_task_merge);
    assert(unit_guard_task_merge < unit_guard_task_merge_cleanup);
    assert(unit_guard_task_merge_cleanup < unit_guard_task_merge_return);
    assert(unit_guard_task_merge_return < unit_guard_task_end);
    assert(unit_guard_ir.find(", ptr %result_storage\n") == std::string::npos);
    assert(unit_guard_ir.find("alloca void") == std::string::npos);
    assert(unit_guard_ir.find("load void") == std::string::npos);
    assert(unit_guard_ir.find("store void") == std::string::npos);
    auto unit_guard_cleanup_run = run_program(app, unit_guard_cleanup_fixture);
    assert(unit_guard_cleanup_run.exit_code == 0);
    assert(unit_guard_cleanup_run.stdout_text.empty());
    assert(unit_guard_cleanup_run.stderr_text.empty());

    auto nested_unit_cleanup_ir = run_emit_llvm(app, nested_unit_cleanup_fixture);
    assert_success_with_stdout_contains(
        nested_unit_cleanup_ir,
        {
            "define private void @__orison_task_thunk.task_with_abandoned_thread.4.0",
            "define private void @__orison_thread_thunk."
            "__orison_task_thunk_task_with_abandoned_thread_4_0.5.0",
            "define private void @__orison_thread_thunk.thread_with_abandoned_task.13.0",
            "define private void @__orison_task_thunk."
            "__orison_thread_thunk_thread_with_abandoned_task_13_0.14.0",
            "ptr %worker.thread.env, ptr null, i64 0, ptr null)",
            "ptr %pending.task.env, ptr null, i64 0, ptr null)",
            "call void @__orison_task_await(ptr %outer)",
            "call void @__orison_thread_join(ptr %outer)",
        }
    );
    auto const& nested_unit_ir = nested_unit_cleanup_ir.stdout_text;
    auto outer_task_thunk = nested_unit_ir.find(
        "define private void @__orison_task_thunk.task_with_abandoned_thread.4.0"
    );
    auto outer_task_thunk_end = nested_unit_ir.find("\n}\n", outer_task_thunk);
    auto inner_thread_destroy = nested_unit_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %worker)",
        outer_task_thunk
    );
    auto inner_thread_join = nested_unit_ir.find(
        "call void @__orison_thread_join(ptr %worker)",
        outer_task_thunk
    );
    assert(outer_task_thunk != std::string::npos);
    assert(outer_task_thunk_end != std::string::npos);
    assert(inner_thread_destroy != std::string::npos);
    assert(inner_thread_destroy < outer_task_thunk_end);
    assert(inner_thread_join == std::string::npos || inner_thread_join > outer_task_thunk_end);

    auto outer_thread_thunk = nested_unit_ir.find(
        "define private void @__orison_thread_thunk.thread_with_abandoned_task.13.0"
    );
    auto outer_thread_thunk_end = nested_unit_ir.find("\n}\n", outer_thread_thunk);
    auto inner_task_destroy = nested_unit_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %pending)",
        outer_thread_thunk
    );
    auto inner_task_await = nested_unit_ir.find(
        "call void @__orison_task_await(ptr %pending)",
        outer_thread_thunk
    );
    assert(outer_thread_thunk != std::string::npos);
    assert(outer_thread_thunk_end != std::string::npos);
    assert(inner_task_destroy != std::string::npos);
    assert(inner_task_destroy < outer_thread_thunk_end);
    assert(inner_task_await == std::string::npos || inner_task_await > outer_thread_thunk_end);
    assert(nested_unit_ir.find(", ptr %result_storage\n") == std::string::npos);
    assert(nested_unit_ir.find("alloca void") == std::string::npos);
    assert(nested_unit_ir.find("load void") == std::string::npos);
    assert(nested_unit_ir.find("store void") == std::string::npos);
    auto nested_unit_cleanup_run = run_program(app, nested_unit_cleanup_fixture);
    assert(nested_unit_cleanup_run.exit_code == 0);
    assert(nested_unit_cleanup_run.stdout_text.empty());
    assert(nested_unit_cleanup_run.stderr_text.empty());

    auto nested_unit_guard_cleanup_ir = run_emit_llvm(app, nested_unit_guard_cleanup_fixture);
    assert_success_with_stdout_contains(
        nested_unit_guard_cleanup_ir,
        {
            "ptr %worker.thread.env, ptr null, i64 0, ptr null)",
            "ptr %pending.task.env, ptr null, i64 0, ptr null)",
            "call void @task_with_guard(i1 0)",
            "call void @task_with_guard(i1 1)",
            "call void @thread_with_guard(i1 0)",
            "call void @thread_with_guard(i1 1)",
        }
    );
    auto const& nested_unit_guard_ir = nested_unit_guard_cleanup_ir.stdout_text;
    auto guarded_task_thunk = nested_unit_guard_ir.find(
        "define private void @__orison_task_thunk.task_with_guard.4.0"
    );
    auto guarded_task_failure = nested_unit_guard_ir.find(
        "guard.failure.1:",
        guarded_task_thunk
    );
    auto guarded_task_failure_destroy = nested_unit_guard_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %worker)",
        guarded_task_failure
    );
    auto guarded_task_failure_return = nested_unit_guard_ir.find(
        "  ret void",
        guarded_task_failure_destroy
    );
    auto guarded_task_merge = nested_unit_guard_ir.find(
        "guard.merge.1:",
        guarded_task_failure_return
    );
    auto guarded_task_merge_destroy = nested_unit_guard_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %worker)",
        guarded_task_merge
    );
    auto guarded_task_merge_return = nested_unit_guard_ir.find(
        "  ret void",
        guarded_task_merge_destroy
    );
    auto guarded_task_thunk_end = nested_unit_guard_ir.find("\n}\n", guarded_task_thunk);
    assert(guarded_task_thunk != std::string::npos);
    assert(guarded_task_failure != std::string::npos);
    assert(guarded_task_failure_destroy != std::string::npos);
    assert(guarded_task_failure_return != std::string::npos);
    assert(guarded_task_merge != std::string::npos);
    assert(guarded_task_merge_destroy != std::string::npos);
    assert(guarded_task_merge_return != std::string::npos);
    assert(guarded_task_thunk_end != std::string::npos);
    assert(guarded_task_failure < guarded_task_failure_destroy);
    assert(guarded_task_failure_destroy < guarded_task_failure_return);
    assert(guarded_task_failure_return < guarded_task_merge);
    assert(guarded_task_merge < guarded_task_merge_destroy);
    assert(guarded_task_merge_destroy < guarded_task_merge_return);
    assert(guarded_task_merge_return < guarded_task_thunk_end);

    auto guarded_thread_thunk = nested_unit_guard_ir.find(
        "define private void @__orison_thread_thunk.thread_with_guard.16.0"
    );
    auto guarded_thread_failure = nested_unit_guard_ir.find(
        "guard.failure.1:",
        guarded_thread_thunk
    );
    auto guarded_thread_failure_destroy = nested_unit_guard_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %pending)",
        guarded_thread_failure
    );
    auto guarded_thread_failure_return = nested_unit_guard_ir.find(
        "  ret void",
        guarded_thread_failure_destroy
    );
    auto guarded_thread_merge = nested_unit_guard_ir.find(
        "guard.merge.1:",
        guarded_thread_failure_return
    );
    auto guarded_thread_merge_destroy = nested_unit_guard_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %pending)",
        guarded_thread_merge
    );
    auto guarded_thread_merge_return = nested_unit_guard_ir.find(
        "  ret void",
        guarded_thread_merge_destroy
    );
    auto guarded_thread_thunk_end = nested_unit_guard_ir.find("\n}\n", guarded_thread_thunk);
    assert(guarded_thread_thunk != std::string::npos);
    assert(guarded_thread_failure != std::string::npos);
    assert(guarded_thread_failure_destroy != std::string::npos);
    assert(guarded_thread_failure_return != std::string::npos);
    assert(guarded_thread_merge != std::string::npos);
    assert(guarded_thread_merge_destroy != std::string::npos);
    assert(guarded_thread_merge_return != std::string::npos);
    assert(guarded_thread_thunk_end != std::string::npos);
    assert(guarded_thread_failure < guarded_thread_failure_destroy);
    assert(guarded_thread_failure_destroy < guarded_thread_failure_return);
    assert(guarded_thread_failure_return < guarded_thread_merge);
    assert(guarded_thread_merge < guarded_thread_merge_destroy);
    assert(guarded_thread_merge_destroy < guarded_thread_merge_return);
    assert(guarded_thread_merge_return < guarded_thread_thunk_end);
    assert(nested_unit_guard_ir.find("call void @__orison_thread_join(ptr %worker)") ==
           std::string::npos);
    assert(nested_unit_guard_ir.find("call void @__orison_task_await(ptr %pending)") ==
           std::string::npos);
    assert(nested_unit_guard_ir.find(", ptr %result_storage\n") == std::string::npos);
    assert(nested_unit_guard_ir.find("alloca void") == std::string::npos);
    assert(nested_unit_guard_ir.find("load void") == std::string::npos);
    assert(nested_unit_guard_ir.find("store void") == std::string::npos);
    auto nested_unit_guard_cleanup_run = run_program(app, nested_unit_guard_cleanup_fixture);
    assert(nested_unit_guard_cleanup_run.exit_code == 0);
    assert(nested_unit_guard_cleanup_run.stdout_text.empty());
    assert(nested_unit_guard_cleanup_run.stderr_text.empty());

    auto nested_unit_branch_cleanup_ir = run_emit_llvm(app, nested_unit_branch_cleanup_fixture);
    assert_success_with_stdout_contains(
        nested_unit_branch_cleanup_ir,
        {
            "define private void @__orison_task_thunk.task_with_if.7.0",
            "define private void @__orison_thread_thunk.thread_with_if.19.0",
            "define private void @__orison_task_thunk.task_with_switch.31.0",
            "define private void @__orison_thread_thunk.thread_with_switch.45.0",
            "if.then.1:\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %worker)\n"
            "  ret void\n"
            "if.merge.1:\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %worker)\n"
            "  ret void",
            "if.then.1:\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  ret void\n"
            "if.merge.1:\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  ret void",
            "switch.case.1.0:\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %worker)\n"
            "  ret void\n"
            "switch.default.1:\n"
            "  call void @continue_unit()\n"
            "  br label %switch.merge.1\n"
            "switch.merge.1:\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %worker)\n"
            "  ret void",
            "switch.case.1.0:\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  ret void\n"
            "switch.default.1:\n"
            "  call void @continue_unit()\n"
            "  br label %switch.merge.1\n"
            "switch.merge.1:\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  ret void",
        }
    );
    auto const& nested_unit_branch_ir = nested_unit_branch_cleanup_ir.stdout_text;
    assert(nested_unit_branch_ir.find("call void @__orison_thread_join(ptr %worker)") ==
           std::string::npos);
    assert(nested_unit_branch_ir.find("call void @__orison_task_await(ptr %pending)") ==
           std::string::npos);
    assert(nested_unit_branch_ir.find(", ptr %result_storage\n") == std::string::npos);
    assert(nested_unit_branch_ir.find("alloca void") == std::string::npos);
    assert(nested_unit_branch_ir.find("load void") == std::string::npos);
    assert(nested_unit_branch_ir.find("store void") == std::string::npos);
    auto nested_unit_branch_cleanup_run = run_program(app, nested_unit_branch_cleanup_fixture);
    assert(nested_unit_branch_cleanup_run.exit_code == 0);
    assert(nested_unit_branch_cleanup_run.stdout_text.empty());
    assert(nested_unit_branch_cleanup_run.stderr_text.empty());

    auto nested_unit_branch_handle_merge_ir = run_emit_llvm(
        app,
        nested_unit_branch_handle_merge_fixture
    );
    assert_success_with_stdout_contains(
        nested_unit_branch_handle_merge_ir,
        {
            " = phi ptr [null, %if.then.1], [%worker, %worker.thread.spawn_ok.0]",
            " = phi ptr [null, %if.then.1], [%pending, %pending.task.spawn_ok.0]",
            " = phi ptr [null, %switch.case.1.0], [%worker, %switch.default.1]",
            " = phi ptr [null, %switch.case.1.0], [%pending, %switch.default.1]",
            "call void @__orison_thread_join(ptr %worker)",
            "call void @__orison_task_await(ptr %pending)",
        }
    );
    auto const& branch_handle_merge_ir = nested_unit_branch_handle_merge_ir.stdout_text;
    auto if_worker_phi = branch_handle_merge_ir.find(
        " = phi ptr [null, %if.then.1], [%worker, %worker.thread.spawn_ok.0]"
    );
    auto if_worker_cleanup = branch_handle_merge_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %tmp",
        if_worker_phi
    );
    auto if_pending_phi = branch_handle_merge_ir.find(
        " = phi ptr [null, %if.then.1], [%pending, %pending.task.spawn_ok.0]"
    );
    auto if_pending_cleanup = branch_handle_merge_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %tmp",
        if_pending_phi
    );
    auto switch_worker_phi = branch_handle_merge_ir.find(
        " = phi ptr [null, %switch.case.1.0], [%worker, %switch.default.1]"
    );
    auto switch_worker_cleanup = branch_handle_merge_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %tmp",
        switch_worker_phi
    );
    auto switch_pending_phi = branch_handle_merge_ir.find(
        " = phi ptr [null, %switch.case.1.0], [%pending, %switch.default.1]"
    );
    auto switch_pending_cleanup = branch_handle_merge_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %tmp",
        switch_pending_phi
    );
    assert(if_worker_phi != std::string::npos);
    assert(if_worker_cleanup != std::string::npos);
    assert(if_worker_phi < if_worker_cleanup);
    assert(if_pending_phi != std::string::npos);
    assert(if_pending_cleanup != std::string::npos);
    assert(if_pending_phi < if_pending_cleanup);
    assert(switch_worker_phi != std::string::npos);
    assert(switch_worker_cleanup != std::string::npos);
    assert(switch_worker_phi < switch_worker_cleanup);
    assert(switch_pending_phi != std::string::npos);
    assert(switch_pending_cleanup != std::string::npos);
    assert(switch_pending_phi < switch_pending_cleanup);
    auto branch_handle_merge_run = run_program(app, nested_unit_branch_handle_merge_fixture);
    assert(branch_handle_merge_run.exit_code == 0);
    assert(branch_handle_merge_run.stdout_text.empty());
    assert(branch_handle_merge_run.stderr_text.empty());

    auto short_circuit_handle_merge_ir = run_emit_llvm(
        app,
        nested_unit_short_circuit_handle_merge_fixture
    );
    assert_success_with_stdout_contains(
        short_circuit_handle_merge_ir,
        {
            " = phi ptr [%worker, %worker.thread.spawn_ok.0], [null, %logical.and.rhs.1]",
            " = phi ptr [%pending, %pending.task.spawn_ok.0], [null, %logical.and.rhs.1]",
            " = phi ptr [%worker, %worker.thread.spawn_ok.0], [null, %logical.or.rhs.1]",
            " = phi ptr [%pending, %pending.task.spawn_ok.0], [null, %logical.or.rhs.1]",
            "call void @__orison_thread_join(ptr %worker)",
            "call void @__orison_task_await(ptr %pending)",
        }
    );
    auto const& short_circuit_ir = short_circuit_handle_merge_ir.stdout_text;
    auto and_worker_phi = short_circuit_ir.find(
        " = phi ptr [%worker, %worker.thread.spawn_ok.0], [null, %logical.and.rhs.1]"
    );
    auto and_worker_cleanup = short_circuit_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %tmp",
        and_worker_phi
    );
    auto and_pending_phi = short_circuit_ir.find(
        " = phi ptr [%pending, %pending.task.spawn_ok.0], [null, %logical.and.rhs.1]"
    );
    auto and_pending_cleanup = short_circuit_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %tmp",
        and_pending_phi
    );
    auto or_worker_phi = short_circuit_ir.find(
        " = phi ptr [%worker, %worker.thread.spawn_ok.0], [null, %logical.or.rhs.1]"
    );
    auto or_worker_cleanup = short_circuit_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %tmp",
        or_worker_phi
    );
    auto or_pending_phi = short_circuit_ir.find(
        " = phi ptr [%pending, %pending.task.spawn_ok.0], [null, %logical.or.rhs.1]"
    );
    auto or_pending_cleanup = short_circuit_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %tmp",
        or_pending_phi
    );
    assert(and_worker_phi != std::string::npos);
    assert(and_worker_cleanup != std::string::npos);
    assert(and_worker_phi < and_worker_cleanup);
    assert(and_pending_phi != std::string::npos);
    assert(and_pending_cleanup != std::string::npos);
    assert(and_pending_phi < and_pending_cleanup);
    assert(or_worker_phi != std::string::npos);
    assert(or_worker_cleanup != std::string::npos);
    assert(or_worker_phi < or_worker_cleanup);
    assert(or_pending_phi != std::string::npos);
    assert(or_pending_cleanup != std::string::npos);
    assert(or_pending_phi < or_pending_cleanup);
    auto short_circuit_handle_merge_run = run_program(
        app,
        nested_unit_short_circuit_handle_merge_fixture
    );
    assert(short_circuit_handle_merge_run.exit_code == 0);
    assert(short_circuit_handle_merge_run.stdout_text.empty());
    assert(short_circuit_handle_merge_run.stderr_text.empty());

    auto nested_short_circuit_handle_merge_ir = run_emit_llvm(
        app,
        nested_short_circuit_handle_merge_fixture
    );
    assert_success_with_stdout_contains(
        nested_short_circuit_handle_merge_ir,
        {
            "%tmp4 = phi ptr [%worker, %pending.task.spawn_ok.1], [null, %logical.and.rhs.2]",
            "%tmp7 = phi ptr [%pending, %logical.and.rhs.3], [null, %logical.and.rhs.4]",
            "%tmp9 = phi ptr [%pending, %logical.and.merge.2], [%tmp7, %logical.and.merge.4]",
            "call void @__orison_concurrency_handle_destroy(ptr %tmp4)",
            "call void @__orison_concurrency_handle_destroy(ptr %tmp9)",
            "%tmp5 = phi ptr [%worker, %pending.task.spawn_ok.1], [null, %logical.or.rhs.2]",
            "%tmp9 = phi ptr [%pending, %logical.or.rhs.3], [null, %logical.or.rhs.4]",
            "%tmp11 = phi ptr [%pending, %logical.or.merge.2], [%tmp9, %logical.or.merge.4]",
            "call void @__orison_concurrency_handle_destroy(ptr %tmp5)",
            "call void @__orison_concurrency_handle_destroy(ptr %tmp11)",
        }
    );
    auto const& nested_short_circuit_ir = nested_short_circuit_handle_merge_ir.stdout_text;
    auto nested_and_inner_pending_phi = nested_short_circuit_ir.find(
        "%tmp7 = phi ptr [%pending, %logical.and.rhs.3], [null, %logical.and.rhs.4]"
    );
    auto nested_and_outer_pending_phi = nested_short_circuit_ir.find(
        "%tmp9 = phi ptr [%pending, %logical.and.merge.2], [%tmp7, %logical.and.merge.4]"
    );
    auto nested_and_cleanup = nested_short_circuit_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %tmp9)"
    );
    auto nested_or_inner_pending_phi = nested_short_circuit_ir.find(
        "%tmp9 = phi ptr [%pending, %logical.or.rhs.3], [null, %logical.or.rhs.4]"
    );
    auto nested_or_outer_pending_phi = nested_short_circuit_ir.find(
        "%tmp11 = phi ptr [%pending, %logical.or.merge.2], [%tmp9, %logical.or.merge.4]"
    );
    auto nested_or_cleanup = nested_short_circuit_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %tmp11)"
    );
    assert(nested_and_inner_pending_phi != std::string::npos);
    assert(nested_and_outer_pending_phi != std::string::npos);
    assert(nested_and_cleanup != std::string::npos);
    assert(nested_and_inner_pending_phi < nested_and_outer_pending_phi);
    assert(nested_and_outer_pending_phi < nested_and_cleanup);
    assert(nested_or_inner_pending_phi != std::string::npos);
    assert(nested_or_outer_pending_phi != std::string::npos);
    assert(nested_or_cleanup != std::string::npos);
    assert(nested_or_inner_pending_phi < nested_or_outer_pending_phi);
    assert(nested_or_outer_pending_phi < nested_or_cleanup);
    auto nested_short_circuit_handle_merge_run = run_program(
        app,
        nested_short_circuit_handle_merge_fixture
    );
    assert(nested_short_circuit_handle_merge_run.exit_code == 0);
    assert(nested_short_circuit_handle_merge_run.stdout_text.empty());
    assert(nested_short_circuit_handle_merge_run.stderr_text.empty());

    auto ternary_short_circuit_handle_merge_ir = run_emit_llvm(
        app,
        ternary_short_circuit_handle_merge_fixture
    );
    assert_success_with_stdout_contains(
        ternary_short_circuit_handle_merge_ir,
        {
            "%tmp3 = phi ptr [%worker, %ternary.then.1], [null, %logical.and.rhs.2]",
            "%tmp5 = phi ptr [%tmp3, %logical.and.merge.2], [%worker, %ternary.else.1]",
            "call void @__orison_concurrency_handle_destroy(ptr %tmp5)",
            "%tmp4 = phi ptr [%pending, %ternary.else.1], [null, %logical.or.rhs.2]",
            "%tmp6 = phi ptr [%pending, %ternary.then.1], [%tmp4, %logical.or.merge.2]",
            "call void @__orison_concurrency_handle_destroy(ptr %tmp6)",
        }
    );
    auto const& ternary_short_circuit_ir = ternary_short_circuit_handle_merge_ir.stdout_text;
    auto ternary_then_inner_phi = ternary_short_circuit_ir.find(
        "%tmp3 = phi ptr [%worker, %ternary.then.1], [null, %logical.and.rhs.2]"
    );
    auto ternary_then_outer_phi = ternary_short_circuit_ir.find(
        "%tmp5 = phi ptr [%tmp3, %logical.and.merge.2], [%worker, %ternary.else.1]"
    );
    auto ternary_then_cleanup = ternary_short_circuit_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %tmp5)"
    );
    auto ternary_else_inner_phi = ternary_short_circuit_ir.find(
        "%tmp4 = phi ptr [%pending, %ternary.else.1], [null, %logical.or.rhs.2]"
    );
    auto ternary_else_outer_phi = ternary_short_circuit_ir.find(
        "%tmp6 = phi ptr [%pending, %ternary.then.1], [%tmp4, %logical.or.merge.2]"
    );
    auto ternary_else_cleanup = ternary_short_circuit_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %tmp6)"
    );
    assert(ternary_then_inner_phi != std::string::npos);
    assert(ternary_then_outer_phi != std::string::npos);
    assert(ternary_then_cleanup != std::string::npos);
    assert(ternary_then_inner_phi < ternary_then_outer_phi);
    assert(ternary_then_outer_phi < ternary_then_cleanup);
    assert(ternary_else_inner_phi != std::string::npos);
    assert(ternary_else_outer_phi != std::string::npos);
    assert(ternary_else_cleanup != std::string::npos);
    assert(ternary_else_inner_phi < ternary_else_outer_phi);
    assert(ternary_else_outer_phi < ternary_else_cleanup);
    auto ternary_short_circuit_handle_merge_run = run_program(
        app,
        ternary_short_circuit_handle_merge_fixture
    );
    assert(ternary_short_circuit_handle_merge_run.exit_code == 0);
    assert(ternary_short_circuit_handle_merge_run.stdout_text.empty());
    assert(ternary_short_circuit_handle_merge_run.stderr_text.empty());

    auto branch_short_circuit_condition_handle_merge_ir = run_emit_llvm(
        app,
        branch_short_circuit_condition_handle_merge_fixture
    );
    assert_success_with_stdout_contains(
        branch_short_circuit_condition_handle_merge_ir,
        {
            "%tmp3 = phi ptr [%worker, %worker.thread.spawn_ok.0], [null, %logical.and.rhs.1]",
            "br i1 %tmp2, label %if.then.2, label %if.else.2",
            "if.merge.2:\n  call void @__orison_concurrency_handle_destroy(ptr %tmp3)",
            "%tmp3 = phi ptr [%pending, %pending.task.spawn_ok.0], [null, %logical.or.rhs.1]",
            "switch i1 %tmp2, label %switch.default.2",
            "switch.merge.2:\n  call void @__orison_concurrency_handle_destroy(ptr %tmp3)",
        }
    );
    auto const& branch_condition_ir = branch_short_circuit_condition_handle_merge_ir.stdout_text;
    auto if_condition_phi = branch_condition_ir.find(
        "%tmp3 = phi ptr [%worker, %worker.thread.spawn_ok.0], [null, %logical.and.rhs.1]"
    );
    auto if_condition_branch = branch_condition_ir.find(
        "br i1 %tmp2, label %if.then.2, label %if.else.2",
        if_condition_phi
    );
    auto if_condition_cleanup = branch_condition_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %tmp3)",
        if_condition_branch
    );
    auto switch_condition_phi = branch_condition_ir.find(
        "%tmp3 = phi ptr [%pending, %pending.task.spawn_ok.0], [null, %logical.or.rhs.1]"
    );
    auto switch_condition_branch = branch_condition_ir.find(
        "switch i1 %tmp2, label %switch.default.2",
        switch_condition_phi
    );
    auto switch_condition_cleanup = branch_condition_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %tmp3)",
        switch_condition_branch
    );
    assert(if_condition_phi != std::string::npos);
    assert(if_condition_branch != std::string::npos);
    assert(if_condition_cleanup != std::string::npos);
    assert(if_condition_phi < if_condition_branch);
    assert(if_condition_branch < if_condition_cleanup);
    assert(switch_condition_phi != std::string::npos);
    assert(switch_condition_branch != std::string::npos);
    assert(switch_condition_cleanup != std::string::npos);
    assert(switch_condition_phi < switch_condition_branch);
    assert(switch_condition_branch < switch_condition_cleanup);
    auto branch_short_circuit_condition_handle_merge_run = run_program(
        app,
        branch_short_circuit_condition_handle_merge_fixture
    );
    assert(branch_short_circuit_condition_handle_merge_run.exit_code == 0);
    assert(branch_short_circuit_condition_handle_merge_run.stdout_text.empty());
    assert(branch_short_circuit_condition_handle_merge_run.stderr_text.empty());

    auto guard_short_circuit_condition_handle_merge_ir = run_emit_llvm(
        app,
        guard_short_circuit_condition_handle_merge_fixture
    );
    assert_success_with_stdout_contains(
        guard_short_circuit_condition_handle_merge_ir,
        {
            "%tmp3 = phi ptr [%worker, %worker.thread.spawn_ok.0], [null, %logical.and.rhs.1]",
            "guard.failure.2:\n  call void @__orison_concurrency_handle_destroy(ptr %tmp3)\n  ret void\n"
            "guard.merge.2:\n  call void @__orison_concurrency_handle_destroy(ptr %tmp3)",
            "%tmp3 = phi ptr [%pending, %pending.task.spawn_ok.0], [null, %logical.or.rhs.1]",
            "call void @__orison_task_await(ptr %pending)",
        }
    );
    auto const& guard_condition_ir = guard_short_circuit_condition_handle_merge_ir.stdout_text;
    auto thread_guard_function = guard_condition_ir.find("define void @thread_guard_condition");
    auto thread_guard_phi = guard_condition_ir.find(
        "%tmp3 = phi ptr [%worker, %worker.thread.spawn_ok.0], [null, %logical.and.rhs.1]",
        thread_guard_function
    );
    auto thread_guard_failure_cleanup = guard_condition_ir.find(
        "guard.failure.2:\n  call void @__orison_concurrency_handle_destroy(ptr %tmp3)",
        thread_guard_phi
    );
    auto thread_guard_success_cleanup = guard_condition_ir.find(
        "guard.merge.2:\n  call void @__orison_concurrency_handle_destroy(ptr %tmp3)",
        thread_guard_failure_cleanup
    );
    auto task_guard_function = guard_condition_ir.find("define void @task_guard_condition");
    auto task_guard_phi = guard_condition_ir.find(
        "%tmp3 = phi ptr [%pending, %pending.task.spawn_ok.0], [null, %logical.or.rhs.1]",
        task_guard_function
    );
    auto task_guard_failure_cleanup = guard_condition_ir.find(
        "guard.failure.2:\n  call void @__orison_concurrency_handle_destroy(ptr %tmp3)",
        task_guard_phi
    );
    auto task_guard_success_cleanup = guard_condition_ir.find(
        "guard.merge.2:\n  call void @__orison_concurrency_handle_destroy(ptr %tmp3)",
        task_guard_failure_cleanup
    );
    assert(thread_guard_function != std::string::npos);
    assert(thread_guard_phi != std::string::npos);
    assert(thread_guard_failure_cleanup != std::string::npos);
    assert(thread_guard_success_cleanup != std::string::npos);
    assert(thread_guard_phi < thread_guard_failure_cleanup);
    assert(thread_guard_failure_cleanup < thread_guard_success_cleanup);
    assert(task_guard_function != std::string::npos);
    assert(task_guard_phi != std::string::npos);
    assert(task_guard_failure_cleanup != std::string::npos);
    assert(task_guard_success_cleanup != std::string::npos);
    assert(task_guard_phi < task_guard_failure_cleanup);
    assert(task_guard_failure_cleanup < task_guard_success_cleanup);
    auto guard_short_circuit_condition_handle_merge_run = run_program(
        app,
        guard_short_circuit_condition_handle_merge_fixture
    );
    assert(guard_short_circuit_condition_handle_merge_run.exit_code == 0);
    assert(guard_short_circuit_condition_handle_merge_run.stdout_text.empty());
    assert(guard_short_circuit_condition_handle_merge_run.stderr_text.empty());

    auto loop_short_circuit_condition_handle_merge_ir = run_emit_llvm(
        app,
        loop_short_circuit_condition_handle_merge_fixture
    );
    assert_success_with_stdout_contains(
        loop_short_circuit_condition_handle_merge_ir,
        {
            "%tmp7 = phi ptr [%tmp2, %while.condition.1], [null, %logical.or.rhs.2]",
            "br i1 %tmp6, label %while.body.1, label %while.exit.1",
            "while.body.1:\n  %tmp8 = load ptr, ptr %tmp1\n  store i1 1, ptr %consume.addr\n"
                "  store ptr %tmp8, ptr %tmp1\n  br label %while.condition.1",
            "while.exit.1:\n  call void @__orison_concurrency_handle_destroy(ptr %tmp7)",
            "%tmp10 = phi ptr [%tmp5, %repeat.condition.1], [null, %logical.or.rhs.2]",
            "br i1 %tmp9, label %repeat.body.1, label %repeat.exit.1",
            "repeat.exit.1:\n  call void @__orison_concurrency_handle_destroy(ptr %tmp10)",
        }
    );
    auto const& loop_condition_ir = loop_short_circuit_condition_handle_merge_ir.stdout_text;
    auto while_handle_phi = loop_condition_ir.find(
        "%tmp7 = phi ptr [%tmp2, %while.condition.1], [null, %logical.or.rhs.2]"
    );
    auto while_backedge = loop_condition_ir.find(
        "while.body.1:\n  %tmp8 = load ptr, ptr %tmp1\n  store i1 1, ptr %consume.addr\n"
            "  store ptr %tmp8, ptr %tmp1\n  br label %while.condition.1",
        while_handle_phi
    );
    auto while_exit_cleanup = loop_condition_ir.find(
        "while.exit.1:\n  call void @__orison_concurrency_handle_destroy(ptr %tmp7)",
        while_backedge
    );
    auto repeat_handle_phi = loop_condition_ir.find(
        "%tmp10 = phi ptr [%tmp5, %repeat.condition.1], [null, %logical.or.rhs.2]"
    );
    auto repeat_backedge = loop_condition_ir.find(
        "br i1 %tmp9, label %repeat.body.1, label %repeat.exit.1",
        repeat_handle_phi
    );
    auto repeat_exit_cleanup = loop_condition_ir.find(
        "repeat.exit.1:\n  call void @__orison_concurrency_handle_destroy(ptr %tmp10)",
        repeat_backedge
    );
    assert(while_handle_phi != std::string::npos);
    assert(while_backedge != std::string::npos);
    assert(while_exit_cleanup != std::string::npos);
    assert(while_handle_phi < while_backedge);
    assert(while_backedge < while_exit_cleanup);
    assert(repeat_handle_phi != std::string::npos);
    assert(repeat_backedge != std::string::npos);
    assert(repeat_exit_cleanup != std::string::npos);
    assert(repeat_handle_phi < repeat_backedge);
    assert(repeat_backedge < repeat_exit_cleanup);
    auto loop_short_circuit_condition_handle_merge_run = run_program(
        app,
        loop_short_circuit_condition_handle_merge_fixture
    );
    assert(loop_short_circuit_condition_handle_merge_run.exit_code == 0);
    assert(loop_short_circuit_condition_handle_merge_run.stdout_text.empty());
    assert(loop_short_circuit_condition_handle_merge_run.stderr_text.empty());

    auto loop_control_short_circuit_condition_handle_merge_ir = run_emit_llvm(
        app,
        loop_control_short_circuit_condition_handle_merge_fixture
    );
    assert_success_with_stdout_contains(
        loop_control_short_circuit_condition_handle_merge_ir,
        {
            "%tmp7 = phi ptr [%tmp5, %logical.or.merge.2], [%tmp6, %while.body.1]",
            "while.body.1:\n  %tmp8 = load ptr, ptr %tmp1\n  store i1 1, ptr %consume.addr\n"
                "  store ptr %tmp8, ptr %tmp1\n  br label %while.condition.1",
            "if.then.2:\n  br label %repeat.exit.1",
            "%tmp13 = phi ptr [%tmp12, %logical.or.merge.3], [%tmp2, %if.then.2]",
            "call void @__orison_concurrency_handle_destroy(ptr %tmp13)",
            "if.then.2:\n  store ptr %tmp2, ptr %tmp1\n  br label %repeat.condition.1",
            "repeat.exit.1:\n  call void @__orison_concurrency_handle_destroy(ptr %tmp12)",
        }
    );
    auto const& loop_control_ir = loop_control_short_circuit_condition_handle_merge_ir.stdout_text;
    auto repeat_break_definition = loop_control_ir.find("define void @repeat_break()");
    auto repeat_break_exit_phi = loop_control_ir.find(
        "%tmp13 = phi ptr [%tmp12, %logical.or.merge.3], [%tmp2, %if.then.2]",
        repeat_break_definition
    );
    auto repeat_break_cleanup = loop_control_ir.find(
        "call void @__orison_concurrency_handle_destroy(ptr %tmp13)",
        repeat_break_exit_phi
    );
    auto repeat_continue_definition = loop_control_ir.find("define void @repeat_continue()");
    assert(repeat_break_definition != std::string::npos);
    assert(repeat_break_exit_phi != std::string::npos);
    assert(repeat_break_cleanup != std::string::npos);
    assert(repeat_break_definition < repeat_break_exit_phi);
    assert(repeat_break_exit_phi < repeat_break_cleanup);
    assert(repeat_break_cleanup < repeat_continue_definition);
    auto loop_control_short_circuit_condition_handle_merge_run = run_program(
        app,
        loop_control_short_circuit_condition_handle_merge_fixture
    );
    assert(loop_control_short_circuit_condition_handle_merge_run.exit_code == 0);
    assert(loop_control_short_circuit_condition_handle_merge_run.stdout_text.empty());
    assert(loop_control_short_circuit_condition_handle_merge_run.stderr_text.empty());

    auto nested_loop_control_handle_merge_ir = run_emit_llvm(
        app,
        nested_loop_control_handle_merge_fixture
    );
    assert_success_with_stdout_contains(
        nested_loop_control_handle_merge_ir,
        {
            "%tmp20 = phi ptr [%tmp18, %logical.or.merge.5], [%tmp9, %if.merge.4]",
            "%tmp26 = phi ptr [%tmp25, %logical.or.merge.6], [%tmp19, %repeat.exit.3]",
            "%tmp27 = phi ptr [%tmp22, %logical.or.merge.6], [%tmp20, %repeat.exit.3]",
            "call void @__orison_concurrency_handle_destroy(ptr %tmp26)\n"
                "  call void @__orison_concurrency_handle_destroy(ptr %tmp27)",
            "while.exit.4:\n  br label %while.exit.2",
            "%tmp24 = phi ptr [%tmp5, %logical.or.merge.3], [%tmp20, %while.exit.4]",
            "call void @__orison_concurrency_handle_destroy(ptr %tmp23)\n"
                "  call void @__orison_concurrency_handle_destroy(ptr %tmp24)",
        }
    );
    auto const& nested_loop_ir = nested_loop_control_handle_merge_ir.stdout_text;
    auto nested_repeat_definition = nested_loop_ir.find("define void @nested_repeat()");
    auto inner_repeat_exit_phi = nested_loop_ir.find(
        "%tmp20 = phi ptr [%tmp18, %logical.or.merge.5], [%tmp9, %if.merge.4]",
        nested_repeat_definition
    );
    auto outer_repeat_exit_phi = nested_loop_ir.find(
        "%tmp26 = phi ptr [%tmp25, %logical.or.merge.6], [%tmp19, %repeat.exit.3]",
        inner_repeat_exit_phi
    );
    auto nested_while_definition = nested_loop_ir.find("define void @nested_while()");
    assert(nested_repeat_definition != std::string::npos);
    assert(inner_repeat_exit_phi != std::string::npos);
    assert(outer_repeat_exit_phi != std::string::npos);
    assert(nested_while_definition != std::string::npos);
    assert(nested_repeat_definition < inner_repeat_exit_phi);
    assert(inner_repeat_exit_phi < outer_repeat_exit_phi);
    assert(outer_repeat_exit_phi < nested_while_definition);
    auto nested_repeat_body = nested_loop_ir.substr(
        nested_repeat_definition,
        nested_while_definition - nested_repeat_definition
    );
    assert(
        nested_repeat_body.find(
            "entry:\n"
            "  %tmp2 = alloca ptr\n"
            "  %tmp3 = alloca ptr\n"
            "  %tmp6 = alloca ptr\n"
            "  %tmp7 = alloca ptr\n"
        ) != std::string::npos
    );
    auto nested_repeat_loop_body = nested_repeat_body.find("repeat.body.2:");
    assert(nested_repeat_loop_body != std::string::npos);
    assert(
        nested_repeat_body.find("alloca ptr", nested_repeat_loop_body) == std::string::npos
    );
    auto nested_loop_control_handle_merge_run = run_program(
        app,
        nested_loop_control_handle_merge_fixture
    );
    assert(nested_loop_control_handle_merge_run.exit_code == 0);
    assert(nested_loop_control_handle_merge_run.stdout_text.empty());
    assert(nested_loop_control_handle_merge_run.stderr_text.empty());

    auto loop_carried_handle_state_ir = run_emit_llvm(app, loop_carried_handle_state_fixture);
    assert_success_with_stdout_contains(
        loop_carried_handle_state_ir,
        {
            "store ptr %pending, ptr %tmp1\n  br label %while.condition.1",
            "while.body.1:\n  %tmp5 = load ptr, ptr %tmp1",
            "%tmp9 = phi ptr [null, %if.then.2], [%tmp5, %while.body.1]",
            "store ptr %tmp9, ptr %tmp1\n  br label %while.condition.1",
            "while.exit.1:\n  call void @__orison_concurrency_handle_destroy(ptr %tmp2)",
            "store ptr %worker, ptr %tmp1\n  br label %repeat.body.1",
            "%tmp6 = phi ptr [null, %if.then.2], [%tmp2, %repeat.body.1]",
            "if.then.3:\n  store ptr %tmp6, ptr %tmp1\n  br label %repeat.condition.1",
            "repeat.condition.1:\n  %tmp11 = load ptr, ptr %tmp1",
            "repeat.exit.1:\n  call void @__orison_concurrency_handle_destroy(ptr %tmp11)",
        }
    );
    auto const& loop_carried_ir = loop_carried_handle_state_ir.stdout_text;
    for (auto const* symbol : {"fixed_for_workers", "dynamic_for_workers"}) {
        auto start = loop_carried_ir.find(std::string {"define i32 @"} + symbol + "(");
        assert(start != std::string::npos);
        auto end = loop_carried_ir.find("\n}", start);
        assert(end != std::string::npos);
        auto ir = loop_carried_ir.substr(start, end - start);
        auto fixed = std::string_view {symbol} == "fixed_for_workers";
        auto loop = ir.find(fixed ? "for.iteration.0.0:" : "for.condition.3:");
        assert(loop != std::string::npos);
        assert(ir.find("%pending.task.env = alloca { i32 }") < loop);
        assert(ir.find("%worker.thread.env = alloca { i32 }") < loop);
        assert(ir.find("%pending.task.result = alloca i32") < loop);
        assert(ir.find("%worker.thread.result = alloca i32") < loop);
        assert(ir.find("alloca ", loop) == std::string::npos);
        assert(ir.find("call void @__orison_task_await(ptr %pending)", loop) != std::string::npos);
        assert(ir.find("call void @__orison_thread_join(ptr %worker)", loop) != std::string::npos);
        if (fixed) {
            for (auto const* kind : {"task_thunk", "task_cleanup", "thread_thunk", "thread_cleanup"}) {
                auto prefix = std::string {"@__orison_"} + kind + ".fixed_for_workers.";
                auto definition = "define private void " + prefix;
                auto first = loop_carried_ir.find(definition);
                assert(first != std::string::npos);
                assert(loop_carried_ir.find(definition, first + 1) == std::string::npos);
                auto symbol_start = loop_carried_ir.find(prefix, first);
                auto symbol_end = loop_carried_ir.find('(', symbol_start);
                assert(symbol_end != std::string::npos);
                auto symbol = loop_carried_ir.substr(symbol_start, symbol_end - symbol_start);
                auto references = 0;
                for (auto pos = ir.find(symbol); pos != std::string::npos; pos = ir.find(symbol, pos + symbol.size())) {
                    ++references;
                }
                assert(references == 3);
            }
            for (auto const* prefix : {"%pending.task", "%worker.thread"}) {
                auto const site = std::string {prefix};
                assert(ir.find(site + ".env.") == std::string::npos);
                assert(ir.find(site + ".result.") == std::string::npos);
                auto const buffers = "ptr " + site + ".env, ptr " + site + ".result, i64 4";
                for (auto index = 0; index < 3; ++index) {
                    auto iteration = ir.find("for.iteration.0." + std::to_string(index) + ":");
                    assert(iteration != std::string::npos);
                    auto next = ir.find("\nfor.", iteration);
                    assert(next != std::string::npos);
                    auto capture = ir.find("ptr " + site + ".env, i32 0, i32 0", iteration);
                    auto write = ir.find("store i32 %snapshot", capture);
                    auto spawn = ir.find(buffers, write);
                    assert(capture < write && write < spawn && spawn < next);
                    assert(ir.find("load i32, ptr " + site + ".result", spawn) < next);
                }
            }
            assert(ir.find("  call void @__orison_concurrency_handle_destroy(ptr %worker.1)\n"
                           "  call void @__orison_concurrency_handle_destroy(ptr %pending.1)\n"
                           "  br label %for.iteration.0.2") != std::string::npos);
        } else {
            auto const cleanup_edge = std::string {
                "  call void @__orison_concurrency_handle_destroy(ptr %worker)\n"
                "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
                "  br label %for."
            };
            assert(ir.find(cleanup_edge + "continue.3") != std::string::npos);
            assert(ir.find(cleanup_edge + "exit.3") != std::string::npos);
        }
    }
    auto while_sum_start = loop_carried_ir.find("define i32 @while_spawn_sum()");
    assert(while_sum_start != std::string::npos);
    auto while_sum_end = loop_carried_ir.find("\n}", while_sum_start);
    assert(while_sum_end != std::string::npos);
    auto while_sum_ir = loop_carried_ir.substr(while_sum_start, while_sum_end - while_sum_start);
    auto condition = while_sum_ir.find("while.condition.0:");
    auto body = while_sum_ir.find("while.body.0:");
    auto backedge_position = while_sum_ir.find("br label %while.condition.0", body);
    assert(condition < body && body < backedge_position && backedge_position != std::string::npos);
    assert(while_sum_ir.find("%pending.task.result = alloca i32") < condition);
    assert(while_sum_ir.find("%worker.thread.result = alloca i32") < condition);
    assert(while_sum_ir.find("alloca ", body) == std::string::npos);
    assert(while_sum_ir.find("@__orison_task_await(ptr %pending)", body) < backedge_position);
    assert(while_sum_ir.find("@__orison_thread_join(ptr %worker)", body) < backedge_position);
    assert(while_sum_ir.find("ptr %unused_task.task.env, ptr null, i64 0", body) < backedge_position);
    assert(while_sum_ir.find("ptr %unused_thread.thread.env, ptr null, i64 0", body) < backedge_position);
    for (auto const* name : {"pending", "worker", "unused_task", "unused_thread"}) {
        auto destroy = std::string {"call void @__orison_concurrency_handle_destroy(ptr %"} + name + ")";
        auto first = while_sum_ir.find(destroy, body);
        assert(first < backedge_position && while_sum_ir.find(destroy, first + 1) == std::string::npos);
    }
    auto sum_start = loop_carried_ir.find("define i32 @loop_spawn_sum() {\nentry:\n");
    assert(sum_start != std::string::npos);
    auto sum_end = loop_carried_ir.find("\n}", sum_start);
    assert(sum_end != std::string::npos);
    auto sum_ir = loop_carried_ir.substr(sum_start, sum_end - sum_start);
    auto first_loop = sum_ir.find("repeat.body.0:");
    assert(first_loop != std::string::npos);
    assert(sum_ir.find("%pending.task.env = alloca { i32 }") < first_loop);
    assert(sum_ir.find("%pending.task.result = alloca i32") < first_loop);
    assert(sum_ir.find("%worker.thread.env = alloca { i32 }") < first_loop);
    assert(sum_ir.find("%worker.thread.result = alloca i32") < first_loop);
    assert(sum_ir.find("store i32 %current,", first_loop) != std::string::npos);
    assert(sum_ir.find("store i32 %remaining,", first_loop) != std::string::npos);
    auto delayed_loop = sum_ir.find("repeat.body.4:");
    assert(delayed_loop != std::string::npos);
    assert(sum_ir.find("%delayed.thread.env = alloca { i32 }") < first_loop);
    assert(sum_ir.find("%delayed.thread.result = alloca i32") < first_loop);
    assert(sum_ir.find("store i32 %snapshot,", delayed_loop) != std::string::npos);
    assert(sum_ir.find("alloca ", first_loop) == std::string::npos);
    for (auto const* name : {"pending", "worker", "delayed"}) {
        auto destroy = std::string {"call void @__orison_concurrency_handle_destroy(ptr %"} + name + ")";
        auto first = sum_ir.find(destroy);
        assert(first != std::string::npos && sum_ir.find(destroy, first + 1) == std::string::npos);
    }
    auto abandon_start = loop_carried_ir.find("define i32 @abandon_on_loop_exit(");
    assert(abandon_start != std::string::npos);
    auto abandon_end = loop_carried_ir.find("\n}", abandon_start);
    assert(abandon_end != std::string::npos);
    auto abandon_ir = loop_carried_ir.substr(abandon_start, abandon_end - abandon_start);
    auto first_spawn = abandon_ir.find("%survivor = call ptr");
    auto loop_body = abandon_ir.find("repeat.body.1:");
    assert(first_spawn < loop_body && loop_body != std::string::npos);
    assert(abandon_ir.find("%local_worker.thread.env = alloca { i32 }") < first_spawn);
    assert(abandon_ir.find("%local_worker.thread.result = alloca i1") < first_spawn);
    assert(abandon_ir.find("%local_task.task.env = alloca { i32 }") < first_spawn);
    assert(abandon_ir.find("%local_task.task.result = alloca i1") < first_spawn);
    assert(abandon_ir.find("alloca ", loop_body) == std::string::npos);
    auto worker_capture = abandon_ir.find("store i32 %current_iteration,", loop_body);
    assert(worker_capture != std::string::npos);
    assert(abandon_ir.find("store i32 %current_iteration,", worker_capture + 1) != std::string::npos);
    auto const cleanup = std::string {
        "  call void @__orison_concurrency_handle_destroy(ptr %local_worker)\n"
        "  call void @__orison_concurrency_handle_destroy(ptr %local_task)\n"
    };
    auto const backedge = "  store ptr %tmp2, ptr %tmp1\n  br label %repeat.condition.1";
    assert(abandon_ir.find("if.then.4:\n  call void @__orison_concurrency_handle_destroy(ptr %tmp2)\n" +
                           cleanup + "  ret i32 9") != std::string::npos);
    assert(abandon_ir.find("if.then.5:\n" + cleanup + backedge) != std::string::npos);
    assert(abandon_ir.find("if.then.6:\n" + cleanup + "  br label %repeat.exit.1") != std::string::npos);
    assert(abandon_ir.find("if.merge.6:\n" + cleanup + backedge) != std::string::npos);
    assert(abandon_ir.find("call void @__orison_thread_join(", abandon_ir.find("repeat.exit.1:")) != std::string::npos);

    auto while_start = loop_carried_ir.find("define i32 @abandon_on_while_exit(");
    assert(while_start != std::string::npos);
    auto while_end = loop_carried_ir.find("\n}", while_start);
    assert(while_end != std::string::npos);
    auto while_ir = loop_carried_ir.substr(while_start, while_end - while_start);
    auto const while_backedge_text = "  store ptr %tmp5, ptr %tmp1\n  br label %while.condition.1";
    assert(while_ir.find("if.then.4:\n  call void @__orison_concurrency_handle_destroy(ptr %tmp5)\n" +
                         cleanup + "  ret i32 9") != std::string::npos);
    assert(while_ir.find("if.then.5:\n" + cleanup + while_backedge_text) != std::string::npos);
    assert(while_ir.find("if.then.6:\n" + cleanup + "  br label %while.exit.1") != std::string::npos);
    assert(while_ir.find("if.merge.6:\n" + cleanup + while_backedge_text) != std::string::npos);
    assert(while_ir.find(
        "while.exit.1:\n"
        "  %tmp17 = phi ptr [%tmp2, %while.condition.1], [%tmp5, %if.then.6]\n"
        "  call void @__orison_thread_join(ptr %tmp17)\n"
        "  %tmp18 = load i32, ptr %survivor.thread.result\n"
        "  call void @__orison_concurrency_handle_destroy(ptr %tmp17)"
    ) != std::string::npos);

    auto outer_thunk = loop_carried_ir.find("define private void @__orison_thread_thunk.nested_worker_result.");
    assert(outer_thunk != std::string::npos);
    auto thunk_entry = loop_carried_ir.find("entry:\n  %tmp1 = alloca ptr\n", outer_thunk);
    auto inner_store = loop_carried_ir.find("store ptr %inner, ptr %tmp1", outer_thunk);
    auto thunk_end = loop_carried_ir.find("\n}", outer_thunk);
    assert(thunk_end != std::string::npos);
    assert(thunk_entry < inner_store && inner_store < thunk_end);
    auto while_carried_definition = loop_carried_ir.find("define void @while_consume_then_continue()");
    auto repeat_carried_definition = loop_carried_ir.find("define void @repeat_consume_then_continue()");
    assert(while_carried_definition != std::string::npos);
    assert(repeat_carried_definition != std::string::npos);
    assert(while_carried_definition < repeat_carried_definition);
    auto while_carried_body = loop_carried_ir.substr(
        while_carried_definition,
        repeat_carried_definition - while_carried_definition
    );
    auto repeat_carried_end = loop_carried_ir.find("\n}", repeat_carried_definition);
    assert(repeat_carried_end != std::string::npos);
    auto repeat_carried_body = loop_carried_ir.substr(
        repeat_carried_definition,
        repeat_carried_end - repeat_carried_definition
    );
    assert(while_carried_body.find("entry:\n  %tmp1 = alloca ptr\n") != std::string::npos);
    assert(repeat_carried_body.find("entry:\n  %tmp1 = alloca ptr\n") != std::string::npos);
    assert(while_carried_body.find("destroy(ptr %pending)") == std::string::npos);
    assert(repeat_carried_body.find("destroy(ptr %worker)") == std::string::npos);
    auto loop_carried_handle_state_run = run_program(app, loop_carried_handle_state_fixture);
    assert(loop_carried_handle_state_run.exit_code == 0);
    assert(loop_carried_handle_state_run.stdout_text.empty());
    assert(loop_carried_handle_state_run.stderr_text.empty());

    auto for_body_thread_ir = run_emit_llvm(app, for_body_thread_fixture);
    assert_success_with_stdout_contains(
        for_body_thread_ir,
        {
            "define i32 @sum_in_thread()",
            "define private void @__orison_thread_thunk.sum_in_thread.4.0(ptr %environment, ptr %result_storage)",
            "for.iteration.0.0:",
            "for.iteration.0.1:",
            "for.iteration.0.2:",
            "add i32 %tmp0, 1",
            "add i32 %tmp2, 2",
            "add i32 %tmp4, 3",
            "store i32 %tmp6, ptr %result_storage",
            "call void @__orison_thread_join(ptr %worker)",
            "call void @__orison_concurrency_handle_destroy(ptr %worker)",
        }
    );
    auto for_body_thread_run = run_program(app, for_body_thread_fixture);
    assert(for_body_thread_run.exit_code == 0);
    assert(for_body_thread_run.stdout_text.empty());
    assert(for_body_thread_run.stderr_text.empty());

    auto defer_body_thread_ir = run_emit_llvm(app, defer_body_thread_fixture);
    assert_success_with_stdout_contains(
        defer_body_thread_ir,
        {
            "@.str.0 = private unnamed_addr constant [14 x i8] c\"thread defer\\0A\\00\"",
            "define private void @__orison_thread_thunk.deferred_result.7.0(ptr %environment, ptr %result_storage)",
            "call i32 (ptr, ...) @printf(ptr @.str.0)",
            "store i32 7, ptr %result_storage",
            "call void @__orison_thread_join(ptr %worker)",
            "call void @__orison_concurrency_handle_destroy(ptr %worker)",
        }
    );
    auto defer_thunk = defer_body_thread_ir.stdout_text.find(
        "define private void @__orison_thread_thunk.deferred_result"
    );
    auto deferred_call = defer_body_thread_ir.stdout_text.find(
        "call i32 (ptr, ...) @printf(ptr @.str.0)",
        defer_thunk
    );
    auto result_store = defer_body_thread_ir.stdout_text.find(
        "store i32 7, ptr %result_storage",
        deferred_call
    );
    assert(defer_thunk != std::string::npos);
    assert(deferred_call != std::string::npos);
    assert(result_store != std::string::npos);
    assert(deferred_call < result_store);
    auto defer_body_thread_run = run_program(app, defer_body_thread_fixture);
    assert(defer_body_thread_run.exit_code == 0);
    assert(defer_body_thread_run.stdout_text.empty());
    assert(defer_body_thread_run.stderr_text.empty());

    auto while_repeat_body_thread_ir = run_emit_llvm(app, while_repeat_body_thread_fixture);
    assert_success_with_stdout_contains(
        while_repeat_body_thread_ir,
        {
            "define i32 @loop_result()",
            "define private void @__orison_thread_thunk.loop_result",
            "while.condition.",
            "while.body.",
            "while.exit.",
            "repeat.body.",
            "repeat.condition.",
            "repeat.exit.",
            "store i32 %tmp",
            "ptr %result_storage",
            "call void @__orison_thread_join(ptr %worker)",
            "call void @__orison_concurrency_handle_destroy(ptr %worker)",
        }
    );
    auto loop_thunk = while_repeat_body_thread_ir.stdout_text.find(
        "define private void @__orison_thread_thunk.loop_result"
    );
    auto while_condition = while_repeat_body_thread_ir.stdout_text.find(
        "while.condition.0:",
        loop_thunk
    );
    auto repeat_body = while_repeat_body_thread_ir.stdout_text.find(
        "repeat.body.1:",
        while_condition
    );
    auto loop_result_store = while_repeat_body_thread_ir.stdout_text.find(
        "store i32 %tmp10, ptr %result_storage",
        repeat_body
    );
    assert(loop_thunk != std::string::npos);
    assert(while_condition != std::string::npos);
    assert(repeat_body != std::string::npos);
    assert(loop_result_store != std::string::npos);
    assert(while_condition < repeat_body);
    assert(repeat_body < loop_result_store);
    auto while_repeat_body_thread_run = run_program(app, while_repeat_body_thread_fixture);
    assert(while_repeat_body_thread_run.exit_code == 0);
    assert(while_repeat_body_thread_run.stdout_text.empty());
    assert(while_repeat_body_thread_run.stderr_text.empty());

    auto unsafe_body_thread_ir = run_emit_llvm(app, unsafe_body_thread_fixture);
    assert_success_with_stdout_contains(
        unsafe_body_thread_ir,
        {
            "define i32 @unsafe_result()",
            "define private void @__orison_thread_thunk.unsafe_result",
            "%value.addr = alloca i32",
            "store i32 3, ptr %value.addr",
            "%values.addr = alloca [2 x i32]",
            "getelementptr [2 x i32]",
            "store i32 9, ptr %value.addr",
            "store i32 11, ptr %tmp",
            "load i32, ptr %value.addr",
            "ptr %result_storage",
            "call void @__orison_thread_join(ptr %worker)",
            "call void @__orison_concurrency_handle_destroy(ptr %worker)",
        }
    );
    assert(unsafe_body_thread_ir.stdout_text.find("ptrtoint ptr %value.addr to i64") == std::string::npos);
    assert(unsafe_body_thread_ir.stdout_text.find("inttoptr i64") == std::string::npos);
    auto unsafe_thunk = unsafe_body_thread_ir.stdout_text.find(
        "define private void @__orison_thread_thunk.unsafe_result"
    );
    auto unsafe_store = unsafe_body_thread_ir.stdout_text.find(
        "store i32 9, ptr %value.addr",
        unsafe_thunk
    );
    auto unsafe_result_store = unsafe_body_thread_ir.stdout_text.find(
        "ptr %result_storage",
        unsafe_store
    );
    assert(unsafe_thunk != std::string::npos);
    assert(unsafe_store != std::string::npos);
    assert(unsafe_result_store != std::string::npos);
    assert(unsafe_store < unsafe_result_store);
    auto unsafe_body_thread_run = run_program(app, unsafe_body_thread_fixture);
    assert(unsafe_body_thread_run.exit_code == 0);
    assert(unsafe_body_thread_run.stdout_text.empty());
    assert(unsafe_body_thread_run.stderr_text.empty());

    auto if_switch_body_thread_ir = run_emit_llvm(app, if_switch_body_thread_fixture);
    assert_success_with_stdout_contains(
        if_switch_body_thread_ir,
        {
            "define i32 @selected(i1 %first)",
            "define private void @__orison_thread_thunk.selected",
            "br i1 %tmp1, label %if.then.",
            "if.then.",
            "if.else.",
            "if.merge.",
            "switch i32 %tmp",
            "switch.case.",
            "switch.default.",
            "switch.merge.",
            "store i32 %tmp7, ptr %result_storage",
            "call void @__orison_thread_join(ptr %worker)",
            "call void @__orison_concurrency_handle_destroy(ptr %worker)",
        }
    );
    auto if_switch_thunk = if_switch_body_thread_ir.stdout_text.find(
        "define private void @__orison_thread_thunk.selected"
    );
    auto if_merge = if_switch_body_thread_ir.stdout_text.find("if.merge.0:", if_switch_thunk);
    auto switch_dispatch = if_switch_body_thread_ir.stdout_text.find(
        "switch i32 %tmp2",
        if_merge
    );
    auto switch_merge = if_switch_body_thread_ir.stdout_text.find(
        "switch.merge.1:",
        switch_dispatch
    );
    auto if_switch_result_store = if_switch_body_thread_ir.stdout_text.find(
        "store i32 %tmp7, ptr %result_storage",
        switch_merge
    );
    assert(if_switch_thunk != std::string::npos);
    assert(if_merge != std::string::npos);
    assert(switch_dispatch != std::string::npos);
    assert(switch_merge != std::string::npos);
    assert(if_switch_result_store != std::string::npos);
    assert(if_merge < switch_dispatch);
    assert(switch_dispatch < switch_merge);
    assert(switch_merge < if_switch_result_store);
    auto if_switch_body_thread_run = run_program(app, if_switch_body_thread_fixture);
    assert(if_switch_body_thread_run.exit_code == 0);
    assert(if_switch_body_thread_run.stdout_text.empty());
    assert(if_switch_body_thread_run.stderr_text.empty());

    auto guard_body_thread_ir = run_emit_llvm(app, guard_body_thread_fixture);
    assert_success_with_stdout_contains(
        guard_body_thread_ir,
        {
            "define i1 @selected(i1 %valid)",
            "define private void @__orison_thread_thunk.selected",
            "br i1 %tmp1, label %guard.merge.0, label %guard.failure.0",
            "guard.failure.0:\n  store i32 7, ptr %result_storage\n  ret void",
            "guard.merge.0:\n  store i32 9, ptr %result_storage\n  ret void",
            "call void @__orison_thread_join(ptr %worker)",
            "call void @__orison_concurrency_handle_destroy(ptr %worker)",
        }
    );
    auto guard_body_thread_run = run_program(app, guard_body_thread_fixture);
    assert(guard_body_thread_run.exit_code == 0);
    assert(guard_body_thread_run.stdout_text.empty());
    assert(guard_body_thread_run.stderr_text.empty());

    auto guard_body_task_cleanup_ir = run_emit_llvm(app, guard_body_task_cleanup_fixture);
    assert_success_with_stdout_contains(
        guard_body_task_cleanup_ir,
        {
            "declare void @__orison_dynamic_array_grow(",
            "define i32 @main()",
            "define private void @__orison_task_thunk.main",
            "guard.failure.1:",
            "guard.merge.1:",
            "call void @__orison_dynamic_array_deallocate(",
            "store i32 7, ptr %result_storage",
            "store i32 9, ptr %result_storage",
            "call void @__orison_task_await(ptr %failure_pending)",
            "call void @__orison_concurrency_handle_destroy(ptr %failure_pending)",
            "call void @__orison_task_await(ptr %success_pending)",
            "call void @__orison_concurrency_handle_destroy(ptr %success_pending)",
        }
    );
    auto task_cleanup_thunk = guard_body_task_cleanup_ir.stdout_text.find(
        "define private void @__orison_task_thunk.main"
    );
    auto task_guard_failure = guard_body_task_cleanup_ir.stdout_text.find(
        "guard.failure.1:",
        task_cleanup_thunk
    );
    auto task_failure_cleanup = guard_body_task_cleanup_ir.stdout_text.find(
        "call void @__orison_dynamic_array_deallocate(",
        task_guard_failure
    );
    auto task_failure_result_store = guard_body_task_cleanup_ir.stdout_text.find(
        "store i32 7, ptr %result_storage",
        task_failure_cleanup
    );
    auto task_guard_merge = guard_body_task_cleanup_ir.stdout_text.find(
        "guard.merge.1:",
        task_failure_result_store
    );
    auto task_success_cleanup = guard_body_task_cleanup_ir.stdout_text.find(
        "call void @__orison_dynamic_array_deallocate(",
        task_guard_merge
    );
    auto task_success_result_store = guard_body_task_cleanup_ir.stdout_text.find(
        "store i32 9, ptr %result_storage",
        task_success_cleanup
    );
    assert(task_cleanup_thunk != std::string::npos);
    assert(task_guard_failure != std::string::npos);
    assert(task_failure_cleanup != std::string::npos);
    assert(task_failure_result_store != std::string::npos);
    assert(task_guard_merge != std::string::npos);
    assert(task_success_cleanup != std::string::npos);
    assert(task_success_result_store != std::string::npos);
    assert(task_guard_failure < task_failure_cleanup);
    assert(task_failure_cleanup < task_failure_result_store);
    assert(task_failure_result_store < task_guard_merge);
    assert(task_guard_merge < task_success_cleanup);
    assert(task_success_cleanup < task_success_result_store);
    auto guard_body_task_cleanup_run = run_program(app, guard_body_task_cleanup_fixture);
    assert(guard_body_task_cleanup_run.exit_code == 0);
    assert(guard_body_task_cleanup_run.stdout_text.empty());
    assert(guard_body_task_cleanup_run.stderr_text.empty());

    auto dynamic_array_task_result_path = std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_dynamic_array_task_result_main.or";
    auto dynamic_array_task_result_ir = run_emit_llvm(app, dynamic_array_task_result_path);
    assert_success_with_stdout_contains(
        dynamic_array_task_result_ir,
        {
            "%pending.task.result = alloca { ptr, i64, i64 }",
            "define private void @__orison_task_thunk.main",
            "store { ptr, i64, i64 } %tmp1, ptr %result_storage",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load { ptr, i64, i64 }, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "store { ptr, i64, i64 } %tmp1, ptr %values.addr",
            "%values.dynamic_array_index2.in_bounds = icmp ult i64 0, "
            "%values.dynamic_array_index2.length",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%values.dynamic_array_cleanup4.cleanup.data, i64 4, "
            "i64 %values.dynamic_array_cleanup4.cleanup.capacity)",
        }
    );
    auto dynamic_array_task_thunk = dynamic_array_task_result_ir.stdout_text.find(
        "define private void @__orison_task_thunk.main"
    );
    auto dynamic_array_task_store = dynamic_array_task_result_ir.stdout_text.find(
        "store { ptr, i64, i64 } %tmp1, ptr %result_storage",
        dynamic_array_task_thunk
    );
    auto dynamic_array_task_thunk_end = dynamic_array_task_result_ir.stdout_text.find(
        "\n}\n",
        dynamic_array_task_store
    );
    auto dynamic_array_task_await = dynamic_array_task_result_ir.stdout_text.find(
        "call void @__orison_task_await(ptr %pending)"
    );
    auto dynamic_array_task_load = dynamic_array_task_result_ir.stdout_text.find(
        "%tmp1 = load { ptr, i64, i64 }, ptr %pending.task.result",
        dynamic_array_task_await
    );
    auto dynamic_array_task_handle_destroy = dynamic_array_task_result_ir.stdout_text.find(
        "call void @__orison_concurrency_handle_destroy(ptr %pending)",
        dynamic_array_task_load
    );
    auto dynamic_array_task_cleanup = dynamic_array_task_result_ir.stdout_text.find(
        "call void @__orison_dynamic_array_deallocate(",
        dynamic_array_task_handle_destroy
    );
    auto dynamic_array_task_thunk_cleanup = dynamic_array_task_result_ir.stdout_text.find(
        "call void @__orison_dynamic_array_deallocate(",
        dynamic_array_task_thunk
    );
    auto duplicate_dynamic_array_task_cleanup = dynamic_array_task_result_ir.stdout_text.find(
        "call void @__orison_dynamic_array_deallocate(",
        dynamic_array_task_cleanup == std::string::npos ? 0 : dynamic_array_task_cleanup + 1
    );
    assert(dynamic_array_task_thunk != std::string::npos);
    assert(dynamic_array_task_store != std::string::npos);
    assert(dynamic_array_task_thunk_end != std::string::npos);
    assert(dynamic_array_task_await != std::string::npos);
    assert(dynamic_array_task_load != std::string::npos);
    assert(dynamic_array_task_handle_destroy != std::string::npos);
    assert(dynamic_array_task_cleanup != std::string::npos);
    assert(dynamic_array_task_store < dynamic_array_task_thunk_end);
    assert(
        dynamic_array_task_thunk_cleanup == std::string::npos ||
        dynamic_array_task_thunk_end < dynamic_array_task_thunk_cleanup
    );
    assert(dynamic_array_task_await < dynamic_array_task_load);
    assert(dynamic_array_task_load < dynamic_array_task_handle_destroy);
    assert(dynamic_array_task_handle_destroy < dynamic_array_task_cleanup);
    assert(duplicate_dynamic_array_task_cleanup == std::string::npos);
    auto dynamic_array_task_result = run_program(app, dynamic_array_task_result_path);
    assert(dynamic_array_task_result.exit_code == 0);
    assert(dynamic_array_task_result.stdout_text.empty());
    assert(dynamic_array_task_result.stderr_text.empty());

    auto dynamic_array_task_early_return_path = std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_dynamic_array_task_early_return_main.or";
    auto dynamic_array_task_early_return_ir = run_emit_llvm(app, dynamic_array_task_early_return_path);
    assert_success_with_stdout_contains(
        dynamic_array_task_early_return_ir,
        {
            "%pending.task.result = alloca { ptr, i64, i64 }",
            "br i1 0, label %guard.merge.2, label %guard.failure.2",
            "guard.failure.2:\n"
            "  %tmp2 = load { ptr, i64, i64 }, ptr %returned.addr\n"
            "  br label %scratch.dynamic_array_cleanup3.cleanup.entry",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%scratch.dynamic_array_cleanup3.cleanup.data, i64 4, "
            "i64 %scratch.dynamic_array_cleanup3.cleanup.capacity)\n"
            "  store { ptr, i64, i64 } zeroinitializer, ptr %scratch.addr\n"
            "  store { ptr, i64, i64 } %tmp2, ptr %result_storage",
            "guard.merge.2:\n"
            "  %tmp4 = load { ptr, i64, i64 }, ptr %returned.addr\n"
            "  br label %scratch.dynamic_array_cleanup5.cleanup.entry",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%scratch.dynamic_array_cleanup5.cleanup.data, i64 4, "
            "i64 %scratch.dynamic_array_cleanup5.cleanup.capacity)\n"
            "  store { ptr, i64, i64 } zeroinitializer, ptr %scratch.addr\n"
            "  store { ptr, i64, i64 } %tmp4, ptr %result_storage",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load { ptr, i64, i64 }, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%values.dynamic_array_cleanup4.cleanup.data, i64 4, "
            "i64 %values.dynamic_array_cleanup4.cleanup.capacity)",
        }
    );
    assert(
        dynamic_array_task_early_return_ir.stdout_text.find("%returned.dynamic_array_cleanup") ==
        std::string::npos
    );
    auto dynamic_array_task_guard_failure = dynamic_array_task_early_return_ir.stdout_text.find(
        "guard.failure.2:"
    );
    auto dynamic_array_task_failure_scratch_cleanup =
        dynamic_array_task_early_return_ir.stdout_text.find(
            "call void @__orison_dynamic_array_deallocate(",
            dynamic_array_task_guard_failure
        );
    auto dynamic_array_task_failure_result_store = dynamic_array_task_early_return_ir.stdout_text.find(
        "store { ptr, i64, i64 } %tmp2, ptr %result_storage",
        dynamic_array_task_failure_scratch_cleanup
    );
    auto dynamic_array_task_guard_merge = dynamic_array_task_early_return_ir.stdout_text.find(
        "guard.merge.2:",
        dynamic_array_task_failure_result_store
    );
    auto dynamic_array_task_merge_scratch_cleanup = dynamic_array_task_early_return_ir.stdout_text.find(
        "call void @__orison_dynamic_array_deallocate(",
        dynamic_array_task_guard_merge
    );
    auto dynamic_array_task_merge_result_store = dynamic_array_task_early_return_ir.stdout_text.find(
        "store { ptr, i64, i64 } %tmp4, ptr %result_storage",
        dynamic_array_task_merge_scratch_cleanup
    );
    assert(dynamic_array_task_guard_failure != std::string::npos);
    assert(dynamic_array_task_failure_scratch_cleanup != std::string::npos);
    assert(dynamic_array_task_failure_result_store != std::string::npos);
    assert(dynamic_array_task_guard_merge != std::string::npos);
    assert(dynamic_array_task_merge_scratch_cleanup != std::string::npos);
    assert(dynamic_array_task_merge_result_store != std::string::npos);
    assert(dynamic_array_task_guard_failure < dynamic_array_task_failure_scratch_cleanup);
    assert(dynamic_array_task_failure_scratch_cleanup < dynamic_array_task_failure_result_store);
    assert(dynamic_array_task_failure_result_store < dynamic_array_task_guard_merge);
    assert(dynamic_array_task_guard_merge < dynamic_array_task_merge_scratch_cleanup);
    assert(dynamic_array_task_merge_scratch_cleanup < dynamic_array_task_merge_result_store);
    auto dynamic_array_task_early_return = run_program(app, dynamic_array_task_early_return_path);
    assert(dynamic_array_task_early_return.exit_code == 0);
    assert(dynamic_array_task_early_return.stdout_text.empty());
    assert(dynamic_array_task_early_return.stderr_text.empty());

    auto dynamic_array_thread_result_path = std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_dynamic_array_thread_result_main.or";
    auto dynamic_array_thread_result_ir = run_emit_llvm(app, dynamic_array_thread_result_path);
    assert_success_with_stdout_contains(
        dynamic_array_thread_result_ir,
        {
            "%worker.thread.result = alloca { ptr, i64, i64 }",
            "define private void @__orison_thread_thunk.main",
            "store { ptr, i64, i64 } %tmp1, ptr %result_storage",
            "call void @__orison_thread_join(ptr %worker)\n"
            "  %tmp1 = load { ptr, i64, i64 }, ptr %worker.thread.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %worker)",
            "store { ptr, i64, i64 } %tmp1, ptr %values.addr",
            "%values.dynamic_array_index2.in_bounds = icmp ult i64 0, "
            "%values.dynamic_array_index2.length",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%values.dynamic_array_cleanup4.cleanup.data, i64 4, "
            "i64 %values.dynamic_array_cleanup4.cleanup.capacity)",
        }
    );
    auto dynamic_array_thread_thunk = dynamic_array_thread_result_ir.stdout_text.find(
        "define private void @__orison_thread_thunk.main"
    );
    auto dynamic_array_thread_store = dynamic_array_thread_result_ir.stdout_text.find(
        "store { ptr, i64, i64 } %tmp1, ptr %result_storage",
        dynamic_array_thread_thunk
    );
    auto dynamic_array_thread_thunk_end = dynamic_array_thread_result_ir.stdout_text.find(
        "\n}\n",
        dynamic_array_thread_store
    );
    auto dynamic_array_thread_join = dynamic_array_thread_result_ir.stdout_text.find(
        "call void @__orison_thread_join(ptr %worker)"
    );
    auto dynamic_array_thread_load = dynamic_array_thread_result_ir.stdout_text.find(
        "%tmp1 = load { ptr, i64, i64 }, ptr %worker.thread.result",
        dynamic_array_thread_join
    );
    auto dynamic_array_thread_handle_destroy = dynamic_array_thread_result_ir.stdout_text.find(
        "call void @__orison_concurrency_handle_destroy(ptr %worker)",
        dynamic_array_thread_load
    );
    auto dynamic_array_thread_cleanup = dynamic_array_thread_result_ir.stdout_text.find(
        "call void @__orison_dynamic_array_deallocate(",
        dynamic_array_thread_handle_destroy
    );
    auto dynamic_array_thread_thunk_cleanup = dynamic_array_thread_result_ir.stdout_text.find(
        "call void @__orison_dynamic_array_deallocate(",
        dynamic_array_thread_thunk
    );
    auto duplicate_dynamic_array_thread_cleanup = dynamic_array_thread_result_ir.stdout_text.find(
        "call void @__orison_dynamic_array_deallocate(",
        dynamic_array_thread_cleanup == std::string::npos ? 0 : dynamic_array_thread_cleanup + 1
    );
    assert(dynamic_array_thread_thunk != std::string::npos);
    assert(dynamic_array_thread_store != std::string::npos);
    assert(dynamic_array_thread_thunk_end != std::string::npos);
    assert(dynamic_array_thread_join != std::string::npos);
    assert(dynamic_array_thread_load != std::string::npos);
    assert(dynamic_array_thread_handle_destroy != std::string::npos);
    assert(dynamic_array_thread_cleanup != std::string::npos);
    assert(dynamic_array_thread_store < dynamic_array_thread_thunk_end);
    assert(
        dynamic_array_thread_thunk_cleanup == std::string::npos ||
        dynamic_array_thread_thunk_end < dynamic_array_thread_thunk_cleanup
    );
    assert(dynamic_array_thread_join < dynamic_array_thread_load);
    assert(dynamic_array_thread_load < dynamic_array_thread_handle_destroy);
    assert(dynamic_array_thread_handle_destroy < dynamic_array_thread_cleanup);
    assert(duplicate_dynamic_array_thread_cleanup == std::string::npos);
    auto dynamic_array_thread_result = run_program(app, dynamic_array_thread_result_path);
    assert(dynamic_array_thread_result.exit_code == 0);
    assert(dynamic_array_thread_result.stdout_text.empty());
    assert(dynamic_array_thread_result.stderr_text.empty());

    auto dynamic_array_thread_early_return_path = std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_dynamic_array_thread_early_return_main.or";
    auto dynamic_array_thread_early_return_ir = run_emit_llvm(app, dynamic_array_thread_early_return_path);
    assert_success_with_stdout_contains(
        dynamic_array_thread_early_return_ir,
        {
            "%worker.thread.result = alloca { ptr, i64, i64 }",
            "br i1 0, label %guard.merge.2, label %guard.failure.2",
            "guard.failure.2:\n"
            "  %tmp2 = load { ptr, i64, i64 }, ptr %returned.addr\n"
            "  br label %scratch.dynamic_array_cleanup3.cleanup.entry",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%scratch.dynamic_array_cleanup3.cleanup.data, i64 4, "
            "i64 %scratch.dynamic_array_cleanup3.cleanup.capacity)\n"
            "  store { ptr, i64, i64 } zeroinitializer, ptr %scratch.addr\n"
            "  store { ptr, i64, i64 } %tmp2, ptr %result_storage",
            "guard.merge.2:\n"
            "  %tmp4 = load { ptr, i64, i64 }, ptr %returned.addr\n"
            "  br label %scratch.dynamic_array_cleanup5.cleanup.entry",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%scratch.dynamic_array_cleanup5.cleanup.data, i64 4, "
            "i64 %scratch.dynamic_array_cleanup5.cleanup.capacity)\n"
            "  store { ptr, i64, i64 } zeroinitializer, ptr %scratch.addr\n"
            "  store { ptr, i64, i64 } %tmp4, ptr %result_storage",
            "call void @__orison_thread_join(ptr %worker)\n"
            "  %tmp1 = load { ptr, i64, i64 }, ptr %worker.thread.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %worker)",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%values.dynamic_array_cleanup4.cleanup.data, i64 4, "
            "i64 %values.dynamic_array_cleanup4.cleanup.capacity)",
        }
    );
    assert(
        dynamic_array_thread_early_return_ir.stdout_text.find("%returned.dynamic_array_cleanup") ==
        std::string::npos
    );
    auto dynamic_array_thread_guard_failure = dynamic_array_thread_early_return_ir.stdout_text.find(
        "guard.failure.2:"
    );
    auto dynamic_array_thread_failure_scratch_cleanup =
        dynamic_array_thread_early_return_ir.stdout_text.find(
            "call void @__orison_dynamic_array_deallocate(",
            dynamic_array_thread_guard_failure
        );
    auto dynamic_array_thread_failure_result_store =
        dynamic_array_thread_early_return_ir.stdout_text.find(
            "store { ptr, i64, i64 } %tmp2, ptr %result_storage",
            dynamic_array_thread_failure_scratch_cleanup
        );
    auto dynamic_array_thread_guard_merge = dynamic_array_thread_early_return_ir.stdout_text.find(
        "guard.merge.2:",
        dynamic_array_thread_failure_result_store
    );
    auto dynamic_array_thread_merge_scratch_cleanup =
        dynamic_array_thread_early_return_ir.stdout_text.find(
            "call void @__orison_dynamic_array_deallocate(",
            dynamic_array_thread_guard_merge
        );
    auto dynamic_array_thread_merge_result_store = dynamic_array_thread_early_return_ir.stdout_text.find(
        "store { ptr, i64, i64 } %tmp4, ptr %result_storage",
        dynamic_array_thread_merge_scratch_cleanup
    );
    assert(dynamic_array_thread_guard_failure != std::string::npos);
    assert(dynamic_array_thread_failure_scratch_cleanup != std::string::npos);
    assert(dynamic_array_thread_failure_result_store != std::string::npos);
    assert(dynamic_array_thread_guard_merge != std::string::npos);
    assert(dynamic_array_thread_merge_scratch_cleanup != std::string::npos);
    assert(dynamic_array_thread_merge_result_store != std::string::npos);
    assert(dynamic_array_thread_guard_failure < dynamic_array_thread_failure_scratch_cleanup);
    assert(dynamic_array_thread_failure_scratch_cleanup < dynamic_array_thread_failure_result_store);
    assert(dynamic_array_thread_failure_result_store < dynamic_array_thread_guard_merge);
    assert(dynamic_array_thread_guard_merge < dynamic_array_thread_merge_scratch_cleanup);
    assert(dynamic_array_thread_merge_scratch_cleanup < dynamic_array_thread_merge_result_store);
    auto dynamic_array_thread_early_return = run_program(app, dynamic_array_thread_early_return_path);
    assert(dynamic_array_thread_early_return.exit_code == 0);
    assert(dynamic_array_thread_early_return.stdout_text.empty());
    assert(dynamic_array_thread_early_return.stderr_text.empty());

    auto emit_thread_spawn_path = std::filesystem::temp_directory_path() / "emit_thread_spawn.or";
    write_fixture(
        emit_thread_spawn_path,
        "demo.emit",
        {
            "function launch(value: Int64) -> Int64",
            "    let worker = thread",
            "        value + 1",
            "",
            "    worker.join()",
        }
    );
    auto emit_thread_spawn = run_emit_llvm(app, emit_thread_spawn_path);
    assert_success_with_stdout_contains(
        emit_thread_spawn,
        {
            "declare ptr @__orison_thread_spawn(ptr, ptr, ptr, i64, ptr)",
            "declare void @__orison_thread_join(ptr)",
            "declare void @__orison_concurrency_spawn_failed()",
            "declare void @__orison_concurrency_handle_destroy(ptr)",
            "%worker.thread.env = alloca { i64 }",
            "store i64 %value, ptr %tmp",
            "%worker.thread.result = alloca i64",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.launch.3.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 8, ptr @__orison_thread_cleanup.launch.3.0)",
            "icmp eq ptr %worker, null",
            "call void @__orison_concurrency_spawn_failed()\n"
            "  unreachable\n"
            "worker.thread.spawn_ok.0:",
            "define private void @__orison_thread_thunk.launch.3.0(ptr %environment, ptr %result_storage)",
            "define private void @__orison_thread_cleanup.launch.3.0(ptr %environment)",
            "load i64, ptr %tmp0",
            "store i64 %tmp2, ptr %result_storage",
            "call void @__orison_thread_join(ptr %worker)",
            "load i64, ptr %worker.thread.result",
            "call void @__orison_concurrency_handle_destroy(ptr %worker)",
        }
    );

    auto direct_join_return_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "concurrency_direct_join_return_run.or";
    auto direct_join_return_ir = run_emit_llvm(app, direct_join_return_path);
    assert_success_with_stdout_contains(
        direct_join_return_ir,
        {
            "define i32 @joined(i32 %value)",
            "call void @__orison_thread_join(ptr %worker)",
            "load i32, ptr %worker.thread.result",
            "call void @__orison_concurrency_handle_destroy(ptr %worker)",
            "ret i32 %tmp",
        }
    );
    auto direct_join_function = direct_join_return_ir.stdout_text.find("define i32 @joined");
    auto direct_join_call = direct_join_return_ir.stdout_text.find(
        "call void @__orison_thread_join(ptr %worker)",
        direct_join_function
    );
    auto direct_join_load = direct_join_return_ir.stdout_text.find(
        "load i32, ptr %worker.thread.result",
        direct_join_call
    );
    auto direct_join_destroy = direct_join_return_ir.stdout_text.find(
        "call void @__orison_concurrency_handle_destroy(ptr %worker)",
        direct_join_load
    );
    auto direct_join_return = direct_join_return_ir.stdout_text.find(
        "ret i32 %tmp",
        direct_join_destroy
    );
    assert(direct_join_function != std::string::npos);
    assert(direct_join_call != std::string::npos);
    assert(direct_join_load != std::string::npos);
    assert(direct_join_destroy != std::string::npos);
    assert(direct_join_return != std::string::npos);
    assert(direct_join_call < direct_join_load);
    assert(direct_join_load < direct_join_destroy);
    assert(direct_join_destroy < direct_join_return);
    auto direct_join_return_run = run_program(app, direct_join_return_path);
    assert(direct_join_return_run.exit_code == 0);
    assert(direct_join_return_run.stdout_text.empty());
    assert(direct_join_return_run.stderr_text.empty());

    auto direct_float_join_return_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "concurrency_direct_float_join_return_run.or";
    auto direct_float_join_return_ir = run_emit_llvm(app, direct_float_join_return_path);
    assert_success_with_stdout_contains(
        direct_float_join_return_ir,
        {
            "define double @joined(double %value)",
            "%worker.thread.result = alloca double",
            ", ptr %worker.thread.result, i64 8, ptr ",
            "store double %tmp2, ptr %result_storage",
            "call void @__orison_thread_join(ptr %worker)",
            "load double, ptr %worker.thread.result",
            "call void @__orison_concurrency_handle_destroy(ptr %worker)",
            "ret double %tmp2",
            "call double @joined(double 2.5)",
            "fcmp oeq double %tmp0, 4.5",
        }
    );
    auto direct_float_join_function = direct_float_join_return_ir.stdout_text.find("define double @joined");
    auto direct_float_join_call = direct_float_join_return_ir.stdout_text.find(
        "call void @__orison_thread_join(ptr %worker)",
        direct_float_join_function
    );
    auto direct_float_join_load = direct_float_join_return_ir.stdout_text.find(
        "load double, ptr %worker.thread.result",
        direct_float_join_call
    );
    auto direct_float_join_destroy = direct_float_join_return_ir.stdout_text.find(
        "call void @__orison_concurrency_handle_destroy(ptr %worker)",
        direct_float_join_load
    );
    auto direct_float_join_return = direct_float_join_return_ir.stdout_text.find(
        "ret double %tmp2",
        direct_float_join_destroy
    );
    assert(direct_float_join_function != std::string::npos);
    assert(direct_float_join_call != std::string::npos);
    assert(direct_float_join_load != std::string::npos);
    assert(direct_float_join_destroy != std::string::npos);
    assert(direct_float_join_return != std::string::npos);
    assert(direct_float_join_call < direct_float_join_load);
    assert(direct_float_join_load < direct_float_join_destroy);
    assert(direct_float_join_destroy < direct_float_join_return);
    auto direct_float_join_return_run = run_program(app, direct_float_join_return_path);
    assert(direct_float_join_return_run.exit_code == 0);
    assert(direct_float_join_return_run.stdout_text.empty());
    assert(direct_float_join_return_run.stderr_text.empty());

    auto direct_record_join_return_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "concurrency_direct_record_join_return_run.or";
    auto direct_record_join_return_ir = run_emit_llvm(app, direct_record_join_return_path);
    assert_success_with_stdout_contains(
        direct_record_join_return_ir,
        {
            "%record.Pair = type { i32, i32 }",
            "define %record.Pair @joined(i32 %first)",
            "%worker.thread.result = alloca %record.Pair",
            ", ptr %worker.thread.result, i64 8, ptr ",
            "call void @__orison_thread_join(ptr %worker)",
            "load %record.Pair, ptr %worker.thread.result",
            "call void @__orison_concurrency_handle_destroy(ptr %worker)",
            "ret %record.Pair %tmp",
            "call %record.Pair @joined(i32 20)",
            "getelementptr %record.Pair, ptr %result.addr, i32 0, i32 0",
            "getelementptr %record.Pair, ptr %result.addr, i32 0, i32 1",
        }
    );
    auto direct_record_join_function = direct_record_join_return_ir.stdout_text.find(
        "define %record.Pair @joined"
    );
    auto direct_record_join_call = direct_record_join_return_ir.stdout_text.find(
        "call void @__orison_thread_join(ptr %worker)",
        direct_record_join_function
    );
    auto direct_record_join_load = direct_record_join_return_ir.stdout_text.find(
        "load %record.Pair, ptr %worker.thread.result",
        direct_record_join_call
    );
    auto direct_record_join_destroy = direct_record_join_return_ir.stdout_text.find(
        "call void @__orison_concurrency_handle_destroy(ptr %worker)",
        direct_record_join_load
    );
    auto direct_record_join_return = direct_record_join_return_ir.stdout_text.find(
        "ret %record.Pair %tmp",
        direct_record_join_destroy
    );
    assert(direct_record_join_function != std::string::npos);
    assert(direct_record_join_call != std::string::npos);
    assert(direct_record_join_load != std::string::npos);
    assert(direct_record_join_destroy != std::string::npos);
    assert(direct_record_join_return != std::string::npos);
    assert(direct_record_join_call < direct_record_join_load);
    assert(direct_record_join_load < direct_record_join_destroy);
    assert(direct_record_join_destroy < direct_record_join_return);
    auto direct_record_join_return_run = run_program(app, direct_record_join_return_path);
    assert(direct_record_join_return_run.exit_code == 0);
    assert(direct_record_join_return_run.stdout_text.empty());
    assert(direct_record_join_return_run.stderr_text.empty());

    auto direct_choice_join_return_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "concurrency_direct_choice_join_return_run.or";
    auto direct_choice_join_return_ir = run_emit_llvm(app, direct_choice_join_return_path);
    assert_success_with_stdout_contains(
        direct_choice_join_return_ir,
        {
            "define { i32, i32 } @joined_failure(i32 %code)",
            "define { i32, i32 } @joined_success(i32 %value)",
            "%worker.thread.result = alloca { i32, i32 }",
            ", ptr %worker.thread.result, i64 8, ptr ",
            "insertvalue { i32, i32 } undef, i32 0, 0",
            "insertvalue { i32, i32 } undef, i32 1, 0",
            "load { i32, i32 }, ptr %worker.thread.result",
            "ret { i32, i32 } %tmp",
            "switch i32 %tmp",
            "call { i32, i32 } @joined_failure(i32 7)",
            "call { i32, i32 } @joined_success(i32 42)",
        }
    );
    auto direct_choice_failure_function = direct_choice_join_return_ir.stdout_text.find(
        "define { i32, i32 } @joined_failure"
    );
    auto direct_choice_success_function = direct_choice_join_return_ir.stdout_text.find(
        "define { i32, i32 } @joined_success"
    );
    auto direct_choice_failure_join = direct_choice_join_return_ir.stdout_text.find(
        "call void @__orison_thread_join(ptr %worker)",
        direct_choice_failure_function
    );
    auto direct_choice_failure_load = direct_choice_join_return_ir.stdout_text.find(
        "load { i32, i32 }, ptr %worker.thread.result",
        direct_choice_failure_join
    );
    auto direct_choice_failure_destroy = direct_choice_join_return_ir.stdout_text.find(
        "call void @__orison_concurrency_handle_destroy(ptr %worker)",
        direct_choice_failure_load
    );
    auto direct_choice_failure_return = direct_choice_join_return_ir.stdout_text.find(
        "ret { i32, i32 } %tmp",
        direct_choice_failure_destroy
    );
    auto direct_choice_success_join = direct_choice_join_return_ir.stdout_text.find(
        "call void @__orison_thread_join(ptr %worker)",
        direct_choice_success_function
    );
    auto direct_choice_success_load = direct_choice_join_return_ir.stdout_text.find(
        "load { i32, i32 }, ptr %worker.thread.result",
        direct_choice_success_join
    );
    auto direct_choice_success_destroy = direct_choice_join_return_ir.stdout_text.find(
        "call void @__orison_concurrency_handle_destroy(ptr %worker)",
        direct_choice_success_load
    );
    auto direct_choice_success_return = direct_choice_join_return_ir.stdout_text.find(
        "ret { i32, i32 } %tmp",
        direct_choice_success_destroy
    );
    assert(direct_choice_failure_function != std::string::npos);
    assert(direct_choice_success_function != std::string::npos);
    assert(direct_choice_failure_join < direct_choice_failure_load);
    assert(direct_choice_failure_load < direct_choice_failure_destroy);
    assert(direct_choice_failure_destroy < direct_choice_failure_return);
    assert(direct_choice_failure_return < direct_choice_success_function);
    assert(direct_choice_success_join < direct_choice_success_load);
    assert(direct_choice_success_load < direct_choice_success_destroy);
    assert(direct_choice_success_destroy < direct_choice_success_return);
    auto direct_choice_join_return_run = run_program(app, direct_choice_join_return_path);
    assert(direct_choice_join_return_run.exit_code == 0);
    assert(direct_choice_join_return_run.stdout_text.empty());
    assert(direct_choice_join_return_run.stderr_text.empty());

    auto direct_array_join_return_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "concurrency_direct_array_join_return_run.or";
    auto direct_array_join_return_ir = run_emit_llvm(app, direct_array_join_return_path);
    assert_success_with_stdout_contains(
        direct_array_join_return_ir,
        {
            "define [2 x i32] @joined(i32 %first)",
            "%worker.thread.result = alloca [2 x i32]",
            ", ptr %worker.thread.result, i64 8, ptr ",
            "store [2 x i32] %tmp4, ptr %result_storage",
            "call void @__orison_thread_join(ptr %worker)",
            "load [2 x i32], ptr %worker.thread.result",
            "call void @__orison_concurrency_handle_destroy(ptr %worker)",
            "ret [2 x i32] %tmp2",
            "call [2 x i32] @joined(i32 20)",
            "getelementptr [2 x i32], ptr %result.addr, i64 0, i64 0",
            "getelementptr [2 x i32], ptr %result.addr, i64 0, i64 1",
        }
    );
    auto direct_array_join_function = direct_array_join_return_ir.stdout_text.find(
        "define [2 x i32] @joined"
    );
    auto direct_array_join_call = direct_array_join_return_ir.stdout_text.find(
        "call void @__orison_thread_join(ptr %worker)",
        direct_array_join_function
    );
    auto direct_array_join_load = direct_array_join_return_ir.stdout_text.find(
        "load [2 x i32], ptr %worker.thread.result",
        direct_array_join_call
    );
    auto direct_array_join_destroy = direct_array_join_return_ir.stdout_text.find(
        "call void @__orison_concurrency_handle_destroy(ptr %worker)",
        direct_array_join_load
    );
    auto direct_array_join_return = direct_array_join_return_ir.stdout_text.find(
        "ret [2 x i32] %tmp2",
        direct_array_join_destroy
    );
    assert(direct_array_join_function != std::string::npos);
    assert(direct_array_join_call != std::string::npos);
    assert(direct_array_join_load != std::string::npos);
    assert(direct_array_join_destroy != std::string::npos);
    assert(direct_array_join_return != std::string::npos);
    assert(direct_array_join_call < direct_array_join_load);
    assert(direct_array_join_load < direct_array_join_destroy);
    assert(direct_array_join_destroy < direct_array_join_return);
    auto direct_array_join_return_run = run_program(app, direct_array_join_return_path);
    assert(direct_array_join_return_run.exit_code == 0);
    assert(direct_array_join_return_run.stdout_text.empty());
    assert(direct_array_join_return_run.stderr_text.empty());

    auto emit_thread_abandoned_path = std::filesystem::temp_directory_path() / "emit_thread_abandoned.or";
    write_fixture(
        emit_thread_abandoned_path,
        "demo.emit",
        {
            "function launch(value: Int64) -> Int64",
            "    let worker = thread",
            "        value + 1",
            "",
            "    0",
        }
    );
    auto emit_thread_abandoned = run_emit_llvm(app, emit_thread_abandoned_path);
    assert_success_with_stdout_contains(
        emit_thread_abandoned,
        {
            "declare ptr @__orison_thread_spawn(ptr, ptr, ptr, i64, ptr)",
            "declare void @__orison_concurrency_handle_destroy(ptr)",
            "declare void @__orison_concurrency_spawn_failed()",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.launch.3.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 8, ptr @__orison_thread_cleanup.launch.3.0)",
            "define private void @__orison_thread_cleanup.launch.3.0(ptr %environment)",
            "icmp eq ptr %worker, null",
            "call void @__orison_concurrency_spawn_failed()\n"
            "  unreachable\n"
            "worker.thread.spawn_ok.0:",
            "call void @__orison_concurrency_handle_destroy(ptr %worker)\n"
            "  ret i64 0",
        }
    );
    assert(emit_thread_abandoned.stdout_text.find("declare void @__orison_thread_join(ptr)") == std::string::npos);

    auto emit_task_spawn_path = std::filesystem::temp_directory_path() / "emit_task_spawn.or";
    write_fixture(
        emit_task_spawn_path,
        "demo.emit",
        {
            "async function launch(value: Int64) -> Int64",
            "    let pending = task",
            "        value + 1",
            "",
            "    await pending",
        }
    );
    auto emit_task_spawn = run_emit_llvm(app, emit_task_spawn_path);
    assert_success_with_stdout_contains(
        emit_task_spawn,
        {
            "declare ptr @__orison_task_spawn(ptr, ptr, ptr, i64, ptr)",
            "declare void @__orison_concurrency_spawn_failed()",
            "declare void @__orison_task_await(ptr)",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.launch.3.0, ptr %pending.task.env, ptr %pending.task.result, i64 8, ptr @__orison_task_cleanup.launch.3.0)",
            "define private void @__orison_task_cleanup.launch.3.0(ptr %environment)",
            "icmp eq ptr %pending, null",
            "call void @__orison_concurrency_spawn_failed()\n"
            "  unreachable\n"
            "pending.task.spawn_ok.0:",
            "call void @__orison_task_await(ptr %pending)",
            "load i64, ptr %pending.task.result",
            "call void @__orison_concurrency_handle_destroy(ptr %pending)",
        }
    );

    auto direct_task_await_return_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "concurrency_direct_task_await_return_run.or";
    auto direct_task_await_return_ir = run_emit_llvm(app, direct_task_await_return_path);
    assert_success_with_stdout_contains(
        direct_task_await_return_ir,
        {
            "define i32 @awaited(i32 %value)",
            "%pending.task.result = alloca i32",
            ", ptr %pending.task.result, i64 4, ptr ",
            "store i32 %tmp2, ptr %result_storage",
            "call void @__orison_task_await(ptr %pending)",
            "load i32, ptr %pending.task.result",
            "call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "ret i32 %tmp2",
            "call i32 @awaited(i32 41)",
        }
    );
    auto direct_task_await_function = direct_task_await_return_ir.stdout_text.find(
        "define i32 @awaited"
    );
    auto direct_task_await_call = direct_task_await_return_ir.stdout_text.find(
        "call void @__orison_task_await(ptr %pending)",
        direct_task_await_function
    );
    auto direct_task_await_load = direct_task_await_return_ir.stdout_text.find(
        "load i32, ptr %pending.task.result",
        direct_task_await_call
    );
    auto direct_task_await_destroy = direct_task_await_return_ir.stdout_text.find(
        "call void @__orison_concurrency_handle_destroy(ptr %pending)",
        direct_task_await_load
    );
    auto direct_task_await_return = direct_task_await_return_ir.stdout_text.find(
        "ret i32 %tmp2",
        direct_task_await_destroy
    );
    assert(direct_task_await_function != std::string::npos);
    assert(direct_task_await_call != std::string::npos);
    assert(direct_task_await_load != std::string::npos);
    assert(direct_task_await_destroy != std::string::npos);
    assert(direct_task_await_return != std::string::npos);
    assert(direct_task_await_call < direct_task_await_load);
    assert(direct_task_await_load < direct_task_await_destroy);
    assert(direct_task_await_destroy < direct_task_await_return);
    auto direct_task_await_return_run = run_program(app, direct_task_await_return_path);
    assert(direct_task_await_return_run.exit_code == 0);
    assert(direct_task_await_return_run.stdout_text.empty());
    assert(direct_task_await_return_run.stderr_text.empty());

    auto direct_float_task_await_return_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "concurrency_direct_float_task_await_return_run.or";
    auto direct_float_task_await_return_ir = run_emit_llvm(app, direct_float_task_await_return_path);
    assert_success_with_stdout_contains(
        direct_float_task_await_return_ir,
        {
            "define float @awaited(float %value)",
            "%pending.task.result = alloca float",
            ", ptr %pending.task.result, i64 4, ptr ",
            "store float %tmp2, ptr %result_storage",
            "call void @__orison_task_await(ptr %pending)",
            "load float, ptr %pending.task.result",
            "call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "ret float %tmp2",
            "call float @awaited(float 1.5)",
            "fcmp oeq float %tmp0, 2.75",
        }
    );
    auto direct_float_task_await_function = direct_float_task_await_return_ir.stdout_text.find(
        "define float @awaited"
    );
    auto direct_float_task_await_call = direct_float_task_await_return_ir.stdout_text.find(
        "call void @__orison_task_await(ptr %pending)",
        direct_float_task_await_function
    );
    auto direct_float_task_await_load = direct_float_task_await_return_ir.stdout_text.find(
        "load float, ptr %pending.task.result",
        direct_float_task_await_call
    );
    auto direct_float_task_await_destroy = direct_float_task_await_return_ir.stdout_text.find(
        "call void @__orison_concurrency_handle_destroy(ptr %pending)",
        direct_float_task_await_load
    );
    auto direct_float_task_await_return = direct_float_task_await_return_ir.stdout_text.find(
        "ret float %tmp2",
        direct_float_task_await_destroy
    );
    assert(direct_float_task_await_function != std::string::npos);
    assert(direct_float_task_await_call != std::string::npos);
    assert(direct_float_task_await_load != std::string::npos);
    assert(direct_float_task_await_destroy != std::string::npos);
    assert(direct_float_task_await_return != std::string::npos);
    assert(direct_float_task_await_call < direct_float_task_await_load);
    assert(direct_float_task_await_load < direct_float_task_await_destroy);
    assert(direct_float_task_await_destroy < direct_float_task_await_return);
    auto direct_float_task_await_return_run = run_program(app, direct_float_task_await_return_path);
    assert(direct_float_task_await_return_run.exit_code == 0);
    assert(direct_float_task_await_return_run.stdout_text.empty());
    assert(direct_float_task_await_return_run.stderr_text.empty());

    auto direct_record_task_await_return_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "concurrency_direct_record_task_await_return_run.or";
    auto direct_record_task_await_return_ir = run_emit_llvm(app, direct_record_task_await_return_path);
    assert_success_with_stdout_contains(
        direct_record_task_await_return_ir,
        {
            "%record.Pair = type { i32, i32 }",
            "define %record.Pair @awaited(i32 %first)",
            "%pending.task.result = alloca %record.Pair",
            ", ptr %pending.task.result, i64 8, ptr ",
            "store %record.Pair %tmp4, ptr %result_storage",
            "call void @__orison_task_await(ptr %pending)",
            "load %record.Pair, ptr %pending.task.result",
            "call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "ret %record.Pair %tmp2",
            "call %record.Pair @awaited(i32 20)",
            "getelementptr %record.Pair, ptr %result.addr, i32 0, i32 0",
            "getelementptr %record.Pair, ptr %result.addr, i32 0, i32 1",
        }
    );
    auto direct_record_task_await_function = direct_record_task_await_return_ir.stdout_text.find(
        "define %record.Pair @awaited"
    );
    auto direct_record_task_await_call = direct_record_task_await_return_ir.stdout_text.find(
        "call void @__orison_task_await(ptr %pending)",
        direct_record_task_await_function
    );
    auto direct_record_task_await_load = direct_record_task_await_return_ir.stdout_text.find(
        "load %record.Pair, ptr %pending.task.result",
        direct_record_task_await_call
    );
    auto direct_record_task_await_destroy = direct_record_task_await_return_ir.stdout_text.find(
        "call void @__orison_concurrency_handle_destroy(ptr %pending)",
        direct_record_task_await_load
    );
    auto direct_record_task_await_return = direct_record_task_await_return_ir.stdout_text.find(
        "ret %record.Pair %tmp2",
        direct_record_task_await_destroy
    );
    assert(direct_record_task_await_function != std::string::npos);
    assert(direct_record_task_await_call != std::string::npos);
    assert(direct_record_task_await_load != std::string::npos);
    assert(direct_record_task_await_destroy != std::string::npos);
    assert(direct_record_task_await_return != std::string::npos);
    assert(direct_record_task_await_call < direct_record_task_await_load);
    assert(direct_record_task_await_load < direct_record_task_await_destroy);
    assert(direct_record_task_await_destroy < direct_record_task_await_return);
    auto direct_record_task_await_return_run = run_program(app, direct_record_task_await_return_path);
    assert(direct_record_task_await_return_run.exit_code == 0);
    assert(direct_record_task_await_return_run.stdout_text.empty());
    assert(direct_record_task_await_return_run.stderr_text.empty());

    auto direct_choice_task_await_return_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "concurrency_direct_choice_task_await_return_run.or";
    auto direct_choice_task_await_return_ir = run_emit_llvm(app, direct_choice_task_await_return_path);
    assert_success_with_stdout_contains(
        direct_choice_task_await_return_ir,
        {
            "define { i32, i32 } @awaited_failure(i32 %code)",
            "define { i32, i32 } @awaited_success(i32 %value)",
            "%pending.task.result = alloca { i32, i32 }",
            ", ptr %pending.task.result, i64 8, ptr ",
            "insertvalue { i32, i32 } undef, i32 0, 0",
            "insertvalue { i32, i32 } undef, i32 1, 0",
            "load { i32, i32 }, ptr %pending.task.result",
            "ret { i32, i32 } %tmp2",
            "switch i32 %tmp0",
            "call { i32, i32 } @awaited_failure(i32 7)",
            "call { i32, i32 } @awaited_success(i32 42)",
        }
    );
    auto direct_choice_task_failure_function = direct_choice_task_await_return_ir.stdout_text.find(
        "define { i32, i32 } @awaited_failure"
    );
    auto direct_choice_task_success_function = direct_choice_task_await_return_ir.stdout_text.find(
        "define { i32, i32 } @awaited_success"
    );
    auto direct_choice_task_failure_await = direct_choice_task_await_return_ir.stdout_text.find(
        "call void @__orison_task_await(ptr %pending)",
        direct_choice_task_failure_function
    );
    auto direct_choice_task_failure_load = direct_choice_task_await_return_ir.stdout_text.find(
        "load { i32, i32 }, ptr %pending.task.result",
        direct_choice_task_failure_await
    );
    auto direct_choice_task_failure_destroy = direct_choice_task_await_return_ir.stdout_text.find(
        "call void @__orison_concurrency_handle_destroy(ptr %pending)",
        direct_choice_task_failure_load
    );
    auto direct_choice_task_failure_return = direct_choice_task_await_return_ir.stdout_text.find(
        "ret { i32, i32 } %tmp2",
        direct_choice_task_failure_destroy
    );
    auto direct_choice_task_success_await = direct_choice_task_await_return_ir.stdout_text.find(
        "call void @__orison_task_await(ptr %pending)",
        direct_choice_task_success_function
    );
    auto direct_choice_task_success_load = direct_choice_task_await_return_ir.stdout_text.find(
        "load { i32, i32 }, ptr %pending.task.result",
        direct_choice_task_success_await
    );
    auto direct_choice_task_success_destroy = direct_choice_task_await_return_ir.stdout_text.find(
        "call void @__orison_concurrency_handle_destroy(ptr %pending)",
        direct_choice_task_success_load
    );
    auto direct_choice_task_success_return = direct_choice_task_await_return_ir.stdout_text.find(
        "ret { i32, i32 } %tmp2",
        direct_choice_task_success_destroy
    );
    assert(direct_choice_task_failure_function != std::string::npos);
    assert(direct_choice_task_success_function != std::string::npos);
    assert(direct_choice_task_failure_await < direct_choice_task_failure_load);
    assert(direct_choice_task_failure_load < direct_choice_task_failure_destroy);
    assert(direct_choice_task_failure_destroy < direct_choice_task_failure_return);
    assert(direct_choice_task_failure_return < direct_choice_task_success_function);
    assert(direct_choice_task_success_await < direct_choice_task_success_load);
    assert(direct_choice_task_success_load < direct_choice_task_success_destroy);
    assert(direct_choice_task_success_destroy < direct_choice_task_success_return);
    auto direct_choice_task_await_return_run = run_program(app, direct_choice_task_await_return_path);
    assert(direct_choice_task_await_return_run.exit_code == 0);
    assert(direct_choice_task_await_return_run.stdout_text.empty());
    assert(direct_choice_task_await_return_run.stderr_text.empty());

    auto direct_array_task_await_return_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "concurrency_direct_array_task_await_return_run.or";
    auto direct_array_task_await_return_ir = run_emit_llvm(app, direct_array_task_await_return_path);
    assert_success_with_stdout_contains(
        direct_array_task_await_return_ir,
        {
            "define [2 x i32] @awaited(i32 %first)",
            "%pending.task.result = alloca [2 x i32]",
            ", ptr %pending.task.result, i64 8, ptr ",
            "store [2 x i32] %tmp4, ptr %result_storage",
            "call void @__orison_task_await(ptr %pending)",
            "load [2 x i32], ptr %pending.task.result",
            "call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "ret [2 x i32] %tmp2",
            "call [2 x i32] @awaited(i32 20)",
            "getelementptr [2 x i32], ptr %result.addr, i64 0, i64 0",
            "getelementptr [2 x i32], ptr %result.addr, i64 0, i64 1",
        }
    );
    auto direct_array_task_await_function = direct_array_task_await_return_ir.stdout_text.find(
        "define [2 x i32] @awaited"
    );
    auto direct_array_task_await_call = direct_array_task_await_return_ir.stdout_text.find(
        "call void @__orison_task_await(ptr %pending)",
        direct_array_task_await_function
    );
    auto direct_array_task_await_load = direct_array_task_await_return_ir.stdout_text.find(
        "load [2 x i32], ptr %pending.task.result",
        direct_array_task_await_call
    );
    auto direct_array_task_await_destroy = direct_array_task_await_return_ir.stdout_text.find(
        "call void @__orison_concurrency_handle_destroy(ptr %pending)",
        direct_array_task_await_load
    );
    auto direct_array_task_await_return = direct_array_task_await_return_ir.stdout_text.find(
        "ret [2 x i32] %tmp2",
        direct_array_task_await_destroy
    );
    assert(direct_array_task_await_function != std::string::npos);
    assert(direct_array_task_await_call != std::string::npos);
    assert(direct_array_task_await_load != std::string::npos);
    assert(direct_array_task_await_destroy != std::string::npos);
    assert(direct_array_task_await_return != std::string::npos);
    assert(direct_array_task_await_call < direct_array_task_await_load);
    assert(direct_array_task_await_load < direct_array_task_await_destroy);
    assert(direct_array_task_await_destroy < direct_array_task_await_return);
    auto direct_array_task_await_return_run = run_program(app, direct_array_task_await_return_path);
    assert(direct_array_task_await_return_run.exit_code == 0);
    assert(direct_array_task_await_return_run.stdout_text.empty());
    assert(direct_array_task_await_return_run.stderr_text.empty());

    auto record_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_record_task_main.or";
    auto record_task_ir = run_emit_llvm(app, record_task_path);
    assert_success_with_stdout_contains(
        record_task_ir,
        {
            "%pending.task.env = alloca { i32 }",
            "store i32 %first, ptr %tmp0",
            "%pending.task.result = alloca %record.Pair",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.13.0, ptr %pending.task.env, ptr %pending.task.result, i64 8, ptr @__orison_task_cleanup.main.13.0)",
            "define private void @__orison_task_thunk.main.13.0(ptr %environment, ptr %result_storage)",
            "%tmp1 = load i32, ptr %tmp0",
            "store %record.Pair %tmp3, ptr %result_storage",
            "load %record.Pair, ptr %pending.task.result",
        }
    );
    auto record_task = run_program(app, record_task_path);
    assert(record_task.exit_code == 0);
    assert(record_task.stdout_text.empty());
    assert(record_task.stderr_text.empty());

    auto record_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_record_thread_main.or";
    auto record_thread_ir = run_emit_llvm(app, record_thread_path);
    assert_success_with_stdout_contains(
        record_thread_ir,
        {
            "%worker.thread.env = alloca { i32 }",
            "store i32 %first, ptr %tmp0",
            "%worker.thread.result = alloca %record.Pair",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.13.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 8, ptr @__orison_thread_cleanup.main.13.0)",
            "define private void @__orison_thread_thunk.main.13.0(ptr %environment, ptr %result_storage)",
            "%tmp1 = load i32, ptr %tmp0",
            "store %record.Pair %tmp3, ptr %result_storage",
            "load %record.Pair, ptr %worker.thread.result",
        }
    );
    auto record_thread = run_program(app, record_thread_path);
    assert(record_thread.exit_code == 0);
    assert(record_thread.stdout_text.empty());
    assert(record_thread.stderr_text.empty());

    auto choice_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_choice_task_main.or";
    auto choice_task_ir = run_emit_llvm(app, choice_task_path);
    assert_success_with_stdout_contains(
        choice_task_ir,
        {
            "%pending.task.env = alloca { i32 }",
            "store i32 %expected, ptr %tmp0",
            "%pending.task.result = alloca { i32, i32 }",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.13.0, ptr %pending.task.env, ptr %pending.task.result, i64 8, ptr @__orison_task_cleanup.main.13.0)",
            "define private void @__orison_task_thunk.main.13.0(ptr %environment, ptr %result_storage)",
            "%tmp1 = load i32, ptr %tmp0",
            "%tmp2 = insertvalue { i32, i32 } undef, i32 1, 0",
            "%tmp3 = insertvalue { i32, i32 } %tmp2, i32 %tmp1, 1",
            "store { i32, i32 } %tmp3, ptr %result_storage",
            "load { i32, i32 }, ptr %pending.task.result",
            "extractvalue { i32, i32 } %tmp2, 0",
            "extractvalue { i32, i32 } %tmp2, 1",
        }
    );
    auto choice_task = run_program(app, choice_task_path);
    assert(choice_task.exit_code == 0);
    assert(choice_task.stdout_text.empty());
    assert(choice_task.stderr_text.empty());

    auto choice_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_choice_thread_main.or";
    auto choice_thread_ir = run_emit_llvm(app, choice_thread_path);
    assert_success_with_stdout_contains(
        choice_thread_ir,
        {
            "%worker.thread.env = alloca { i32 }",
            "store i32 %expected, ptr %tmp0",
            "%worker.thread.result = alloca { i32, i32 }",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.13.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 8, ptr @__orison_thread_cleanup.main.13.0)",
            "define private void @__orison_thread_thunk.main.13.0(ptr %environment, ptr %result_storage)",
            "%tmp1 = load i32, ptr %tmp0",
            "%tmp2 = insertvalue { i32, i32 } undef, i32 1, 0",
            "%tmp3 = insertvalue { i32, i32 } %tmp2, i32 %tmp1, 1",
            "store { i32, i32 } %tmp3, ptr %result_storage",
            "load { i32, i32 }, ptr %worker.thread.result",
            "extractvalue { i32, i32 } %tmp2, 0",
            "extractvalue { i32, i32 } %tmp2, 1",
        }
    );
    auto choice_thread = run_program(app, choice_thread_path);
    assert(choice_thread.exit_code == 0);
    assert(choice_thread.stdout_text.empty());
    assert(choice_thread.stderr_text.empty());

    auto choice_dynamic_array_results_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "concurrency_choice_dynamic_array_payload_results_run.or";
    auto choice_dynamic_array_results_ir = run_emit_llvm(app, choice_dynamic_array_results_path);
    assert_success_with_stdout_contains(
        choice_dynamic_array_results_ir,
        {
            "define void @__orison_owned_cleanup.Buffered."
            "tests.concurrency_choice_dynamic_array_payload_results(ptr %value)",
            "%Buffered.drop.Ready.is_active = icmp eq i32 %Buffered.drop.tag, 0",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%Buffered.drop.Ready.values.cleanup.data, i64 4, "
            "i64 %Buffered.drop.Ready.values.cleanup.capacity)",
            "define i32 @consume({ i32, { ptr, i64, i64 } } %buffer)",
            "switch i32 %tmp0, label %switch.unreachable.0",
            "%values.dynamic_array_index2.in_bounds = icmp ult i64 0, "
            "%values.dynamic_array_index2.length",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%values.dynamic_array_cleanup3.cleanup.data, i64 4, "
            "i64 %values.dynamic_array_cleanup3.cleanup.capacity)",
            "%pending.task.result = alloca { i32, { ptr, i64, i64 } }",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.21.0, "
            "ptr %pending.task.env, ptr %pending.task.result, i64 32, ptr null)",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load { i32, { ptr, i64, i64 } }, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "%tmp2 = call i32 @consume({ i32, { ptr, i64, i64 } } %tmp1)",
            "%worker.thread.result = alloca { i32, { ptr, i64, i64 } }",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.29.1, "
            "ptr %worker.thread.env, ptr %worker.thread.result, i64 32, ptr null)",
            "call void @__orison_thread_join(ptr %worker)\n"
            "  %tmp4 = load { i32, { ptr, i64, i64 } }, ptr %worker.thread.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %worker)",
            "%tmp5 = call i32 @consume({ i32, { ptr, i64, i64 } } %tmp4)",
            "store i32 17, ptr %values.dynamic_array_append0.element.addr",
            "store i32 19, ptr %values.dynamic_array_append0.element.addr",
            "store { i32, { ptr, i64, i64 } } %tmp3, ptr %result_storage",
        }
    );
    auto const& choice_dynamic_array_ir = choice_dynamic_array_results_ir.stdout_text;
    auto choice_dynamic_array_task_thunk = choice_dynamic_array_ir.find(
        "define private void @__orison_task_thunk.main.21.0"
    );
    auto choice_dynamic_array_thread_thunk = choice_dynamic_array_ir.find(
        "define private void @__orison_thread_thunk.main.29.1"
    );
    auto choice_dynamic_array_task_store = choice_dynamic_array_ir.find(
        "store { i32, { ptr, i64, i64 } } %tmp3, ptr %result_storage",
        choice_dynamic_array_task_thunk
    );
    auto choice_dynamic_array_thread_store = choice_dynamic_array_ir.find(
        "store { i32, { ptr, i64, i64 } } %tmp3, ptr %result_storage",
        choice_dynamic_array_thread_thunk
    );
    auto choice_dynamic_array_task_cleanup = choice_dynamic_array_ir.find(
        "%values.dynamic_array_cleanup",
        choice_dynamic_array_task_thunk
    );
    assert(choice_dynamic_array_task_thunk != std::string::npos);
    assert(choice_dynamic_array_thread_thunk != std::string::npos);
    assert(choice_dynamic_array_task_store != std::string::npos);
    assert(choice_dynamic_array_thread_store != std::string::npos);
    assert(choice_dynamic_array_task_thunk < choice_dynamic_array_task_store);
    assert(choice_dynamic_array_task_store < choice_dynamic_array_thread_thunk);
    assert(choice_dynamic_array_thread_thunk < choice_dynamic_array_thread_store);
    assert(choice_dynamic_array_task_cleanup == std::string::npos);
    auto choice_dynamic_array_results_run = run_program(app, choice_dynamic_array_results_path);
    assert(choice_dynamic_array_results_run.exit_code == 0);
    assert(choice_dynamic_array_results_run.stdout_text.empty());
    assert(choice_dynamic_array_results_run.stderr_text.empty());

    auto abandoned_choice_results_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" /
        "concurrency_abandoned_choice_dynamic_array_payload_results_run.or";
    auto abandoned_choice_results_ir = run_emit_llvm(app, abandoned_choice_results_path);
    assert_success_with_stdout_contains(
        abandoned_choice_results_ir,
        {
            "define void @__orison_owned_cleanup.Buffered."
            "tests.concurrency_abandoned_choice_dynamic_array_payload_results(ptr %value)",
            "%Buffered.drop.Ready.is_active = icmp eq i32 %Buffered.drop.tag, 0",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%Buffered.drop.Ready.values.cleanup.data, i64 4, "
            "i64 %Buffered.drop.Ready.values.cleanup.capacity)",
            "%ready_task.task.result = alloca { i32, { ptr, i64, i64 } }",
            "%empty_task.task.result = alloca { i32, { ptr, i64, i64 } }",
            "%ready_thread.thread.result = alloca { i32, { ptr, i64, i64 } }",
            "%empty_thread.thread.result = alloca { i32, { ptr, i64, i64 } }",
            "call void @__orison_thread_join(ptr %ready_thread)\n"
            "  call void @__orison_owned_cleanup.Buffered."
            "tests.concurrency_abandoned_choice_dynamic_array_payload_results"
            "(ptr %ready_thread.thread.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %ready_thread)",
            "call void @__orison_thread_join(ptr %empty_thread)\n"
            "  call void @__orison_owned_cleanup.Buffered."
            "tests.concurrency_abandoned_choice_dynamic_array_payload_results"
            "(ptr %empty_thread.thread.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %empty_thread)",
            "call void @__orison_task_await(ptr %ready_task)\n"
            "  call void @__orison_owned_cleanup.Buffered."
            "tests.concurrency_abandoned_choice_dynamic_array_payload_results"
            "(ptr %ready_task.task.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %ready_task)",
            "call void @__orison_task_await(ptr %empty_task)\n"
            "  call void @__orison_owned_cleanup.Buffered."
            "tests.concurrency_abandoned_choice_dynamic_array_payload_results"
            "(ptr %empty_task.task.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %empty_task)",
        }
    );
    auto abandoned_choice_results_run = run_program(app, abandoned_choice_results_path);
    assert(abandoned_choice_results_run.exit_code == 0);
    assert(abandoned_choice_results_run.stdout_text.empty());
    assert(abandoned_choice_results_run.stderr_text.empty());

    auto abandoned_record_results_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "concurrency_abandoned_owned_record_results_run.or";
    auto abandoned_record_results_ir = run_emit_llvm(app, abandoned_record_results_path);
    assert_success_with_stdout_contains(
        abandoned_record_results_ir,
        {
            "%record.Buffer = type { { ptr, i64, i64 } }",
            "define void @__orison_owned_cleanup.Buffer."
            "tests.concurrency_abandoned_owned_record_results(ptr %value)",
            "%Buffer.drop.values.addr = getelementptr %record.Buffer, ptr %value, i32 0, i32 0",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%Buffer.drop.values.cleanup.data, i64 4, "
            "i64 %Buffer.drop.values.cleanup.capacity)",
            "%pending.task.result = alloca %record.Buffer",
            "store i32 31, ptr %values.dynamic_array_append0.element.addr",
            "store %record.Buffer %tmp2, ptr %result_storage",
            "%worker.thread.result = alloca %record.Buffer",
            "store i32 37, ptr %values.dynamic_array_append0.element.addr",
            "call void @__orison_thread_join(ptr %worker)\n"
            "  call void @__orison_owned_cleanup.Buffer."
            "tests.concurrency_abandoned_owned_record_results"
            "(ptr %worker.thread.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %worker)",
            "call void @__orison_task_await(ptr %pending)\n"
            "  call void @__orison_owned_cleanup.Buffer."
            "tests.concurrency_abandoned_owned_record_results"
            "(ptr %pending.task.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
        }
    );
    auto abandoned_record_results_run = run_program(app, abandoned_record_results_path);
    assert(abandoned_record_results_run.exit_code == 0);
    assert(abandoned_record_results_run.stdout_text.empty());
    assert(abandoned_record_results_run.stderr_text.empty());

    auto abandoned_nested_record_results_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" /
        "concurrency_abandoned_nested_owned_record_results_run.or";
    auto abandoned_nested_record_results_ir = run_emit_llvm(
        app,
        abandoned_nested_record_results_path
    );
    assert_success_with_stdout_contains(
        abandoned_nested_record_results_ir,
        {
            "%record.Buffer = type { { ptr, i64, i64 } }",
            "%record.Envelope = type { %record.Buffer }",
            "define void @__orison_owned_cleanup.Buffer."
            "tests.concurrency_abandoned_nested_owned_record_results(ptr %value)",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%Buffer.drop.values.cleanup.data, i64 4, "
            "i64 %Buffer.drop.values.cleanup.capacity)",
            "define void @__orison_owned_cleanup.Envelope."
            "tests.concurrency_abandoned_nested_owned_record_results(ptr %value)",
            "%Envelope.drop.buffer.addr = getelementptr %record.Envelope, "
            "ptr %value, i32 0, i32 0",
            "call void @__orison_owned_cleanup.Buffer."
            "tests.concurrency_abandoned_nested_owned_record_results"
            "(ptr %Envelope.drop.buffer.addr)",
            "%pending.task.result = alloca %record.Envelope",
            "store i32 41, ptr %values.dynamic_array_append0.element.addr",
            "%worker.thread.result = alloca %record.Envelope",
            "store i32 43, ptr %values.dynamic_array_append0.element.addr",
            "store %record.Envelope %tmp3, ptr %result_storage",
            "call void @__orison_thread_join(ptr %worker)\n"
            "  call void @__orison_owned_cleanup.Envelope."
            "tests.concurrency_abandoned_nested_owned_record_results"
            "(ptr %worker.thread.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %worker)",
            "call void @__orison_task_await(ptr %pending)\n"
            "  call void @__orison_owned_cleanup.Envelope."
            "tests.concurrency_abandoned_nested_owned_record_results"
            "(ptr %pending.task.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
        }
    );
    auto abandoned_nested_record_results_run = run_program(
        app,
        abandoned_nested_record_results_path
    );
    assert(abandoned_nested_record_results_run.exit_code == 0);
    assert(abandoned_nested_record_results_run.stdout_text.empty());
    assert(abandoned_nested_record_results_run.stderr_text.empty());

    auto abandoned_record_choice_results_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" /
        "concurrency_abandoned_record_owned_choice_results_run.or";
    auto abandoned_record_choice_results_ir = run_emit_llvm(
        app,
        abandoned_record_choice_results_path
    );
    assert_success_with_stdout_contains(
        abandoned_record_choice_results_ir,
        {
            "%record.Envelope = type { { i32, { ptr, i64, i64 } } }",
            "define void @__orison_owned_cleanup.Envelope."
            "tests.concurrency_abandoned_record_owned_choice_results(ptr %value)",
            "%Envelope.drop.buffer.addr = getelementptr %record.Envelope, "
            "ptr %value, i32 0, i32 0",
            "%Envelope.drop.buffer.Ready.is_active = icmp eq i32 "
            "%Envelope.drop.buffer.tag, 0",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%Envelope.drop.buffer.Ready.values.cleanup.data, i64 4, "
            "i64 %Envelope.drop.buffer.Ready.values.cleanup.capacity)",
            "%ready_task.task.result = alloca %record.Envelope",
            "%empty_task.task.result = alloca %record.Envelope",
            "%ready_thread.thread.result = alloca %record.Envelope",
            "%empty_thread.thread.result = alloca %record.Envelope",
            "store i32 47, ptr %values.dynamic_array_append0.element.addr",
            "store i32 53, ptr %values.dynamic_array_append0.element.addr",
            "call void @__orison_thread_join(ptr %ready_thread)\n"
            "  call void @__orison_owned_cleanup.Envelope."
            "tests.concurrency_abandoned_record_owned_choice_results"
            "(ptr %ready_thread.thread.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %ready_thread)",
            "call void @__orison_thread_join(ptr %empty_thread)\n"
            "  call void @__orison_owned_cleanup.Envelope."
            "tests.concurrency_abandoned_record_owned_choice_results"
            "(ptr %empty_thread.thread.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %empty_thread)",
            "call void @__orison_task_await(ptr %ready_task)\n"
            "  call void @__orison_owned_cleanup.Envelope."
            "tests.concurrency_abandoned_record_owned_choice_results"
            "(ptr %ready_task.task.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %ready_task)",
            "call void @__orison_task_await(ptr %empty_task)\n"
            "  call void @__orison_owned_cleanup.Envelope."
            "tests.concurrency_abandoned_record_owned_choice_results"
            "(ptr %empty_task.task.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %empty_task)",
        }
    );
    auto abandoned_record_choice_results_run = run_program(
        app,
        abandoned_record_choice_results_path
    );
    assert(abandoned_record_choice_results_run.exit_code == 0);
    assert(abandoned_record_choice_results_run.stdout_text.empty());
    assert(abandoned_record_choice_results_run.stderr_text.empty());

    auto abandoned_choice_record_results_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" /
        "concurrency_abandoned_choice_owned_record_results_run.or";
    auto abandoned_choice_record_results_ir = run_emit_llvm(
        app,
        abandoned_choice_record_results_path
    );
    assert_success_with_stdout_contains(
        abandoned_choice_record_results_ir,
        {
            "%record.Buffer = type { { ptr, i64, i64 } }",
            "define void @__orison_owned_cleanup.Buffer."
            "tests.concurrency_abandoned_choice_owned_record_results(ptr %value)",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%Buffer.drop.values.cleanup.data, i64 4, "
            "i64 %Buffer.drop.values.cleanup.capacity)",
            "define void @__orison_owned_cleanup.Buffered."
            "tests.concurrency_abandoned_choice_owned_record_results(ptr %value)",
            "%Buffered.drop.Ready.is_active = icmp eq i32 %Buffered.drop.tag, 0",
            "call void @__orison_owned_cleanup.Buffer."
            "tests.concurrency_abandoned_choice_owned_record_results"
            "(ptr %Buffered.drop.Ready.payload.addr)",
            "%ready_task.task.result = alloca { i32, %record.Buffer }",
            "%empty_task.task.result = alloca { i32, %record.Buffer }",
            "%ready_thread.thread.result = alloca { i32, %record.Buffer }",
            "%empty_thread.thread.result = alloca { i32, %record.Buffer }",
            "store i32 59, ptr %values.dynamic_array_append0.element.addr",
            "store i32 61, ptr %values.dynamic_array_append0.element.addr",
            "call void @__orison_thread_join(ptr %ready_thread)\n"
            "  call void @__orison_owned_cleanup.Buffered."
            "tests.concurrency_abandoned_choice_owned_record_results"
            "(ptr %ready_thread.thread.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %ready_thread)",
            "call void @__orison_thread_join(ptr %empty_thread)\n"
            "  call void @__orison_owned_cleanup.Buffered."
            "tests.concurrency_abandoned_choice_owned_record_results"
            "(ptr %empty_thread.thread.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %empty_thread)",
            "call void @__orison_task_await(ptr %ready_task)\n"
            "  call void @__orison_owned_cleanup.Buffered."
            "tests.concurrency_abandoned_choice_owned_record_results"
            "(ptr %ready_task.task.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %ready_task)",
            "call void @__orison_task_await(ptr %empty_task)\n"
            "  call void @__orison_owned_cleanup.Buffered."
            "tests.concurrency_abandoned_choice_owned_record_results"
            "(ptr %empty_task.task.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %empty_task)",
        }
    );
    auto abandoned_choice_record_results_run = run_program(
        app,
        abandoned_choice_record_results_path
    );
    assert(abandoned_choice_record_results_run.exit_code == 0);
    assert(abandoned_choice_record_results_run.stdout_text.empty());
    assert(abandoned_choice_record_results_run.stderr_text.empty());

    auto abandoned_multi_field_record_results_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "tests" / "fixtures" /
        "concurrency_abandoned_multi_field_owned_record_results_run.or";
    auto abandoned_multi_field_record_results_ir = run_emit_llvm(
        app,
        abandoned_multi_field_record_results_path
    );
    assert_success_with_stdout_contains(
        abandoned_multi_field_record_results_ir,
        {
            "%record.Bundle = type { { ptr, i64, i64 }, { ptr, i64, i64 } }",
            "define void @__orison_owned_cleanup.Bundle."
            "tests.concurrency_abandoned_multi_field_owned_record_results(ptr %value)",
            "%Bundle.drop.words.addr = getelementptr %record.Bundle, "
            "ptr %value, i32 0, i32 0",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%Bundle.drop.words.cleanup.data, i64 4, "
            "i64 %Bundle.drop.words.cleanup.capacity)\n"
            "  store { ptr, i64, i64 } zeroinitializer, ptr %Bundle.drop.words.addr\n"
            "  %Bundle.drop.counts.addr = getelementptr %record.Bundle, "
            "ptr %value, i32 0, i32 1",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%Bundle.drop.counts.cleanup.data, i64 8, "
            "i64 %Bundle.drop.counts.cleanup.capacity)",
            "%pending.task.result = alloca %record.Bundle",
            "%worker.thread.result = alloca %record.Bundle",
            "store i32 67, ptr %words.dynamic_array_append0.element.addr",
            "store i64 71, ptr %counts.dynamic_array_append1.element.addr",
            "store i32 73, ptr %words.dynamic_array_append0.element.addr",
            "store i64 79, ptr %counts.dynamic_array_append1.element.addr",
            "store %record.Bundle %tmp5, ptr %result_storage",
            "call void @__orison_thread_join(ptr %worker)\n"
            "  call void @__orison_owned_cleanup.Bundle."
            "tests.concurrency_abandoned_multi_field_owned_record_results"
            "(ptr %worker.thread.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %worker)",
            "call void @__orison_task_await(ptr %pending)\n"
            "  call void @__orison_owned_cleanup.Bundle."
            "tests.concurrency_abandoned_multi_field_owned_record_results"
            "(ptr %pending.task.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
        }
    );
    auto abandoned_multi_field_record_results_run = run_program(
        app,
        abandoned_multi_field_record_results_path
    );
    assert(abandoned_multi_field_record_results_run.exit_code == 0);
    assert(abandoned_multi_field_record_results_run.stdout_text.empty());
    assert(abandoned_multi_field_record_results_run.stderr_text.empty());

    auto abandoned_multi_payload_choice_results_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "tests" / "fixtures" /
        "concurrency_abandoned_multi_owned_payload_choice_results_run.or";
    auto abandoned_multi_payload_choice_results_ir = run_emit_llvm(
        app,
        abandoned_multi_payload_choice_results_path
    );
    assert_success_with_stdout_contains(
        abandoned_multi_payload_choice_results_ir,
        {
            "define void @__orison_owned_cleanup.Buffered."
            "tests.concurrency_abandoned_multi_owned_payload_choice_results(ptr %value)",
            "%Buffered.drop.Ready.is_active = icmp eq i32 %Buffered.drop.tag, 0\n"
            "  br i1 %Buffered.drop.Ready.is_active, "
            "label %Buffered.drop.Ready.cleanup, label %Buffered.drop.Ready.after",
            "%Buffered.drop.Ready.words.addr = getelementptr "
            "{ { ptr, i64, i64 }, { ptr, i64, i64 } }, "
            "ptr %Buffered.drop.Ready.payload.addr, i32 0, i32 0",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%Buffered.drop.Ready.words.cleanup.data, i64 4, "
            "i64 %Buffered.drop.Ready.words.cleanup.capacity)\n"
            "  store { ptr, i64, i64 } zeroinitializer, "
            "ptr %Buffered.drop.Ready.words.addr\n"
            "  %Buffered.drop.Ready.counts.addr = getelementptr "
            "{ { ptr, i64, i64 }, { ptr, i64, i64 } }, "
            "ptr %Buffered.drop.Ready.payload.addr, i32 0, i32 1",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%Buffered.drop.Ready.counts.cleanup.data, i64 8, "
            "i64 %Buffered.drop.Ready.counts.cleanup.capacity)",
            "%ready_task.task.result = alloca "
            "{ i32, { { ptr, i64, i64 }, { ptr, i64, i64 } } }",
            "%empty_task.task.result = alloca "
            "{ i32, { { ptr, i64, i64 }, { ptr, i64, i64 } } }",
            "%ready_thread.thread.result = alloca "
            "{ i32, { { ptr, i64, i64 }, { ptr, i64, i64 } } }",
            "%empty_thread.thread.result = alloca "
            "{ i32, { { ptr, i64, i64 }, { ptr, i64, i64 } } }",
            "store i32 83, ptr %words.dynamic_array_append0.element.addr",
            "store i64 89, ptr %counts.dynamic_array_append1.element.addr",
            "store i32 97, ptr %words.dynamic_array_append0.element.addr",
            "store i64 101, ptr %counts.dynamic_array_append1.element.addr",
            "call void @__orison_thread_join(ptr %ready_thread)\n"
            "  call void @__orison_owned_cleanup.Buffered."
            "tests.concurrency_abandoned_multi_owned_payload_choice_results"
            "(ptr %ready_thread.thread.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %ready_thread)",
            "call void @__orison_thread_join(ptr %empty_thread)\n"
            "  call void @__orison_owned_cleanup.Buffered."
            "tests.concurrency_abandoned_multi_owned_payload_choice_results"
            "(ptr %empty_thread.thread.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %empty_thread)",
            "call void @__orison_task_await(ptr %ready_task)\n"
            "  call void @__orison_owned_cleanup.Buffered."
            "tests.concurrency_abandoned_multi_owned_payload_choice_results"
            "(ptr %ready_task.task.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %ready_task)",
            "call void @__orison_task_await(ptr %empty_task)\n"
            "  call void @__orison_owned_cleanup.Buffered."
            "tests.concurrency_abandoned_multi_owned_payload_choice_results"
            "(ptr %empty_task.task.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %empty_task)",
        }
    );
    auto abandoned_multi_payload_choice_results_run = run_program(
        app,
        abandoned_multi_payload_choice_results_path
    );
    assert(abandoned_multi_payload_choice_results_run.exit_code == 0);
    assert(abandoned_multi_payload_choice_results_run.stdout_text.empty());
    assert(abandoned_multi_payload_choice_results_run.stderr_text.empty());

    auto abandoned_distinct_variant_choice_results_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "tests" / "fixtures" /
        "concurrency_abandoned_distinct_owned_variant_choice_results_run.or";
    auto abandoned_distinct_variant_choice_results_ir = run_emit_llvm(
        app,
        abandoned_distinct_variant_choice_results_path
    );
    assert_success_with_stdout_contains(
        abandoned_distinct_variant_choice_results_ir,
        {
            "define void @__orison_owned_cleanup.Stored."
            "tests.concurrency_abandoned_distinct_owned_variant_choice_results(ptr %value)",
            "%Stored.drop.value = load { i32, [48 x i8] }, ptr %value",
            "%Stored.drop.Words.is_active = icmp eq i32 %Stored.drop.tag, 0\n"
            "  br i1 %Stored.drop.Words.is_active, "
            "label %Stored.drop.Words.cleanup, label %Stored.drop.Words.after",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%Stored.drop.Words.values.cleanup.data, i64 4, "
            "i64 %Stored.drop.Words.values.cleanup.capacity)",
            "Stored.drop.Words.after:\n"
            "  %Stored.drop.Counts.is_active = icmp eq i32 %Stored.drop.tag, 1\n"
            "  br i1 %Stored.drop.Counts.is_active, "
            "label %Stored.drop.Counts.cleanup, label %Stored.drop.Counts.after",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%Stored.drop.Counts.values.cleanup.data, i64 8, "
            "i64 %Stored.drop.Counts.values.cleanup.capacity)",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%Stored.drop.Counts.flags.cleanup.data, i64 1, "
            "i64 %Stored.drop.Counts.flags.cleanup.capacity)",
            "Stored.drop.Counts.after:\n"
            "  store { i32, [48 x i8] } zeroinitializer, ptr %value",
            "%words_task.task.result = alloca { i32, [48 x i8] }",
            "%counts_task.task.result = alloca { i32, [48 x i8] }",
            "%empty_task.task.result = alloca { i32, [48 x i8] }",
            "%words_thread.thread.result = alloca { i32, [48 x i8] }",
            "%counts_thread.thread.result = alloca { i32, [48 x i8] }",
            "%empty_thread.thread.result = alloca { i32, [48 x i8] }",
            "store i32 103, ptr %values.dynamic_array_append0.element.addr",
            "store i64 107, ptr %values.dynamic_array_append0.element.addr",
            "store i8 109, ptr %flags.dynamic_array_append1.element.addr",
            "store i32 113, ptr %values.dynamic_array_append0.element.addr",
            "store i64 127, ptr %values.dynamic_array_append0.element.addr",
            "store i8 131, ptr %flags.dynamic_array_append1.element.addr",
            "call void @__orison_thread_join(ptr %words_thread)\n"
            "  call void @__orison_owned_cleanup.Stored."
            "tests.concurrency_abandoned_distinct_owned_variant_choice_results"
            "(ptr %words_thread.thread.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %words_thread)",
            "call void @__orison_thread_join(ptr %counts_thread)\n"
            "  call void @__orison_owned_cleanup.Stored."
            "tests.concurrency_abandoned_distinct_owned_variant_choice_results"
            "(ptr %counts_thread.thread.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %counts_thread)",
            "call void @__orison_thread_join(ptr %empty_thread)\n"
            "  call void @__orison_owned_cleanup.Stored."
            "tests.concurrency_abandoned_distinct_owned_variant_choice_results"
            "(ptr %empty_thread.thread.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %empty_thread)",
            "call void @__orison_task_await(ptr %words_task)\n"
            "  call void @__orison_owned_cleanup.Stored."
            "tests.concurrency_abandoned_distinct_owned_variant_choice_results"
            "(ptr %words_task.task.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %words_task)",
            "call void @__orison_task_await(ptr %counts_task)\n"
            "  call void @__orison_owned_cleanup.Stored."
            "tests.concurrency_abandoned_distinct_owned_variant_choice_results"
            "(ptr %counts_task.task.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %counts_task)",
            "call void @__orison_task_await(ptr %empty_task)\n"
            "  call void @__orison_owned_cleanup.Stored."
            "tests.concurrency_abandoned_distinct_owned_variant_choice_results"
            "(ptr %empty_task.task.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %empty_task)",
        }
    );
    auto abandoned_distinct_variant_choice_results_run = run_program(
        app,
        abandoned_distinct_variant_choice_results_path
    );
    assert(abandoned_distinct_variant_choice_results_run.exit_code == 0);
    assert(abandoned_distinct_variant_choice_results_run.stdout_text.empty());
    assert(abandoned_distinct_variant_choice_results_run.stderr_text.empty());

    auto abandoned_early_return_choice_results_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "tests" / "fixtures" /
        "concurrency_abandoned_early_return_owned_choice_results_run.or";
    auto abandoned_early_return_choice_results_ir = run_emit_llvm(
        app,
        abandoned_early_return_choice_results_path
    );
    assert_success_with_stdout_contains(
        abandoned_early_return_choice_results_ir,
        {
            "define void @__orison_owned_cleanup.Buffered."
            "tests.concurrency_abandoned_early_return_owned_choice_results(ptr %value)",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%Buffered.drop.Ready.values.cleanup.data, i64 4, "
            "i64 %Buffered.drop.Ready.values.cleanup.capacity)",
            "%pending.task.result = alloca { i32, { ptr, i64, i64 } }",
            "%worker.thread.result = alloca { i32, { ptr, i64, i64 } }",
            "store i32 137, ptr %values.dynamic_array_append0.element.addr",
            "store i64 139, ptr %scratch.dynamic_array_append4.element.addr",
            "store i32 149, ptr %values.dynamic_array_append0.element.addr",
            "store i64 151, ptr %scratch.dynamic_array_append4.element.addr",
            "call void @__orison_thread_join(ptr %worker)\n"
            "  call void @__orison_owned_cleanup.Buffered."
            "tests.concurrency_abandoned_early_return_owned_choice_results"
            "(ptr %worker.thread.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %worker)",
            "call void @__orison_task_await(ptr %pending)\n"
            "  call void @__orison_owned_cleanup.Buffered."
            "tests.concurrency_abandoned_early_return_owned_choice_results"
            "(ptr %pending.task.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
        }
    );
    auto const& abandoned_early_return_choice_ir =
        abandoned_early_return_choice_results_ir.stdout_text;
    auto abandoned_early_return_choice_task_thunk = abandoned_early_return_choice_ir.find(
        "define private void @__orison_task_thunk.main.16.0"
    );
    auto abandoned_early_return_choice_task_end = abandoned_early_return_choice_ir.find(
        "\n}\n",
        abandoned_early_return_choice_task_thunk
    );
    auto abandoned_early_return_choice_task_failure = abandoned_early_return_choice_ir.find(
        "guard.failure.2:",
        abandoned_early_return_choice_task_thunk
    );
    auto abandoned_early_return_choice_task_scratch_cleanup =
        abandoned_early_return_choice_ir.find(
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%scratch.dynamic_array_cleanup5.cleanup.data, i64 8, "
            "i64 %scratch.dynamic_array_cleanup5.cleanup.capacity)",
            abandoned_early_return_choice_task_failure
        );
    auto abandoned_early_return_choice_task_result_store =
        abandoned_early_return_choice_ir.find(
            "store { i32, { ptr, i64, i64 } } %tmp3, ptr %result_storage",
            abandoned_early_return_choice_task_scratch_cleanup
        );
    auto abandoned_early_return_choice_task_returned_cleanup =
        abandoned_early_return_choice_ir.find(
            "%returned.choice_dynamic_array_cleanup",
            abandoned_early_return_choice_task_thunk
        );
    auto abandoned_early_return_choice_task_values_cleanup =
        abandoned_early_return_choice_ir.find(
            "%values.dynamic_array_cleanup",
            abandoned_early_return_choice_task_thunk
        );
    assert(abandoned_early_return_choice_task_thunk != std::string::npos);
    assert(abandoned_early_return_choice_task_end != std::string::npos);
    assert(abandoned_early_return_choice_task_failure != std::string::npos);
    assert(abandoned_early_return_choice_task_scratch_cleanup != std::string::npos);
    assert(abandoned_early_return_choice_task_result_store != std::string::npos);
    assert(
        abandoned_early_return_choice_task_failure <
        abandoned_early_return_choice_task_scratch_cleanup
    );
    assert(
        abandoned_early_return_choice_task_scratch_cleanup <
        abandoned_early_return_choice_task_result_store
    );
    assert(
        abandoned_early_return_choice_task_result_store <
        abandoned_early_return_choice_task_end
    );
    assert(
        abandoned_early_return_choice_task_returned_cleanup == std::string::npos ||
        abandoned_early_return_choice_task_end <
            abandoned_early_return_choice_task_returned_cleanup
    );
    assert(
        abandoned_early_return_choice_task_values_cleanup == std::string::npos ||
        abandoned_early_return_choice_task_end < abandoned_early_return_choice_task_values_cleanup
    );

    auto abandoned_early_return_choice_thread_thunk = abandoned_early_return_choice_ir.find(
        "define private void @__orison_thread_thunk.main.29.1"
    );
    auto abandoned_early_return_choice_thread_end = abandoned_early_return_choice_ir.find(
        "\n}\n",
        abandoned_early_return_choice_thread_thunk
    );
    auto abandoned_early_return_choice_thread_failure = abandoned_early_return_choice_ir.find(
        "guard.failure.2:",
        abandoned_early_return_choice_thread_thunk
    );
    auto abandoned_early_return_choice_thread_scratch_cleanup =
        abandoned_early_return_choice_ir.find(
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%scratch.dynamic_array_cleanup5.cleanup.data, i64 8, "
            "i64 %scratch.dynamic_array_cleanup5.cleanup.capacity)",
            abandoned_early_return_choice_thread_failure
        );
    auto abandoned_early_return_choice_thread_result_store =
        abandoned_early_return_choice_ir.find(
            "store { i32, { ptr, i64, i64 } } %tmp3, ptr %result_storage",
            abandoned_early_return_choice_thread_scratch_cleanup
        );
    auto abandoned_early_return_choice_thread_returned_cleanup =
        abandoned_early_return_choice_ir.find(
            "%returned.choice_dynamic_array_cleanup",
            abandoned_early_return_choice_thread_thunk
        );
    auto abandoned_early_return_choice_thread_values_cleanup =
        abandoned_early_return_choice_ir.find(
            "%values.dynamic_array_cleanup",
            abandoned_early_return_choice_thread_thunk
        );
    assert(abandoned_early_return_choice_thread_thunk != std::string::npos);
    assert(abandoned_early_return_choice_thread_end != std::string::npos);
    assert(abandoned_early_return_choice_thread_failure != std::string::npos);
    assert(abandoned_early_return_choice_thread_scratch_cleanup != std::string::npos);
    assert(abandoned_early_return_choice_thread_result_store != std::string::npos);
    assert(
        abandoned_early_return_choice_thread_failure <
        abandoned_early_return_choice_thread_scratch_cleanup
    );
    assert(
        abandoned_early_return_choice_thread_scratch_cleanup <
        abandoned_early_return_choice_thread_result_store
    );
    assert(
        abandoned_early_return_choice_thread_result_store <
        abandoned_early_return_choice_thread_end
    );
    assert(
        abandoned_early_return_choice_thread_returned_cleanup == std::string::npos ||
        abandoned_early_return_choice_thread_end <
            abandoned_early_return_choice_thread_returned_cleanup
    );
    assert(
        abandoned_early_return_choice_thread_values_cleanup == std::string::npos ||
        abandoned_early_return_choice_thread_end <
            abandoned_early_return_choice_thread_values_cleanup
    );
    auto abandoned_early_return_choice_results_run = run_program(
        app,
        abandoned_early_return_choice_results_path
    );
    assert(abandoned_early_return_choice_results_run.exit_code == 0);
    assert(abandoned_early_return_choice_results_run.stdout_text.empty());
    assert(abandoned_early_return_choice_results_run.stderr_text.empty());

    auto abandoned_early_return_record_results_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "tests" / "fixtures" /
        "concurrency_abandoned_early_return_multi_field_record_results_run.or";
    auto abandoned_early_return_record_results_ir = run_emit_llvm(
        app,
        abandoned_early_return_record_results_path
    );
    assert_success_with_stdout_contains(
        abandoned_early_return_record_results_ir,
        {
            "%record.Bundle = type { { ptr, i64, i64 }, { ptr, i64, i64 } }",
            "define void @__orison_owned_cleanup.Bundle."
            "tests.concurrency_abandoned_early_return_multi_field_record_results(ptr %value)",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%Bundle.drop.words.cleanup.data, i64 4, "
            "i64 %Bundle.drop.words.cleanup.capacity)",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%Bundle.drop.counts.cleanup.data, i64 8, "
            "i64 %Bundle.drop.counts.cleanup.capacity)",
            "%pending.task.result = alloca %record.Bundle",
            "%worker.thread.result = alloca %record.Bundle",
            "store i32 157, ptr %words.dynamic_array_append0.element.addr",
            "store i64 163, ptr %counts.dynamic_array_append1.element.addr",
            "store i8 167, ptr %scratch.dynamic_array_append8.element.addr",
            "store i32 173, ptr %words.dynamic_array_append0.element.addr",
            "store i64 179, ptr %counts.dynamic_array_append1.element.addr",
            "store i8 181, ptr %scratch.dynamic_array_append8.element.addr",
            "call void @__orison_thread_join(ptr %worker)\n"
            "  call void @__orison_owned_cleanup.Bundle."
            "tests.concurrency_abandoned_early_return_multi_field_record_results"
            "(ptr %worker.thread.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %worker)",
            "call void @__orison_task_await(ptr %pending)\n"
            "  call void @__orison_owned_cleanup.Bundle."
            "tests.concurrency_abandoned_early_return_multi_field_record_results"
            "(ptr %pending.task.result)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
        }
    );
    auto const& abandoned_early_return_record_ir =
        abandoned_early_return_record_results_ir.stdout_text;
    auto const scratch_cleanup_then_record_publish = std::string_view {
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%scratch.dynamic_array_cleanup9.cleanup.data, i64 1, "
        "i64 %scratch.dynamic_array_cleanup9.cleanup.capacity)\n"
        "  store { ptr, i64, i64 } zeroinitializer, ptr %scratch.addr\n"
        "  store %record.Bundle %tmp5, ptr %result_storage"
    };
    auto const record_cleanup_call = std::string_view {
        "call void @__orison_owned_cleanup.Bundle."
        "tests.concurrency_abandoned_early_return_multi_field_record_results"
    };

    auto abandoned_early_return_record_task_thunk = abandoned_early_return_record_ir.find(
        "define private void @__orison_task_thunk.main.16.0"
    );
    auto abandoned_early_return_record_task_end = abandoned_early_return_record_ir.find(
        "\n}\n",
        abandoned_early_return_record_task_thunk
    );
    auto abandoned_early_return_record_task_failure = abandoned_early_return_record_ir.find(
        "guard.failure.3:",
        abandoned_early_return_record_task_thunk
    );
    auto abandoned_early_return_record_task_publish = abandoned_early_return_record_ir.find(
        scratch_cleanup_then_record_publish,
        abandoned_early_return_record_task_failure
    );
    auto abandoned_early_return_record_task_cleanup = abandoned_early_return_record_ir.find(
        record_cleanup_call,
        abandoned_early_return_record_task_thunk
    );
    assert(abandoned_early_return_record_task_thunk != std::string::npos);
    assert(abandoned_early_return_record_task_end != std::string::npos);
    assert(abandoned_early_return_record_task_failure != std::string::npos);
    assert(abandoned_early_return_record_task_publish != std::string::npos);
    assert(
        abandoned_early_return_record_task_failure <
        abandoned_early_return_record_task_publish
    );
    assert(abandoned_early_return_record_task_publish < abandoned_early_return_record_task_end);
    assert(
        abandoned_early_return_record_task_cleanup == std::string::npos ||
        abandoned_early_return_record_task_end < abandoned_early_return_record_task_cleanup
    );

    auto abandoned_early_return_record_thread_thunk = abandoned_early_return_record_ir.find(
        "define private void @__orison_thread_thunk.main.31.1"
    );
    auto abandoned_early_return_record_thread_end = abandoned_early_return_record_ir.find(
        "\n}\n",
        abandoned_early_return_record_thread_thunk
    );
    auto abandoned_early_return_record_thread_failure = abandoned_early_return_record_ir.find(
        "guard.failure.3:",
        abandoned_early_return_record_thread_thunk
    );
    auto abandoned_early_return_record_thread_publish = abandoned_early_return_record_ir.find(
        scratch_cleanup_then_record_publish,
        abandoned_early_return_record_thread_failure
    );
    auto abandoned_early_return_record_thread_cleanup = abandoned_early_return_record_ir.find(
        record_cleanup_call,
        abandoned_early_return_record_thread_thunk
    );
    assert(abandoned_early_return_record_thread_thunk != std::string::npos);
    assert(abandoned_early_return_record_thread_end != std::string::npos);
    assert(abandoned_early_return_record_thread_failure != std::string::npos);
    assert(abandoned_early_return_record_thread_publish != std::string::npos);
    assert(
        abandoned_early_return_record_thread_failure <
        abandoned_early_return_record_thread_publish
    );
    assert(
        abandoned_early_return_record_thread_publish <
        abandoned_early_return_record_thread_end
    );
    assert(
        abandoned_early_return_record_thread_cleanup == std::string::npos ||
        abandoned_early_return_record_thread_end <
            abandoned_early_return_record_thread_cleanup
    );
    assert(abandoned_early_return_record_ir.find("%words.dynamic_array_cleanup") == std::string::npos);
    assert(abandoned_early_return_record_ir.find("%counts.dynamic_array_cleanup") == std::string::npos);
    auto abandoned_early_return_record_results_run = run_program(
        app,
        abandoned_early_return_record_results_path
    );
    assert(abandoned_early_return_record_results_run.exit_code == 0);
    assert(abandoned_early_return_record_results_run.stdout_text.empty());
    assert(abandoned_early_return_record_results_run.stderr_text.empty());

    auto distinct_choice_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_distinct_choice_task_main.or";
    auto distinct_choice_task_ir = run_emit_llvm(app, distinct_choice_task_path);
    assert_success_with_stdout_contains(
        distinct_choice_task_ir,
        {
            "%pending.task.result = alloca { i32, [4 x i8] }",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.13.0, ptr %pending.task.env, ptr %pending.task.result, i64 8, ptr @__orison_task_cleanup.main.13.0)",
            "%tmp2 = insertvalue { i32, [4 x i8] } undef, i32 1, 0",
            "store i32 %tmp1, ptr %tmp3, align 8",
            "%tmp4 = load [4 x i8], ptr %tmp3, align 8",
            "%tmp5 = insertvalue { i32, [4 x i8] } %tmp2, [4 x i8] %tmp4, 1",
            "store { i32, [4 x i8] } %tmp5, ptr %result_storage",
            "load { i32, [4 x i8] }, ptr %pending.task.result",
            "load i1, ptr %tmp5, align 8",
            "load i32, ptr %tmp9, align 8",
        }
    );
    auto distinct_choice_task = run_program(app, distinct_choice_task_path);
    assert(distinct_choice_task.exit_code == 0);
    assert(distinct_choice_task.stdout_text.empty());
    assert(distinct_choice_task.stderr_text.empty());

    auto distinct_choice_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_distinct_choice_thread_main.or";
    auto distinct_choice_thread_ir = run_emit_llvm(app, distinct_choice_thread_path);
    assert_success_with_stdout_contains(
        distinct_choice_thread_ir,
        {
            "%worker.thread.env = alloca { i1 }",
            "%worker.thread.result = alloca { i32, [4 x i8] }",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.13.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 8, ptr @__orison_thread_cleanup.main.13.0)",
            "%tmp2 = insertvalue { i32, [4 x i8] } undef, i32 0, 0",
            "store i1 %tmp1, ptr %tmp3, align 8",
            "%tmp4 = load [4 x i8], ptr %tmp3, align 8",
            "%tmp5 = insertvalue { i32, [4 x i8] } %tmp2, [4 x i8] %tmp4, 1",
            "store { i32, [4 x i8] } %tmp5, ptr %result_storage",
            "load { i32, [4 x i8] }, ptr %worker.thread.result",
            "load i1, ptr %tmp5, align 8",
            "load i32, ptr %tmp9, align 8",
        }
    );
    auto distinct_choice_thread = run_program(app, distinct_choice_thread_path);
    assert(distinct_choice_thread.exit_code == 0);
    assert(distinct_choice_thread.stdout_text.empty());
    assert(distinct_choice_thread.stderr_text.empty());

    auto array_choice_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_array_choice_task_main.or";
    auto array_choice_task_ir = run_emit_llvm(app, array_choice_task_path);
    assert_success_with_stdout_contains(
        array_choice_task_ir,
        {
            "%pending.task.env = alloca { i32, i32 }",
            "%pending.task.result = alloca { i32, [8 x i8] }",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.14.0, ptr %pending.task.env, ptr %pending.task.result, i64 12, ptr @__orison_task_cleanup.main.14.0)",
            "%tmp4 = insertvalue { i32, [8 x i8] } undef, i32 1, 0",
            "%tmp5 = insertvalue [2 x i32] undef, i32 %tmp1, 0",
            "store [2 x i32] %tmp6, ptr %tmp7, align 8",
            "%tmp8 = load [8 x i8], ptr %tmp7, align 8",
            "%tmp9 = insertvalue { i32, [8 x i8] } %tmp4, [8 x i8] %tmp8, 1",
            "store { i32, [8 x i8] } %tmp9, ptr %result_storage",
            "load { i32, [8 x i8] }, ptr %pending.task.result",
            "load [2 x i32], ptr %tmp10, align 8",
            "getelementptr [2 x i32], ptr %values.addr, i64 0, i64 0",
            "getelementptr [2 x i32], ptr %values.addr, i64 0, i64 1",
        }
    );
    auto array_choice_task = run_program(app, array_choice_task_path);
    assert(array_choice_task.exit_code == 0);
    assert(array_choice_task.stdout_text.empty());
    assert(array_choice_task.stderr_text.empty());

    auto array_choice_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_array_choice_thread_main.or";
    auto array_choice_thread_ir = run_emit_llvm(app, array_choice_thread_path);
    assert_success_with_stdout_contains(
        array_choice_thread_ir,
        {
            "%worker.thread.env = alloca { i32, i32 }",
            "%worker.thread.result = alloca { i32, [8 x i8] }",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.14.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 12, ptr @__orison_thread_cleanup.main.14.0)",
            "%tmp4 = insertvalue { i32, [8 x i8] } undef, i32 1, 0",
            "%tmp5 = insertvalue [2 x i32] undef, i32 %tmp1, 0",
            "store [2 x i32] %tmp6, ptr %tmp7, align 8",
            "%tmp8 = load [8 x i8], ptr %tmp7, align 8",
            "%tmp9 = insertvalue { i32, [8 x i8] } %tmp4, [8 x i8] %tmp8, 1",
            "store { i32, [8 x i8] } %tmp9, ptr %result_storage",
            "load { i32, [8 x i8] }, ptr %worker.thread.result",
            "load [2 x i32], ptr %tmp10, align 8",
            "getelementptr [2 x i32], ptr %values.addr, i64 0, i64 0",
            "getelementptr [2 x i32], ptr %values.addr, i64 0, i64 1",
        }
    );
    auto array_choice_thread = run_program(app, array_choice_thread_path);
    assert(array_choice_thread.exit_code == 0);
    assert(array_choice_thread.stdout_text.empty());
    assert(array_choice_thread.stderr_text.empty());

    auto record_choice_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_record_choice_task_main.or";
    auto record_choice_task_ir = run_emit_llvm(app, record_choice_task_path);
    assert_success_with_stdout_contains(
        record_choice_task_ir,
        {
            "%record.Pair = type { i32, i32 }",
            "%pending.task.env = alloca { i32, i32 }",
            "%pending.task.result = alloca { i32, [8 x i8] }",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.18.0, ptr %pending.task.env, ptr %pending.task.result, i64 12, ptr @__orison_task_cleanup.main.18.0)",
            "%tmp4 = insertvalue { i32, [8 x i8] } undef, i32 1, 0",
            "%tmp5 = insertvalue %record.Pair undef, i32 %tmp1, 0",
            "store %record.Pair %tmp6, ptr %tmp7, align 8",
            "%tmp8 = load [8 x i8], ptr %tmp7, align 8",
            "%tmp9 = insertvalue { i32, [8 x i8] } %tmp4, [8 x i8] %tmp8, 1",
            "store { i32, [8 x i8] } %tmp9, ptr %result_storage",
            "load { i32, [8 x i8] }, ptr %pending.task.result",
            "load %record.Pair, ptr %tmp10, align 8",
            "getelementptr %record.Pair, ptr %value.addr, i32 0, i32 0",
            "getelementptr %record.Pair, ptr %value.addr, i32 0, i32 1",
        }
    );
    auto record_choice_task = run_program(app, record_choice_task_path);
    assert(record_choice_task.exit_code == 0);
    assert(record_choice_task.stdout_text.empty());
    assert(record_choice_task.stderr_text.empty());

    auto record_choice_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_record_choice_thread_main.or";
    auto record_choice_thread_ir = run_emit_llvm(app, record_choice_thread_path);
    assert_success_with_stdout_contains(
        record_choice_thread_ir,
        {
            "%record.Pair = type { i32, i32 }",
            "%worker.thread.env = alloca { i32, i32 }",
            "%worker.thread.result = alloca { i32, [8 x i8] }",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.18.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 12, ptr @__orison_thread_cleanup.main.18.0)",
            "%tmp4 = insertvalue { i32, [8 x i8] } undef, i32 1, 0",
            "%tmp5 = insertvalue %record.Pair undef, i32 %tmp1, 0",
            "store %record.Pair %tmp6, ptr %tmp7, align 8",
            "%tmp8 = load [8 x i8], ptr %tmp7, align 8",
            "%tmp9 = insertvalue { i32, [8 x i8] } %tmp4, [8 x i8] %tmp8, 1",
            "store { i32, [8 x i8] } %tmp9, ptr %result_storage",
            "load { i32, [8 x i8] }, ptr %worker.thread.result",
            "load %record.Pair, ptr %tmp10, align 8",
            "getelementptr %record.Pair, ptr %value.addr, i32 0, i32 0",
            "getelementptr %record.Pair, ptr %value.addr, i32 0, i32 1",
        }
    );
    auto record_choice_thread = run_program(app, record_choice_thread_path);
    assert(record_choice_thread.exit_code == 0);
    assert(record_choice_thread.stdout_text.empty());
    assert(record_choice_thread.stderr_text.empty());

    auto multi_payload_choice_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_multi_payload_choice_task_main.or";
    auto multi_payload_choice_task_ir = run_emit_llvm(app, multi_payload_choice_task_path);
    assert_success_with_stdout_contains(
        multi_payload_choice_task_ir,
        {
            "%pending.task.env = alloca { i32, i32 }",
            "%pending.task.result = alloca { i32, [8 x i8] }",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.14.0, ptr %pending.task.env, ptr %pending.task.result, i64 12, ptr @__orison_task_cleanup.main.14.0)",
            "%tmp4 = insertvalue { i32, [8 x i8] } undef, i32 1, 0",
            "%tmp5 = insertvalue { i32, i32 } undef, i32 %tmp1, 0",
            "%tmp6 = insertvalue { i32, i32 } %tmp5, i32 %tmp3, 1",
            "store { i32, i32 } %tmp6, ptr %tmp7, align 8",
            "%tmp8 = load [8 x i8], ptr %tmp7, align 8",
            "store { i32, [8 x i8] } %tmp9, ptr %result_storage",
            "load { i32, [8 x i8] }, ptr %pending.task.result",
            "load { i32, i32 }, ptr %tmp10, align 8",
            "extractvalue { i32, i32 } %tmp11, 0",
            "extractvalue { i32, i32 } %tmp11, 1",
        }
    );
    auto multi_payload_choice_task = run_program(app, multi_payload_choice_task_path);
    assert(multi_payload_choice_task.exit_code == 0);
    assert(multi_payload_choice_task.stdout_text.empty());
    assert(multi_payload_choice_task.stderr_text.empty());

    auto multi_payload_choice_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_multi_payload_choice_thread_main.or";
    auto multi_payload_choice_thread_ir = run_emit_llvm(app, multi_payload_choice_thread_path);
    assert_success_with_stdout_contains(
        multi_payload_choice_thread_ir,
        {
            "%worker.thread.env = alloca { i32, i32 }",
            "%worker.thread.result = alloca { i32, [8 x i8] }",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.14.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 12, ptr @__orison_thread_cleanup.main.14.0)",
            "%tmp4 = insertvalue { i32, [8 x i8] } undef, i32 1, 0",
            "%tmp5 = insertvalue { i32, i32 } undef, i32 %tmp1, 0",
            "%tmp6 = insertvalue { i32, i32 } %tmp5, i32 %tmp3, 1",
            "store { i32, i32 } %tmp6, ptr %tmp7, align 8",
            "%tmp8 = load [8 x i8], ptr %tmp7, align 8",
            "store { i32, [8 x i8] } %tmp9, ptr %result_storage",
            "load { i32, [8 x i8] }, ptr %worker.thread.result",
            "load { i32, i32 }, ptr %tmp10, align 8",
            "extractvalue { i32, i32 } %tmp11, 0",
            "extractvalue { i32, i32 } %tmp11, 1",
        }
    );
    auto multi_payload_choice_thread = run_program(app, multi_payload_choice_thread_path);
    assert(multi_payload_choice_thread.exit_code == 0);
    assert(multi_payload_choice_thread.stdout_text.empty());
    assert(multi_payload_choice_thread.stderr_text.empty());

    auto mixed_payload_choice_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_mixed_payload_choice_task_main.or";
    auto mixed_payload_choice_task_ir = run_emit_llvm(app, mixed_payload_choice_task_path);
    assert_success_with_stdout_contains(
        mixed_payload_choice_task_ir,
        {
            "%pending.task.env = alloca { i32, i1 }",
            "%pending.task.result = alloca { i32, [8 x i8] }",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.14.0, ptr %pending.task.env, ptr %pending.task.result, i64 12, ptr @__orison_task_cleanup.main.14.0)",
            "%tmp4 = insertvalue { i32, [8 x i8] } undef, i32 1, 0",
            "%tmp5 = insertvalue { i32, i1 } undef, i32 %tmp1, 0",
            "%tmp6 = insertvalue { i32, i1 } %tmp5, i1 %tmp3, 1",
            "store { i32, i1 } %tmp6, ptr %tmp7, align 8",
            "%tmp8 = load [8 x i8], ptr %tmp7, align 8",
            "store { i32, [8 x i8] } %tmp9, ptr %result_storage",
            "load { i32, [8 x i8] }, ptr %pending.task.result",
            "load { i32, i1 }, ptr %tmp10, align 8",
            "extractvalue { i32, i1 } %tmp11, 0",
            "extractvalue { i32, i1 } %tmp11, 1",
        }
    );
    auto mixed_payload_choice_task = run_program(app, mixed_payload_choice_task_path);
    assert(mixed_payload_choice_task.exit_code == 0);
    assert(mixed_payload_choice_task.stdout_text.empty());
    assert(mixed_payload_choice_task.stderr_text.empty());

    auto mixed_payload_choice_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_mixed_payload_choice_thread_main.or";
    auto mixed_payload_choice_thread_ir = run_emit_llvm(app, mixed_payload_choice_thread_path);
    assert_success_with_stdout_contains(
        mixed_payload_choice_thread_ir,
        {
            "%worker.thread.env = alloca { i32, i1 }",
            "%worker.thread.result = alloca { i32, [8 x i8] }",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.14.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 12, ptr @__orison_thread_cleanup.main.14.0)",
            "%tmp4 = insertvalue { i32, [8 x i8] } undef, i32 1, 0",
            "%tmp5 = insertvalue { i32, i1 } undef, i32 %tmp1, 0",
            "%tmp6 = insertvalue { i32, i1 } %tmp5, i1 %tmp3, 1",
            "store { i32, i1 } %tmp6, ptr %tmp7, align 8",
            "%tmp8 = load [8 x i8], ptr %tmp7, align 8",
            "store { i32, [8 x i8] } %tmp9, ptr %result_storage",
            "load { i32, [8 x i8] }, ptr %worker.thread.result",
            "load { i32, i1 }, ptr %tmp10, align 8",
            "extractvalue { i32, i1 } %tmp11, 0",
            "extractvalue { i32, i1 } %tmp11, 1",
        }
    );
    auto mixed_payload_choice_thread = run_program(app, mixed_payload_choice_thread_path);
    assert(mixed_payload_choice_thread.exit_code == 0);
    assert(mixed_payload_choice_thread.stdout_text.empty());
    assert(mixed_payload_choice_thread.stderr_text.empty());

    auto aggregate_scalar_choice_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_aggregate_scalar_choice_task_main.or";
    auto aggregate_scalar_choice_task_ir = run_emit_llvm(app, aggregate_scalar_choice_task_path);
    assert_success_with_stdout_contains(
        aggregate_scalar_choice_task_ir,
        {
            "%pending.task.env = alloca { i32, i32, i32 }",
            "%pending.task.result = alloca { i32, [12 x i8] }",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.15.0, ptr %pending.task.env, ptr %pending.task.result, i64 16, ptr @__orison_task_cleanup.main.15.0)",
            "%tmp6 = insertvalue { i32, [12 x i8] } undef, i32 1, 0",
            "%tmp7 = insertvalue [2 x i32] undef, i32 %tmp1, 0",
            "%tmp9 = insertvalue { [2 x i32], i32 } undef, [2 x i32] %tmp8, 0",
            "%tmp10 = insertvalue { [2 x i32], i32 } %tmp9, i32 %tmp5, 1",
            "store { [2 x i32], i32 } %tmp10, ptr %tmp11, align 8",
            "%tmp12 = load [12 x i8], ptr %tmp11, align 8",
            "store { i32, [12 x i8] } %tmp13, ptr %result_storage",
            "load { i32, [12 x i8] }, ptr %pending.task.result",
            "load { [2 x i32], i32 }, ptr %tmp11, align 8",
            "extractvalue { [2 x i32], i32 } %tmp12, 0",
            "extractvalue { [2 x i32], i32 } %tmp12, 1",
            "getelementptr [2 x i32], ptr %values.addr, i64 0, i64 0",
            "getelementptr [2 x i32], ptr %values.addr, i64 0, i64 1",
        }
    );
    auto aggregate_scalar_choice_task = run_program(app, aggregate_scalar_choice_task_path);
    assert(aggregate_scalar_choice_task.exit_code == 0);
    assert(aggregate_scalar_choice_task.stdout_text.empty());
    assert(aggregate_scalar_choice_task.stderr_text.empty());

    auto aggregate_scalar_choice_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_aggregate_scalar_choice_thread_main.or";
    auto aggregate_scalar_choice_thread_ir = run_emit_llvm(app, aggregate_scalar_choice_thread_path);
    assert_success_with_stdout_contains(
        aggregate_scalar_choice_thread_ir,
        {
            "%worker.thread.env = alloca { i32, i32, i32 }",
            "%worker.thread.result = alloca { i32, [12 x i8] }",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.15.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 16, ptr @__orison_thread_cleanup.main.15.0)",
            "%tmp6 = insertvalue { i32, [12 x i8] } undef, i32 1, 0",
            "%tmp7 = insertvalue [2 x i32] undef, i32 %tmp1, 0",
            "%tmp9 = insertvalue { [2 x i32], i32 } undef, [2 x i32] %tmp8, 0",
            "%tmp10 = insertvalue { [2 x i32], i32 } %tmp9, i32 %tmp5, 1",
            "store { [2 x i32], i32 } %tmp10, ptr %tmp11, align 8",
            "%tmp12 = load [12 x i8], ptr %tmp11, align 8",
            "store { i32, [12 x i8] } %tmp13, ptr %result_storage",
            "load { i32, [12 x i8] }, ptr %worker.thread.result",
            "load { [2 x i32], i32 }, ptr %tmp11, align 8",
            "extractvalue { [2 x i32], i32 } %tmp12, 0",
            "extractvalue { [2 x i32], i32 } %tmp12, 1",
            "getelementptr [2 x i32], ptr %values.addr, i64 0, i64 0",
            "getelementptr [2 x i32], ptr %values.addr, i64 0, i64 1",
        }
    );
    auto aggregate_scalar_choice_thread = run_program(app, aggregate_scalar_choice_thread_path);
    assert(aggregate_scalar_choice_thread.exit_code == 0);
    assert(aggregate_scalar_choice_thread.stdout_text.empty());
    assert(aggregate_scalar_choice_thread.stderr_text.empty());

    auto record_scalar_choice_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_record_scalar_choice_task_main.or";
    auto record_scalar_choice_task_ir = run_emit_llvm(app, record_scalar_choice_task_path);
    assert_success_with_stdout_contains(
        record_scalar_choice_task_ir,
        {
            "%record.Pair = type { i32, i32 }",
            "%pending.task.env = alloca { i32, i32, i32 }",
            "%pending.task.result = alloca { i32, [12 x i8] }",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.19.0, ptr %pending.task.env, ptr %pending.task.result, i64 16, ptr @__orison_task_cleanup.main.19.0)",
            "%tmp6 = insertvalue { i32, [12 x i8] } undef, i32 1, 0",
            "%tmp7 = insertvalue %record.Pair undef, i32 %tmp1, 0",
            "%tmp9 = insertvalue { %record.Pair, i32 } undef, %record.Pair %tmp8, 0",
            "%tmp10 = insertvalue { %record.Pair, i32 } %tmp9, i32 %tmp5, 1",
            "store { %record.Pair, i32 } %tmp10, ptr %tmp11, align 8",
            "%tmp12 = load [12 x i8], ptr %tmp11, align 8",
            "store { i32, [12 x i8] } %tmp13, ptr %result_storage",
            "load { i32, [12 x i8] }, ptr %pending.task.result",
            "load { %record.Pair, i32 }, ptr %tmp11, align 8",
            "extractvalue { %record.Pair, i32 } %tmp12, 0",
            "extractvalue { %record.Pair, i32 } %tmp12, 1",
            "getelementptr %record.Pair, ptr %value.addr, i32 0, i32 0",
            "getelementptr %record.Pair, ptr %value.addr, i32 0, i32 1",
        }
    );
    auto record_scalar_choice_task = run_program(app, record_scalar_choice_task_path);
    assert(record_scalar_choice_task.exit_code == 0);
    assert(record_scalar_choice_task.stdout_text.empty());
    assert(record_scalar_choice_task.stderr_text.empty());

    auto record_scalar_choice_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_record_scalar_choice_thread_main.or";
    auto record_scalar_choice_thread_ir = run_emit_llvm(app, record_scalar_choice_thread_path);
    assert_success_with_stdout_contains(
        record_scalar_choice_thread_ir,
        {
            "%record.Pair = type { i32, i32 }",
            "%worker.thread.env = alloca { i32, i32, i32 }",
            "%worker.thread.result = alloca { i32, [12 x i8] }",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.19.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 16, ptr @__orison_thread_cleanup.main.19.0)",
            "%tmp6 = insertvalue { i32, [12 x i8] } undef, i32 1, 0",
            "%tmp7 = insertvalue %record.Pair undef, i32 %tmp1, 0",
            "%tmp9 = insertvalue { %record.Pair, i32 } undef, %record.Pair %tmp8, 0",
            "%tmp10 = insertvalue { %record.Pair, i32 } %tmp9, i32 %tmp5, 1",
            "store { %record.Pair, i32 } %tmp10, ptr %tmp11, align 8",
            "%tmp12 = load [12 x i8], ptr %tmp11, align 8",
            "store { i32, [12 x i8] } %tmp13, ptr %result_storage",
            "load { i32, [12 x i8] }, ptr %worker.thread.result",
            "load { %record.Pair, i32 }, ptr %tmp11, align 8",
            "extractvalue { %record.Pair, i32 } %tmp12, 0",
            "extractvalue { %record.Pair, i32 } %tmp12, 1",
            "getelementptr %record.Pair, ptr %value.addr, i32 0, i32 0",
            "getelementptr %record.Pair, ptr %value.addr, i32 0, i32 1",
        }
    );
    auto record_scalar_choice_thread = run_program(app, record_scalar_choice_thread_path);
    assert(record_scalar_choice_thread.exit_code == 0);
    assert(record_scalar_choice_thread.stdout_text.empty());
    assert(record_scalar_choice_thread.stderr_text.empty());

    auto generic_choice_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_generic_choice_task_main.or";
    auto generic_choice_task_ir = run_emit_llvm(app, generic_choice_task_path);
    assert_success_with_stdout_contains(
        generic_choice_task_ir,
        {
            "%pending.task.env = alloca { i32, i32 }",
            "%pending.task.result = alloca { i32, [8 x i8] }",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.14.0, ptr %pending.task.env, ptr %pending.task.result, i64 12, ptr @__orison_task_cleanup.main.14.0)",
            "%tmp4 = insertvalue { i32, [8 x i8] } undef, i32 1, 0",
            "%tmp5 = insertvalue { i32, i32 } undef, i32 %tmp1, 0",
            "%tmp6 = insertvalue { i32, i32 } %tmp5, i32 %tmp3, 1",
            "store { i32, i32 } %tmp6, ptr %tmp7, align 8",
            "%tmp8 = load [8 x i8], ptr %tmp7, align 8",
            "store { i32, [8 x i8] } %tmp9, ptr %result_storage",
            "load { i32, [8 x i8] }, ptr %pending.task.result",
            "load { i32, i32 }, ptr %tmp10, align 8",
            "extractvalue { i32, i32 } %tmp11, 0",
            "extractvalue { i32, i32 } %tmp11, 1",
            "@__orison_method.examples.concurrencygenericchoicetask.Result_UInt32_.placeholder",
        }
    );
    auto generic_choice_task = run_program(app, generic_choice_task_path);
    assert(generic_choice_task.exit_code == 0);
    assert(generic_choice_task.stdout_text.empty());
    assert(generic_choice_task.stderr_text.empty());

    auto generic_choice_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_generic_choice_thread_main.or";
    auto generic_choice_thread_ir = run_emit_llvm(app, generic_choice_thread_path);
    assert_success_with_stdout_contains(
        generic_choice_thread_ir,
        {
            "%worker.thread.env = alloca { i32, i32 }",
            "%worker.thread.result = alloca { i32, [8 x i8] }",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.14.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 12, ptr @__orison_thread_cleanup.main.14.0)",
            "%tmp4 = insertvalue { i32, [8 x i8] } undef, i32 1, 0",
            "%tmp5 = insertvalue { i32, i32 } undef, i32 %tmp1, 0",
            "%tmp6 = insertvalue { i32, i32 } %tmp5, i32 %tmp3, 1",
            "store { i32, i32 } %tmp6, ptr %tmp7, align 8",
            "%tmp8 = load [8 x i8], ptr %tmp7, align 8",
            "store { i32, [8 x i8] } %tmp9, ptr %result_storage",
            "load { i32, [8 x i8] }, ptr %worker.thread.result",
            "load { i32, i32 }, ptr %tmp10, align 8",
            "extractvalue { i32, i32 } %tmp11, 0",
            "extractvalue { i32, i32 } %tmp11, 1",
            "@__orison_method.examples.concurrencygenericchoicethread.Result_UInt32_.placeholder",
        }
    );
    auto generic_choice_thread = run_program(app, generic_choice_thread_path);
    assert(generic_choice_thread.exit_code == 0);
    assert(generic_choice_thread.stdout_text.empty());
    assert(generic_choice_thread.stderr_text.empty());

    auto generic_aggregate_choice_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_generic_aggregate_choice_task_main.or";
    auto generic_aggregate_choice_task_ir = run_emit_llvm(app, generic_aggregate_choice_task_path);
    assert_success_with_stdout_contains(
        generic_aggregate_choice_task_ir,
        {
            "%record.Pair = type { i32, i32 }",
            "%pending.task.env = alloca { i32, i32, i32, i32 }",
            "%pending.task.result = alloca { i32, [16 x i8] }",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.20.0, ptr %pending.task.env, ptr %pending.task.result, i64 20, ptr @__orison_task_cleanup.main.20.0)",
            "%tmp8 = insertvalue { i32, [16 x i8] } undef, i32 1, 0",
            "%tmp11 = insertvalue { %record.Pair, %record.Pair } undef, %record.Pair %tmp10, 0",
            "%tmp14 = insertvalue { %record.Pair, %record.Pair } %tmp11, %record.Pair %tmp13, 1",
            "store { %record.Pair, %record.Pair } %tmp14, ptr %tmp15, align 8",
            "%tmp16 = load [16 x i8], ptr %tmp15, align 8",
            "store { i32, [16 x i8] } %tmp17, ptr %result_storage",
            "load { i32, [16 x i8] }, ptr %pending.task.result",
            "load { %record.Pair, %record.Pair }, ptr %tmp12, align 8",
            "extractvalue { %record.Pair, %record.Pair } %tmp13, 0",
            "extractvalue { %record.Pair, %record.Pair } %tmp13, 1",
            "getelementptr %record.Pair, ptr %left.addr, i32 0, i32 0",
            "getelementptr %record.Pair, ptr %left.addr, i32 0, i32 1",
            "getelementptr %record.Pair, ptr %right.addr, i32 0, i32 0",
            "getelementptr %record.Pair, ptr %right.addr, i32 0, i32 1",
            "@__orison_method.examples.concurrencygenericaggregatechoicetask.Result_Pair_.placeholder",
        }
    );
    auto generic_aggregate_choice_task = run_program(app, generic_aggregate_choice_task_path);
    assert(generic_aggregate_choice_task.exit_code == 0);
    assert(generic_aggregate_choice_task.stdout_text.empty());
    assert(generic_aggregate_choice_task.stderr_text.empty());

    auto generic_aggregate_choice_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_generic_aggregate_choice_thread_main.or";
    auto generic_aggregate_choice_thread_ir = run_emit_llvm(app, generic_aggregate_choice_thread_path);
    assert_success_with_stdout_contains(
        generic_aggregate_choice_thread_ir,
        {
            "%record.Pair = type { i32, i32 }",
            "%worker.thread.env = alloca { i32, i32, i32, i32 }",
            "%worker.thread.result = alloca { i32, [16 x i8] }",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.20.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 20, ptr @__orison_thread_cleanup.main.20.0)",
            "%tmp8 = insertvalue { i32, [16 x i8] } undef, i32 1, 0",
            "%tmp11 = insertvalue { %record.Pair, %record.Pair } undef, %record.Pair %tmp10, 0",
            "%tmp14 = insertvalue { %record.Pair, %record.Pair } %tmp11, %record.Pair %tmp13, 1",
            "store { %record.Pair, %record.Pair } %tmp14, ptr %tmp15, align 8",
            "%tmp16 = load [16 x i8], ptr %tmp15, align 8",
            "store { i32, [16 x i8] } %tmp17, ptr %result_storage",
            "load { i32, [16 x i8] }, ptr %worker.thread.result",
            "load { %record.Pair, %record.Pair }, ptr %tmp12, align 8",
            "extractvalue { %record.Pair, %record.Pair } %tmp13, 0",
            "extractvalue { %record.Pair, %record.Pair } %tmp13, 1",
            "getelementptr %record.Pair, ptr %left.addr, i32 0, i32 0",
            "getelementptr %record.Pair, ptr %left.addr, i32 0, i32 1",
            "getelementptr %record.Pair, ptr %right.addr, i32 0, i32 0",
            "getelementptr %record.Pair, ptr %right.addr, i32 0, i32 1",
            "@__orison_method.examples.concurrencygenericaggregatechoicethread.Result_Pair_.placeholder",
        }
    );
    auto generic_aggregate_choice_thread = run_program(app, generic_aggregate_choice_thread_path);
    assert(generic_aggregate_choice_thread.exit_code == 0);
    assert(generic_aggregate_choice_thread.stdout_text.empty());
    assert(generic_aggregate_choice_thread.stderr_text.empty());

    auto generic_array_choice_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_generic_array_choice_task_main.or";
    auto generic_array_choice_task_ir = run_emit_llvm(app, generic_array_choice_task_path);
    assert_success_with_stdout_contains(
        generic_array_choice_task_ir,
        {
            "%pending.task.env = alloca { i32, i32, i32, i32 }",
            "%pending.task.result = alloca { i32, [16 x i8] }",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.16.0, ptr %pending.task.env, ptr %pending.task.result, i64 20, ptr @__orison_task_cleanup.main.16.0)",
            "%tmp9 = insertvalue [2 x i32] undef, i32 %tmp1, 0",
            "%tmp11 = insertvalue { [2 x i32], [2 x i32] } undef, [2 x i32] %tmp10, 0",
            "%tmp14 = insertvalue { [2 x i32], [2 x i32] } %tmp11, [2 x i32] %tmp13, 1",
            "store { [2 x i32], [2 x i32] } %tmp14, ptr %tmp15, align 8",
            "%tmp16 = load [16 x i8], ptr %tmp15, align 8",
            "store { i32, [16 x i8] } %tmp17, ptr %result_storage",
            "load { i32, [16 x i8] }, ptr %pending.task.result",
            "load { [2 x i32], [2 x i32] }, ptr %tmp12, align 8",
            "extractvalue { [2 x i32], [2 x i32] } %tmp13, 0",
            "extractvalue { [2 x i32], [2 x i32] } %tmp13, 1",
            "getelementptr [2 x i32], ptr %left.addr, i64 0, i64 0",
            "getelementptr [2 x i32], ptr %left.addr, i64 0, i64 1",
            "getelementptr [2 x i32], ptr %right.addr, i64 0, i64 0",
            "getelementptr [2 x i32], ptr %right.addr, i64 0, i64 1",
            "@__orison_method.examples.concurrencygenericarraychoicetask.Result_Array_UInt32__2__.placeholder",
        }
    );
    auto generic_array_choice_task = run_program(app, generic_array_choice_task_path);
    assert(generic_array_choice_task.exit_code == 0);
    assert(generic_array_choice_task.stdout_text.empty());
    assert(generic_array_choice_task.stderr_text.empty());

    auto generic_array_choice_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_generic_array_choice_thread_main.or";
    auto generic_array_choice_thread_ir = run_emit_llvm(app, generic_array_choice_thread_path);
    assert_success_with_stdout_contains(
        generic_array_choice_thread_ir,
        {
            "%worker.thread.env = alloca { i32, i32, i32, i32 }",
            "%worker.thread.result = alloca { i32, [16 x i8] }",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.16.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 20, ptr @__orison_thread_cleanup.main.16.0)",
            "%tmp9 = insertvalue [2 x i32] undef, i32 %tmp1, 0",
            "%tmp11 = insertvalue { [2 x i32], [2 x i32] } undef, [2 x i32] %tmp10, 0",
            "%tmp14 = insertvalue { [2 x i32], [2 x i32] } %tmp11, [2 x i32] %tmp13, 1",
            "store { [2 x i32], [2 x i32] } %tmp14, ptr %tmp15, align 8",
            "%tmp16 = load [16 x i8], ptr %tmp15, align 8",
            "store { i32, [16 x i8] } %tmp17, ptr %result_storage",
            "load { i32, [16 x i8] }, ptr %worker.thread.result",
            "load { [2 x i32], [2 x i32] }, ptr %tmp12, align 8",
            "extractvalue { [2 x i32], [2 x i32] } %tmp13, 0",
            "extractvalue { [2 x i32], [2 x i32] } %tmp13, 1",
            "getelementptr [2 x i32], ptr %left.addr, i64 0, i64 0",
            "getelementptr [2 x i32], ptr %left.addr, i64 0, i64 1",
            "getelementptr [2 x i32], ptr %right.addr, i64 0, i64 0",
            "getelementptr [2 x i32], ptr %right.addr, i64 0, i64 1",
            "@__orison_method.examples.concurrencygenericarraychoicethread.Result_Array_UInt32__2__.placeholder",
        }
    );
    auto generic_array_choice_thread = run_program(app, generic_array_choice_thread_path);
    assert(generic_array_choice_thread.exit_code == 0);
    assert(generic_array_choice_thread.stdout_text.empty());
    assert(generic_array_choice_thread.stderr_text.empty());

    auto generic_nested_array_choice_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_generic_nested_array_choice_task_main.or";
    auto generic_nested_array_choice_task_ir = run_emit_llvm(app, generic_nested_array_choice_task_path);
    assert_success_with_stdout_contains(
        generic_nested_array_choice_task_ir,
        {
            "%pending.task.env = alloca { i32, i32, i32, i32, i32, i32, i32, i32 }",
            "%pending.task.result = alloca { i32, [32 x i8] }",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.20.0, ptr %pending.task.env, ptr %pending.task.result, i64 36, ptr @__orison_task_cleanup.main.20.0)",
            "%tmp19 = insertvalue [2 x [2 x i32]] undef, [2 x i32] %tmp18, 0",
            "%tmp23 = insertvalue { [2 x [2 x i32]], [2 x [2 x i32]] } undef, [2 x [2 x i32]] %tmp22, 0",
            "%tmp30 = insertvalue { [2 x [2 x i32]], [2 x [2 x i32]] } %tmp23, [2 x [2 x i32]] %tmp29, 1",
            "store { [2 x [2 x i32]], [2 x [2 x i32]] } %tmp30, ptr %tmp31, align 8",
            "%tmp32 = load [32 x i8], ptr %tmp31, align 8",
            "store { i32, [32 x i8] } %tmp33, ptr %result_storage",
            "load { i32, [32 x i8] }, ptr %pending.task.result",
            "load { [2 x [2 x i32]], [2 x [2 x i32]] }, ptr %tmp16, align 8",
            "extractvalue { [2 x [2 x i32]], [2 x [2 x i32]] } %tmp17, 0",
            "extractvalue { [2 x [2 x i32]], [2 x [2 x i32]] } %tmp17, 1",
            "getelementptr [2 x [2 x i32]], ptr %left.addr, i64 0, i64 0",
            "getelementptr [2 x [2 x i32]], ptr %left.addr, i64 0, i64 1",
            "getelementptr [2 x [2 x i32]], ptr %right.addr, i64 0, i64 0",
            "getelementptr [2 x [2 x i32]], ptr %right.addr, i64 0, i64 1",
            "@__orison_method.examples.concurrencygenericnestedarraychoicetask.Result_Array_Array_UInt32__2___2__.placeholder",
        }
    );
    auto generic_nested_array_choice_task = run_program(app, generic_nested_array_choice_task_path);
    assert(generic_nested_array_choice_task.exit_code == 0);
    assert(generic_nested_array_choice_task.stdout_text.empty());
    assert(generic_nested_array_choice_task.stderr_text.empty());

    auto generic_nested_array_choice_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_generic_nested_array_choice_thread_main.or";
    auto generic_nested_array_choice_thread_ir = run_emit_llvm(app, generic_nested_array_choice_thread_path);
    assert_success_with_stdout_contains(
        generic_nested_array_choice_thread_ir,
        {
            "%worker.thread.env = alloca { i32, i32, i32, i32, i32, i32, i32, i32 }",
            "%worker.thread.result = alloca { i32, [32 x i8] }",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.20.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 36, ptr @__orison_thread_cleanup.main.20.0)",
            "%tmp19 = insertvalue [2 x [2 x i32]] undef, [2 x i32] %tmp18, 0",
            "%tmp23 = insertvalue { [2 x [2 x i32]], [2 x [2 x i32]] } undef, [2 x [2 x i32]] %tmp22, 0",
            "%tmp30 = insertvalue { [2 x [2 x i32]], [2 x [2 x i32]] } %tmp23, [2 x [2 x i32]] %tmp29, 1",
            "store { [2 x [2 x i32]], [2 x [2 x i32]] } %tmp30, ptr %tmp31, align 8",
            "%tmp32 = load [32 x i8], ptr %tmp31, align 8",
            "store { i32, [32 x i8] } %tmp33, ptr %result_storage",
            "load { i32, [32 x i8] }, ptr %worker.thread.result",
            "load { [2 x [2 x i32]], [2 x [2 x i32]] }, ptr %tmp16, align 8",
            "extractvalue { [2 x [2 x i32]], [2 x [2 x i32]] } %tmp17, 0",
            "extractvalue { [2 x [2 x i32]], [2 x [2 x i32]] } %tmp17, 1",
            "getelementptr [2 x [2 x i32]], ptr %left.addr, i64 0, i64 0",
            "getelementptr [2 x [2 x i32]], ptr %left.addr, i64 0, i64 1",
            "getelementptr [2 x [2 x i32]], ptr %right.addr, i64 0, i64 0",
            "getelementptr [2 x [2 x i32]], ptr %right.addr, i64 0, i64 1",
            "@__orison_method.examples.concurrencygenericnestedarraychoicethread.Result_Array_Array_UInt32__2___2__.placeholder",
        }
    );
    auto generic_nested_array_choice_thread = run_program(app, generic_nested_array_choice_thread_path);
    assert(generic_nested_array_choice_thread.exit_code == 0);
    assert(generic_nested_array_choice_thread.stdout_text.empty());
    assert(generic_nested_array_choice_thread.stderr_text.empty());

    auto generic_record_array_choice_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_generic_record_array_choice_task_main.or";
    auto generic_record_array_choice_task_ir = run_emit_llvm(app, generic_record_array_choice_task_path);
    assert_success_with_stdout_contains(
        generic_record_array_choice_task_ir,
        {
            "%record.Pair = type { i32, i32 }",
            "%pending.task.env = alloca { i32, i32, i32, i32, i32, i32, i32, i32 }",
            "%pending.task.result = alloca { i32, [32 x i8] }",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.24.0, ptr %pending.task.env, ptr %pending.task.result, i64 36, ptr @__orison_task_cleanup.main.24.0)",
            "%tmp19 = insertvalue [2 x %record.Pair] undef, %record.Pair %tmp18, 0",
            "%tmp23 = insertvalue { [2 x %record.Pair], [2 x %record.Pair] } undef, [2 x %record.Pair] %tmp22, 0",
            "%tmp30 = insertvalue { [2 x %record.Pair], [2 x %record.Pair] } %tmp23, [2 x %record.Pair] %tmp29, 1",
            "store { [2 x %record.Pair], [2 x %record.Pair] } %tmp30, ptr %tmp31, align 8",
            "%tmp32 = load [32 x i8], ptr %tmp31, align 8",
            "store { i32, [32 x i8] } %tmp33, ptr %result_storage",
            "load { i32, [32 x i8] }, ptr %pending.task.result",
            "load { [2 x %record.Pair], [2 x %record.Pair] }, ptr %tmp16, align 8",
            "extractvalue { [2 x %record.Pair], [2 x %record.Pair] } %tmp17, 0",
            "extractvalue { [2 x %record.Pair], [2 x %record.Pair] } %tmp17, 1",
            "getelementptr [2 x %record.Pair], ptr %left.addr, i64 0, i64 0",
            "getelementptr [2 x %record.Pair], ptr %left.addr, i64 0, i64 1",
            "getelementptr [2 x %record.Pair], ptr %right.addr, i64 0, i64 0",
            "getelementptr [2 x %record.Pair], ptr %right.addr, i64 0, i64 1",
            "getelementptr %record.Pair, ptr %tmp20, i32 0, i32 0",
            "getelementptr %record.Pair, ptr %tmp47, i32 0, i32 1",
            "@__orison_method.examples.concurrencygenericrecordarraychoicetask.Result_Array_Pair__2__.placeholder",
        }
    );
    auto generic_record_array_choice_task = run_program(app, generic_record_array_choice_task_path);
    assert(generic_record_array_choice_task.exit_code == 0);
    assert(generic_record_array_choice_task.stdout_text.empty());
    assert(generic_record_array_choice_task.stderr_text.empty());

    auto generic_record_array_choice_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_generic_record_array_choice_thread_main.or";
    auto generic_record_array_choice_thread_ir = run_emit_llvm(app, generic_record_array_choice_thread_path);
    assert_success_with_stdout_contains(
        generic_record_array_choice_thread_ir,
        {
            "%record.Pair = type { i32, i32 }",
            "%worker.thread.env = alloca { i32, i32, i32, i32, i32, i32, i32, i32 }",
            "%worker.thread.result = alloca { i32, [32 x i8] }",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.24.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 36, ptr @__orison_thread_cleanup.main.24.0)",
            "%tmp19 = insertvalue [2 x %record.Pair] undef, %record.Pair %tmp18, 0",
            "%tmp23 = insertvalue { [2 x %record.Pair], [2 x %record.Pair] } undef, [2 x %record.Pair] %tmp22, 0",
            "%tmp30 = insertvalue { [2 x %record.Pair], [2 x %record.Pair] } %tmp23, [2 x %record.Pair] %tmp29, 1",
            "store { [2 x %record.Pair], [2 x %record.Pair] } %tmp30, ptr %tmp31, align 8",
            "%tmp32 = load [32 x i8], ptr %tmp31, align 8",
            "store { i32, [32 x i8] } %tmp33, ptr %result_storage",
            "load { i32, [32 x i8] }, ptr %worker.thread.result",
            "load { [2 x %record.Pair], [2 x %record.Pair] }, ptr %tmp16, align 8",
            "extractvalue { [2 x %record.Pair], [2 x %record.Pair] } %tmp17, 0",
            "extractvalue { [2 x %record.Pair], [2 x %record.Pair] } %tmp17, 1",
            "getelementptr [2 x %record.Pair], ptr %left.addr, i64 0, i64 0",
            "getelementptr [2 x %record.Pair], ptr %left.addr, i64 0, i64 1",
            "getelementptr [2 x %record.Pair], ptr %right.addr, i64 0, i64 0",
            "getelementptr [2 x %record.Pair], ptr %right.addr, i64 0, i64 1",
            "getelementptr %record.Pair, ptr %tmp20, i32 0, i32 0",
            "getelementptr %record.Pair, ptr %tmp47, i32 0, i32 1",
            "@__orison_method.examples.concurrencygenericrecordarraychoicethread.Result_Array_Pair__2__.placeholder",
        }
    );
    auto generic_record_array_choice_thread = run_program(app, generic_record_array_choice_thread_path);
    assert(generic_record_array_choice_thread.exit_code == 0);
    assert(generic_record_array_choice_thread.stdout_text.empty());
    assert(generic_record_array_choice_thread.stderr_text.empty());

    auto generic_array_field_record_choice_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_generic_array_field_record_choice_task_main.or";
    auto generic_array_field_record_choice_task_ir = run_emit_llvm(app, generic_array_field_record_choice_task_path);
    assert_success_with_stdout_contains(
        generic_array_field_record_choice_task_ir,
        {
            "%record.Batch = type { [2 x i32], i32 }",
            "%pending.task.env = alloca { i32, i32, i32, i32, i32, i32 }",
            "%pending.task.result = alloca { i32, [24 x i8] }",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.22.0, ptr %pending.task.env, ptr %pending.task.result, i64 28, ptr @__orison_task_cleanup.main.22.0)",
            "%tmp15 = insertvalue %record.Batch undef, [2 x i32] %tmp14, 0",
            "%tmp17 = insertvalue { %record.Batch, %record.Batch } undef, %record.Batch %tmp16, 0",
            "%tmp22 = insertvalue { %record.Batch, %record.Batch } %tmp17, %record.Batch %tmp21, 1",
            "store { %record.Batch, %record.Batch } %tmp22, ptr %tmp23, align 8",
            "%tmp24 = load [24 x i8], ptr %tmp23, align 8",
            "store { i32, [24 x i8] } %tmp25, ptr %result_storage",
            "load { i32, [24 x i8] }, ptr %pending.task.result",
            "load { %record.Batch, %record.Batch }, ptr %tmp14, align 8",
            "extractvalue { %record.Batch, %record.Batch } %tmp15, 0",
            "extractvalue { %record.Batch, %record.Batch } %tmp15, 1",
            "getelementptr %record.Batch, ptr %left.addr, i32 0, i32 0",
            "getelementptr [2 x i32], ptr %tmp18, i64 0, i64 0",
            "getelementptr %record.Batch, ptr %left.addr, i32 0, i32 1",
            "getelementptr %record.Batch, ptr %right.addr, i32 0, i32 0",
            "getelementptr [2 x i32], ptr %tmp32, i64 0, i64 1",
            "getelementptr %record.Batch, ptr %right.addr, i32 0, i32 1",
            "@__orison_method.examples.concurrencygenericarrayfieldrecordchoicetask.Result_Batch_.placeholder",
        }
    );
    auto generic_array_field_record_choice_task = run_program(app, generic_array_field_record_choice_task_path);
    assert(generic_array_field_record_choice_task.exit_code == 0);
    assert(generic_array_field_record_choice_task.stdout_text.empty());
    assert(generic_array_field_record_choice_task.stderr_text.empty());

    auto generic_array_field_record_choice_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_generic_array_field_record_choice_thread_main.or";
    auto generic_array_field_record_choice_thread_ir = run_emit_llvm(app, generic_array_field_record_choice_thread_path);
    assert_success_with_stdout_contains(
        generic_array_field_record_choice_thread_ir,
        {
            "%record.Batch = type { [2 x i32], i32 }",
            "%worker.thread.env = alloca { i32, i32, i32, i32, i32, i32 }",
            "%worker.thread.result = alloca { i32, [24 x i8] }",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.22.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 28, ptr @__orison_thread_cleanup.main.22.0)",
            "%tmp15 = insertvalue %record.Batch undef, [2 x i32] %tmp14, 0",
            "%tmp17 = insertvalue { %record.Batch, %record.Batch } undef, %record.Batch %tmp16, 0",
            "%tmp22 = insertvalue { %record.Batch, %record.Batch } %tmp17, %record.Batch %tmp21, 1",
            "store { %record.Batch, %record.Batch } %tmp22, ptr %tmp23, align 8",
            "%tmp24 = load [24 x i8], ptr %tmp23, align 8",
            "store { i32, [24 x i8] } %tmp25, ptr %result_storage",
            "load { i32, [24 x i8] }, ptr %worker.thread.result",
            "load { %record.Batch, %record.Batch }, ptr %tmp14, align 8",
            "extractvalue { %record.Batch, %record.Batch } %tmp15, 0",
            "extractvalue { %record.Batch, %record.Batch } %tmp15, 1",
            "getelementptr %record.Batch, ptr %left.addr, i32 0, i32 0",
            "getelementptr [2 x i32], ptr %tmp18, i64 0, i64 0",
            "getelementptr %record.Batch, ptr %left.addr, i32 0, i32 1",
            "getelementptr %record.Batch, ptr %right.addr, i32 0, i32 0",
            "getelementptr [2 x i32], ptr %tmp32, i64 0, i64 1",
            "getelementptr %record.Batch, ptr %right.addr, i32 0, i32 1",
            "@__orison_method.examples.concurrencygenericarrayfieldrecordchoicethread.Result_Batch_.placeholder",
        }
    );
    auto generic_array_field_record_choice_thread = run_program(app, generic_array_field_record_choice_thread_path);
    assert(generic_array_field_record_choice_thread.exit_code == 0);
    assert(generic_array_field_record_choice_thread.stdout_text.empty());
    assert(generic_array_field_record_choice_thread.stderr_text.empty());

    auto generic_record_array_field_record_choice_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_generic_record_array_field_record_choice_task_main.or";
    auto generic_record_array_field_record_choice_task_ir =
        run_emit_llvm(app, generic_record_array_field_record_choice_task_path);
    assert_success_with_stdout_contains(
        generic_record_array_field_record_choice_task_ir,
        {
            "%record.Pair = type { i32, i32 }",
            "%record.Batch = type { [2 x %record.Pair], i32 }",
            "%pending.task.env = alloca { i32, i32, i32, i32, i32, i32, i32, i32, i32, i32 }",
            "%pending.task.result = alloca { i32, [40 x i8] }",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.30.0, ptr %pending.task.env, ptr %pending.task.result, i64 44, ptr @__orison_task_cleanup.main.30.0)",
            "%tmp27 = insertvalue %record.Batch undef, [2 x %record.Pair] %tmp26, 0",
            "%tmp29 = insertvalue { %record.Batch, %record.Batch } undef, %record.Batch %tmp28, 0",
            "%tmp38 = insertvalue { %record.Batch, %record.Batch } %tmp29, %record.Batch %tmp37, 1",
            "store { %record.Batch, %record.Batch } %tmp38, ptr %tmp39, align 8",
            "%tmp40 = load [40 x i8], ptr %tmp39, align 8",
            "store { i32, [40 x i8] } %tmp41, ptr %result_storage",
            "load { i32, [40 x i8] }, ptr %pending.task.result",
            "load { %record.Batch, %record.Batch }, ptr %tmp18, align 8",
            "extractvalue { %record.Batch, %record.Batch } %tmp19, 0",
            "extractvalue { %record.Batch, %record.Batch } %tmp19, 1",
            "getelementptr %record.Batch, ptr %left.addr, i32 0, i32 0",
            "getelementptr [2 x %record.Pair], ptr %tmp22, i64 0, i64 0",
            "getelementptr %record.Pair, ptr %tmp23, i32 0, i32 0",
            "getelementptr %record.Batch, ptr %left.addr, i32 0, i32 1",
            "getelementptr %record.Batch, ptr %right.addr, i32 0, i32 0",
            "getelementptr [2 x %record.Pair], ptr %tmp59, i64 0, i64 1",
            "getelementptr %record.Pair, ptr %tmp60, i32 0, i32 1",
            "getelementptr %record.Batch, ptr %right.addr, i32 0, i32 1",
            "@__orison_method.examples.concurrencygenericrecordarrayfieldrecordchoicetask.Result_Batch_.placeholder",
        }
    );
    auto generic_record_array_field_record_choice_task =
        run_program(app, generic_record_array_field_record_choice_task_path);
    assert(generic_record_array_field_record_choice_task.exit_code == 0);
    assert(generic_record_array_field_record_choice_task.stdout_text.empty());
    assert(generic_record_array_field_record_choice_task.stderr_text.empty());

    auto generic_record_array_field_record_choice_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_generic_record_array_field_record_choice_thread_main.or";
    auto generic_record_array_field_record_choice_thread_ir =
        run_emit_llvm(app, generic_record_array_field_record_choice_thread_path);
    assert_success_with_stdout_contains(
        generic_record_array_field_record_choice_thread_ir,
        {
            "%record.Pair = type { i32, i32 }",
            "%record.Batch = type { [2 x %record.Pair], i32 }",
            "%worker.thread.env = alloca { i32, i32, i32, i32, i32, i32, i32, i32, i32, i32 }",
            "%worker.thread.result = alloca { i32, [40 x i8] }",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.30.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 44, ptr @__orison_thread_cleanup.main.30.0)",
            "%tmp27 = insertvalue %record.Batch undef, [2 x %record.Pair] %tmp26, 0",
            "%tmp29 = insertvalue { %record.Batch, %record.Batch } undef, %record.Batch %tmp28, 0",
            "%tmp38 = insertvalue { %record.Batch, %record.Batch } %tmp29, %record.Batch %tmp37, 1",
            "store { %record.Batch, %record.Batch } %tmp38, ptr %tmp39, align 8",
            "%tmp40 = load [40 x i8], ptr %tmp39, align 8",
            "store { i32, [40 x i8] } %tmp41, ptr %result_storage",
            "load { i32, [40 x i8] }, ptr %worker.thread.result",
            "load { %record.Batch, %record.Batch }, ptr %tmp18, align 8",
            "extractvalue { %record.Batch, %record.Batch } %tmp19, 0",
            "extractvalue { %record.Batch, %record.Batch } %tmp19, 1",
            "getelementptr %record.Batch, ptr %left.addr, i32 0, i32 0",
            "getelementptr [2 x %record.Pair], ptr %tmp22, i64 0, i64 0",
            "getelementptr %record.Pair, ptr %tmp23, i32 0, i32 0",
            "getelementptr %record.Batch, ptr %left.addr, i32 0, i32 1",
            "getelementptr %record.Batch, ptr %right.addr, i32 0, i32 0",
            "getelementptr [2 x %record.Pair], ptr %tmp59, i64 0, i64 1",
            "getelementptr %record.Pair, ptr %tmp60, i32 0, i32 1",
            "getelementptr %record.Batch, ptr %right.addr, i32 0, i32 1",
            "@__orison_method.examples.concurrencygenericrecordarrayfieldrecordchoicethread.Result_Batch_.placeholder",
        }
    );
    auto generic_record_array_field_record_choice_thread =
        run_program(app, generic_record_array_field_record_choice_thread_path);
    assert(generic_record_array_field_record_choice_thread.exit_code == 0);
    assert(generic_record_array_field_record_choice_thread.stdout_text.empty());
    assert(generic_record_array_field_record_choice_thread.stderr_text.empty());

    auto generic_nested_record_array_field_record_choice_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_generic_nested_record_array_field_record_choice_task_main.or";
    auto generic_nested_record_array_field_record_choice_task_ir =
        run_emit_llvm(app, generic_nested_record_array_field_record_choice_task_path);
    assert_success_with_stdout_contains(
        generic_nested_record_array_field_record_choice_task_ir,
        {
            "%record.Pair = type { i32, i32 }",
            "%record.Batch = type { [2 x [2 x %record.Pair]] }",
            "%pending.task.env = alloca { i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32 }",
            "%pending.task.result = alloca { i32, [64 x i8] }",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.35.0, ptr %pending.task.env, ptr %pending.task.result, i64 68, ptr @__orison_task_cleanup.main.35.0)",
            "%tmp47 = insertvalue %record.Batch undef, [2 x [2 x %record.Pair]] %tmp46, 0",
            "%tmp48 = insertvalue { %record.Batch, %record.Batch } undef, %record.Batch %tmp47, 0",
            "%tmp64 = insertvalue { %record.Batch, %record.Batch } %tmp48, %record.Batch %tmp63, 1",
            "store { %record.Batch, %record.Batch } %tmp64, ptr %tmp65, align 8",
            "%tmp66 = load [64 x i8], ptr %tmp65, align 8",
            "store { i32, [64 x i8] } %tmp67, ptr %result_storage",
            "load { i32, [64 x i8] }, ptr %pending.task.result",
            "load { %record.Batch, %record.Batch }, ptr %tmp24, align 8",
            "extractvalue { %record.Batch, %record.Batch } %tmp25, 0",
            "extractvalue { %record.Batch, %record.Batch } %tmp25, 1",
            "getelementptr %record.Batch, ptr %left.addr, i32 0, i32 0",
            "getelementptr [2 x [2 x %record.Pair]], ptr %tmp28, i64 0, i64 0",
            "getelementptr [2 x %record.Pair], ptr %tmp29, i64 0, i64 0",
            "getelementptr %record.Pair, ptr %tmp30, i32 0, i32 0",
            "getelementptr %record.Batch, ptr %right.addr, i32 0, i32 0",
            "getelementptr [2 x [2 x %record.Pair]], ptr %tmp117, i64 0, i64 1",
            "getelementptr [2 x %record.Pair], ptr %tmp118, i64 0, i64 1",
            "getelementptr %record.Pair, ptr %tmp119, i32 0, i32 1",
            "@__orison_method.examples.concurrencygenericnestedrecordarrayfieldrecordchoicetask.Result_Batch_.placeholder",
        }
    );
    auto generic_nested_record_array_field_record_choice_task =
        run_program(app, generic_nested_record_array_field_record_choice_task_path);
    assert(generic_nested_record_array_field_record_choice_task.exit_code == 0);
    assert(generic_nested_record_array_field_record_choice_task.stdout_text.empty());
    assert(generic_nested_record_array_field_record_choice_task.stderr_text.empty());

    auto generic_nested_record_array_field_record_choice_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_generic_nested_record_array_field_record_choice_thread_main.or";
    auto generic_nested_record_array_field_record_choice_thread_ir =
        run_emit_llvm(app, generic_nested_record_array_field_record_choice_thread_path);
    assert_success_with_stdout_contains(
        generic_nested_record_array_field_record_choice_thread_ir,
        {
            "%record.Pair = type { i32, i32 }",
            "%record.Batch = type { [2 x [2 x %record.Pair]] }",
            "%worker.thread.env = alloca { i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32 }",
            "%worker.thread.result = alloca { i32, [64 x i8] }",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.35.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 68, ptr @__orison_thread_cleanup.main.35.0)",
            "%tmp47 = insertvalue %record.Batch undef, [2 x [2 x %record.Pair]] %tmp46, 0",
            "%tmp48 = insertvalue { %record.Batch, %record.Batch } undef, %record.Batch %tmp47, 0",
            "%tmp64 = insertvalue { %record.Batch, %record.Batch } %tmp48, %record.Batch %tmp63, 1",
            "store { %record.Batch, %record.Batch } %tmp64, ptr %tmp65, align 8",
            "%tmp66 = load [64 x i8], ptr %tmp65, align 8",
            "store { i32, [64 x i8] } %tmp67, ptr %result_storage",
            "load { i32, [64 x i8] }, ptr %worker.thread.result",
            "load { %record.Batch, %record.Batch }, ptr %tmp24, align 8",
            "extractvalue { %record.Batch, %record.Batch } %tmp25, 0",
            "extractvalue { %record.Batch, %record.Batch } %tmp25, 1",
            "getelementptr %record.Batch, ptr %left.addr, i32 0, i32 0",
            "getelementptr [2 x [2 x %record.Pair]], ptr %tmp28, i64 0, i64 0",
            "getelementptr [2 x %record.Pair], ptr %tmp29, i64 0, i64 0",
            "getelementptr %record.Pair, ptr %tmp30, i32 0, i32 0",
            "getelementptr %record.Batch, ptr %right.addr, i32 0, i32 0",
            "getelementptr [2 x [2 x %record.Pair]], ptr %tmp117, i64 0, i64 1",
            "getelementptr [2 x %record.Pair], ptr %tmp118, i64 0, i64 1",
            "getelementptr %record.Pair, ptr %tmp119, i32 0, i32 1",
            "@__orison_method.examples.concurrencygenericnestedrecordarrayfieldrecordchoicethread.Result_Batch_.placeholder",
        }
    );
    auto generic_nested_record_array_field_record_choice_thread =
        run_program(app, generic_nested_record_array_field_record_choice_thread_path);
    assert(generic_nested_record_array_field_record_choice_thread.exit_code == 0);
    assert(generic_nested_record_array_field_record_choice_thread.stdout_text.empty());
    assert(generic_nested_record_array_field_record_choice_thread.stderr_text.empty());

    auto array_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_array_task_main.or";
    auto array_task_ir = run_emit_llvm(app, array_task_path);
    assert_success_with_stdout_contains(
        array_task_ir,
        {
            "%pending.task.env = alloca { i32, i32 }",
            "%pending.task.result = alloca [2 x i32]",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.10.0, ptr %pending.task.env, ptr %pending.task.result, i64 8, ptr @__orison_task_cleanup.main.10.0)",
            "%tmp4 = insertvalue [2 x i32] undef, i32 %tmp1, 0",
            "%tmp5 = insertvalue [2 x i32] %tmp4, i32 %tmp3, 1",
            "store [2 x i32] %tmp5, ptr %result_storage",
            "load [2 x i32], ptr %pending.task.result",
            "getelementptr [2 x i32], ptr %result.addr, i64 0, i64 0",
            "getelementptr [2 x i32], ptr %result.addr, i64 0, i64 1",
        }
    );
    auto array_task = run_program(app, array_task_path);
    assert(array_task.exit_code == 0);
    assert(array_task.stdout_text.empty());
    assert(array_task.stderr_text.empty());

    auto array_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_array_thread_main.or";
    auto array_thread_ir = run_emit_llvm(app, array_thread_path);
    assert_success_with_stdout_contains(
        array_thread_ir,
        {
            "%worker.thread.env = alloca { i32, i32 }",
            "%worker.thread.result = alloca [2 x i32]",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.10.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 8, ptr @__orison_thread_cleanup.main.10.0)",
            "%tmp4 = insertvalue [2 x i32] undef, i32 %tmp1, 0",
            "%tmp5 = insertvalue [2 x i32] %tmp4, i32 %tmp3, 1",
            "store [2 x i32] %tmp5, ptr %result_storage",
            "load [2 x i32], ptr %worker.thread.result",
            "getelementptr [2 x i32], ptr %result.addr, i64 0, i64 0",
            "getelementptr [2 x i32], ptr %result.addr, i64 0, i64 1",
        }
    );
    auto array_thread = run_program(app, array_thread_path);
    assert(array_thread.exit_code == 0);
    assert(array_thread.stdout_text.empty());
    assert(array_thread.stderr_text.empty());

    auto nested_array_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_nested_array_task_main.or";
    auto nested_array_task_ir = run_emit_llvm(app, nested_array_task_path);
    assert_success_with_stdout_contains(
        nested_array_task_ir,
        {
            "%pending.task.env = alloca { i32, i32, i32, i32 }",
            "%pending.task.result = alloca [2 x [2 x i32]]",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.12.0, ptr %pending.task.env, ptr %pending.task.result, i64 16, ptr @__orison_task_cleanup.main.12.0)",
            "%tmp10 = insertvalue [2 x [2 x i32]] undef, [2 x i32] %tmp9, 0",
            "%tmp13 = insertvalue [2 x [2 x i32]] %tmp10, [2 x i32] %tmp12, 1",
            "store [2 x [2 x i32]] %tmp13, ptr %result_storage",
            "load [2 x [2 x i32]], ptr %pending.task.result",
            "getelementptr [2 x [2 x i32]], ptr %result.addr, i64 0, i64 0",
            "getelementptr [2 x [2 x i32]], ptr %result.addr, i64 0, i64 1",
            "getelementptr [2 x i32], ptr %tmp6, i64 0, i64 0",
            "getelementptr [2 x i32], ptr %tmp17, i64 0, i64 1",
        }
    );
    auto nested_array_task = run_program(app, nested_array_task_path);
    assert(nested_array_task.exit_code == 0);
    assert(nested_array_task.stdout_text.empty());
    assert(nested_array_task.stderr_text.empty());

    auto nested_array_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_nested_array_thread_main.or";
    auto nested_array_thread_ir = run_emit_llvm(app, nested_array_thread_path);
    assert_success_with_stdout_contains(
        nested_array_thread_ir,
        {
            "%worker.thread.env = alloca { i32, i32, i32, i32 }",
            "%worker.thread.result = alloca [2 x [2 x i32]]",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.12.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 16, ptr @__orison_thread_cleanup.main.12.0)",
            "%tmp10 = insertvalue [2 x [2 x i32]] undef, [2 x i32] %tmp9, 0",
            "%tmp13 = insertvalue [2 x [2 x i32]] %tmp10, [2 x i32] %tmp12, 1",
            "store [2 x [2 x i32]] %tmp13, ptr %result_storage",
            "load [2 x [2 x i32]], ptr %worker.thread.result",
            "getelementptr [2 x [2 x i32]], ptr %result.addr, i64 0, i64 0",
            "getelementptr [2 x [2 x i32]], ptr %result.addr, i64 0, i64 1",
            "getelementptr [2 x i32], ptr %tmp6, i64 0, i64 0",
            "getelementptr [2 x i32], ptr %tmp17, i64 0, i64 1",
        }
    );
    auto nested_array_thread = run_program(app, nested_array_thread_path);
    assert(nested_array_thread.exit_code == 0);
    assert(nested_array_thread.stdout_text.empty());
    assert(nested_array_thread.stderr_text.empty());

    auto record_array_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_record_array_task_main.or";
    auto record_array_task_ir = run_emit_llvm(app, record_array_task_path);
    assert_success_with_stdout_contains(
        record_array_task_ir,
        {
            "%record.Pair = type { i32, i32 }",
            "%pending.task.env = alloca { i32, i32, i32, i32 }",
            "%pending.task.result = alloca [2 x %record.Pair]",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.16.0, ptr %pending.task.env, ptr %pending.task.result, i64 16, ptr @__orison_task_cleanup.main.16.0)",
            "%tmp8 = insertvalue %record.Pair undef, i32 %tmp1, 0",
            "%tmp10 = insertvalue [2 x %record.Pair] undef, %record.Pair %tmp9, 0",
            "%tmp13 = insertvalue [2 x %record.Pair] %tmp10, %record.Pair %tmp12, 1",
            "store [2 x %record.Pair] %tmp13, ptr %result_storage",
            "load [2 x %record.Pair], ptr %pending.task.result",
            "getelementptr [2 x %record.Pair], ptr %result.addr, i64 0, i64 0",
            "getelementptr [2 x %record.Pair], ptr %result.addr, i64 0, i64 1",
            "getelementptr %record.Pair, ptr %tmp6, i32 0, i32 0",
            "getelementptr %record.Pair, ptr %tmp17, i32 0, i32 1",
        }
    );
    auto record_array_task = run_program(app, record_array_task_path);
    assert(record_array_task.exit_code == 0);
    assert(record_array_task.stdout_text.empty());
    assert(record_array_task.stderr_text.empty());

    auto record_array_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_record_array_thread_main.or";
    auto record_array_thread_ir = run_emit_llvm(app, record_array_thread_path);
    assert_success_with_stdout_contains(
        record_array_thread_ir,
        {
            "%record.Pair = type { i32, i32 }",
            "%worker.thread.env = alloca { i32, i32, i32, i32 }",
            "%worker.thread.result = alloca [2 x %record.Pair]",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.16.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 16, ptr @__orison_thread_cleanup.main.16.0)",
            "%tmp8 = insertvalue %record.Pair undef, i32 %tmp1, 0",
            "%tmp10 = insertvalue [2 x %record.Pair] undef, %record.Pair %tmp9, 0",
            "%tmp13 = insertvalue [2 x %record.Pair] %tmp10, %record.Pair %tmp12, 1",
            "store [2 x %record.Pair] %tmp13, ptr %result_storage",
            "load [2 x %record.Pair], ptr %worker.thread.result",
            "getelementptr [2 x %record.Pair], ptr %result.addr, i64 0, i64 0",
            "getelementptr [2 x %record.Pair], ptr %result.addr, i64 0, i64 1",
            "getelementptr %record.Pair, ptr %tmp6, i32 0, i32 0",
            "getelementptr %record.Pair, ptr %tmp17, i32 0, i32 1",
        }
    );
    auto record_array_thread = run_program(app, record_array_thread_path);
    assert(record_array_thread.exit_code == 0);
    assert(record_array_thread.stdout_text.empty());
    assert(record_array_thread.stderr_text.empty());

    auto array_field_record_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_array_field_record_task_main.or";
    auto array_field_record_task_ir = run_emit_llvm(app, array_field_record_task_path);
    assert_success_with_stdout_contains(
        array_field_record_task_ir,
        {
            "%record.Batch = type { [2 x i32], i32 }",
            "%pending.task.env = alloca { i32, i32, i32 }",
            "%pending.task.result = alloca %record.Batch",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.15.0, ptr %pending.task.env, ptr %pending.task.result, i64 12, ptr @__orison_task_cleanup.main.15.0)",
            "%tmp6 = insertvalue [2 x i32] undef, i32 %tmp1, 0",
            "%tmp8 = insertvalue %record.Batch undef, [2 x i32] %tmp7, 0",
            "%tmp9 = insertvalue %record.Batch %tmp8, i32 %tmp5, 1",
            "store %record.Batch %tmp9, ptr %result_storage",
            "load %record.Batch, ptr %pending.task.result",
            "getelementptr %record.Batch, ptr %result.addr, i32 0, i32 0",
            "getelementptr [2 x i32], ptr %tmp5, i64 0, i64 0",
            "getelementptr [2 x i32], ptr %tmp8, i64 0, i64 1",
            "getelementptr %record.Batch, ptr %result.addr, i32 0, i32 1",
        }
    );
    auto array_field_record_task = run_program(app, array_field_record_task_path);
    assert(array_field_record_task.exit_code == 0);
    assert(array_field_record_task.stdout_text.empty());
    assert(array_field_record_task.stderr_text.empty());

    auto array_field_record_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_array_field_record_thread_main.or";
    auto array_field_record_thread_ir = run_emit_llvm(app, array_field_record_thread_path);
    assert_success_with_stdout_contains(
        array_field_record_thread_ir,
        {
            "%record.Batch = type { [2 x i32], i32 }",
            "%worker.thread.env = alloca { i32, i32, i32 }",
            "%worker.thread.result = alloca %record.Batch",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.15.0, ptr %worker.thread.env, ptr %worker.thread.result, i64 12, ptr @__orison_thread_cleanup.main.15.0)",
            "%tmp6 = insertvalue [2 x i32] undef, i32 %tmp1, 0",
            "%tmp8 = insertvalue %record.Batch undef, [2 x i32] %tmp7, 0",
            "%tmp9 = insertvalue %record.Batch %tmp8, i32 %tmp5, 1",
            "store %record.Batch %tmp9, ptr %result_storage",
            "load %record.Batch, ptr %worker.thread.result",
            "getelementptr %record.Batch, ptr %result.addr, i32 0, i32 0",
            "getelementptr [2 x i32], ptr %tmp5, i64 0, i64 0",
            "getelementptr [2 x i32], ptr %tmp8, i64 0, i64 1",
            "getelementptr %record.Batch, ptr %result.addr, i32 0, i32 1",
        }
    );
    auto array_field_record_thread = run_program(app, array_field_record_thread_path);
    assert(array_field_record_thread.exit_code == 0);
    assert(array_field_record_thread.stdout_text.empty());
    assert(array_field_record_thread.stderr_text.empty());

    auto repeated_capture_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_repeated_capture_task_main.or";
    auto repeated_capture_task_ir = run_emit_llvm(app, repeated_capture_task_path);
    assert_success_with_stdout_contains(
        repeated_capture_task_ir,
        {
            "%pending.task.env = alloca { i32 }",
            "store i32 %value, ptr %tmp",
            "%tmp1 = load i32, ptr %tmp0",
            "add i32 %tmp1, %tmp1",
        }
    );
    assert(repeated_capture_task_ir.stdout_text.find("%pending.task.env = alloca { i32, i32 }") == std::string::npos);
    auto repeated_capture_task = run_program(app, repeated_capture_task_path);
    assert(repeated_capture_task.exit_code == 0);
    assert(repeated_capture_task.stdout_text.empty());
    assert(repeated_capture_task.stderr_text.empty());

    auto repeated_capture_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_repeated_capture_thread_main.or";
    auto repeated_capture_thread_ir = run_emit_llvm(app, repeated_capture_thread_path);
    assert_success_with_stdout_contains(
        repeated_capture_thread_ir,
        {
            "%worker.thread.env = alloca { i32 }",
            "store i32 %value, ptr %tmp",
            "%tmp1 = load i32, ptr %tmp0",
            "add i32 %tmp1, %tmp1",
        }
    );
    assert(repeated_capture_thread_ir.stdout_text.find("%worker.thread.env = alloca { i32, i32 }") == std::string::npos);
    auto repeated_capture_thread = run_program(app, repeated_capture_thread_path);
    assert(repeated_capture_thread.exit_code == 0);
    assert(repeated_capture_thread.stdout_text.empty());
    assert(repeated_capture_thread.stderr_text.empty());

    auto statement_body_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_statement_body_task_main.or";
    auto statement_body_task_ir = run_emit_llvm(app, statement_body_task_path);
    assert_success_with_stdout_contains(
        statement_body_task_ir,
        {
            "define private void @__orison_task_thunk.main.8.0(ptr %environment, ptr %result_storage)",
            "%doubled = add i32 0, %tmp2",
            "%result.addr = alloca i32",
            "store i32 %doubled, ptr %result.addr",
            "call void @observe(i32 %tmp5)",
            "store i32 %tmp6, ptr %result_storage",
        }
    );
    auto statement_body_task = run_program(app, statement_body_task_path);
    assert(statement_body_task.exit_code == 0);
    assert(statement_body_task.stdout_text.empty());
    assert(statement_body_task.stderr_text.empty());

    auto statement_body_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_statement_body_thread_main.or";
    auto statement_body_thread_ir = run_emit_llvm(app, statement_body_thread_path);
    assert_success_with_stdout_contains(
        statement_body_thread_ir,
        {
            "define private void @__orison_thread_thunk.main.8.0(ptr %environment, ptr %result_storage)",
            "%doubled = add i32 0, %tmp2",
            "%result.addr = alloca i32",
            "store i32 %doubled, ptr %result.addr",
            "call void @observe(i32 %tmp5)",
            "store i32 %tmp6, ptr %result_storage",
        }
    );
    auto statement_body_thread = run_program(app, statement_body_thread_path);
    assert(statement_body_thread.exit_code == 0);
    assert(statement_body_thread.stdout_text.empty());
    assert(statement_body_thread.stderr_text.empty());

    auto nested_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_nested_task_main.or";
    auto nested_task_ir = run_emit_llvm(app, nested_task_path);
    assert_success_with_stdout_contains(
        nested_task_ir,
        {
            "%outer.task.env = alloca { i32 }",
            "define private void @__orison_task_thunk.main.5.0(ptr %environment, ptr %result_storage)",
            "define private void @__orison_task_thunk.__orison_task_thunk_main_5_0.6.0(ptr %environment, ptr %result_storage)",
            "%inner.task.env = alloca { i32 }",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.__orison_task_thunk_main_5_0.6.0",
            "call void @__orison_task_await(ptr %inner)",
            "store i32 %tmp4, ptr %result_storage",
        }
    );
    auto nested_task = run_program(app, nested_task_path);
    assert(nested_task.exit_code == 0);
    assert(nested_task.stdout_text.empty());
    assert(nested_task.stderr_text.empty());

    auto nested_float_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "concurrency_nested_float_task_run.or";
    auto nested_float_task_ir = run_emit_llvm(app, nested_float_task_path);
    assert_success_with_stdout_contains(
        nested_float_task_ir,
        {
            "%outer.task.env = alloca { float }",
            "%outer.task.result = alloca float",
            ", ptr %outer.task.result, i64 4, ptr ",
            "define private void @__orison_task_thunk.main.5.0(ptr %environment, ptr %result_storage)",
            "define private void @__orison_task_thunk.__orison_task_thunk_main_5_0.6.0(ptr %environment, ptr %result_storage)",
            "%inner.task.env = alloca { float }",
            "%inner.task.result = alloca float",
            ", ptr %inner.task.result, i64 4, ptr ",
            "call void @__orison_task_await(ptr %inner)",
            "load float, ptr %inner.task.result",
            "call void @__orison_concurrency_handle_destroy(ptr %inner)",
            "store float %tmp4, ptr %result_storage",
            "call void @__orison_task_await(ptr %outer)",
            "load float, ptr %outer.task.result",
            "call void @__orison_concurrency_handle_destroy(ptr %outer)",
            "fcmp oeq float %tmp2, 2.75",
        }
    );
    auto nested_float_task = run_program(app, nested_float_task_path);
    assert(nested_float_task.exit_code == 0);
    assert(nested_float_task.stdout_text.empty());
    assert(nested_float_task.stderr_text.empty());

    auto nested_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_nested_thread_main.or";
    auto nested_thread_ir = run_emit_llvm(app, nested_thread_path);
    assert_success_with_stdout_contains(
        nested_thread_ir,
        {
            "%outer.thread.env = alloca { i32 }",
            "define private void @__orison_thread_thunk.main.5.0(ptr %environment, ptr %result_storage)",
            "define private void @__orison_thread_thunk.__orison_thread_thunk_main_5_0.6.0(ptr %environment, ptr %result_storage)",
            "%inner.thread.env = alloca { i32 }",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.__orison_thread_thunk_main_5_0.6.0",
            "call void @__orison_thread_join(ptr %inner)",
            "store i32 %tmp4, ptr %result_storage",
        }
    );
    auto nested_thread = run_program(app, nested_thread_path);
    assert(nested_thread.exit_code == 0);
    assert(nested_thread.stdout_text.empty());
    assert(nested_thread.stderr_text.empty());

    auto nested_float_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "concurrency_nested_float_thread_run.or";
    auto nested_float_thread_ir = run_emit_llvm(app, nested_float_thread_path);
    assert_success_with_stdout_contains(
        nested_float_thread_ir,
        {
            "%outer.thread.env = alloca { double }",
            "%outer.thread.result = alloca double",
            ", ptr %outer.thread.result, i64 8, ptr ",
            "define private void @__orison_thread_thunk.main.5.0(ptr %environment, ptr %result_storage)",
            "define private void @__orison_thread_thunk.__orison_thread_thunk_main_5_0.6.0(ptr %environment, ptr %result_storage)",
            "%inner.thread.env = alloca { double }",
            "%inner.thread.result = alloca double",
            ", ptr %inner.thread.result, i64 8, ptr ",
            "call void @__orison_thread_join(ptr %inner)",
            "load double, ptr %inner.thread.result",
            "call void @__orison_concurrency_handle_destroy(ptr %inner)",
            "store double %tmp4, ptr %result_storage",
            "call void @__orison_thread_join(ptr %outer)",
            "load double, ptr %outer.thread.result",
            "call void @__orison_concurrency_handle_destroy(ptr %outer)",
            "fcmp oeq double %tmp2, 4.5",
        }
    );
    auto nested_float_thread = run_program(app, nested_float_thread_path);
    assert(nested_float_thread.exit_code == 0);
    assert(nested_float_thread.stdout_text.empty());
    assert(nested_float_thread.stderr_text.empty());

    auto nested_local_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_nested_local_capture_task_main.or";
    auto nested_local_task_ir = run_emit_llvm(app, nested_local_task_path);
    assert_success_with_stdout_contains(
        nested_local_task_ir,
        {
            "%outer.task.env = alloca { i32 }",
            "%local = add i32 0, %tmp2",
            "%inner.task.env = alloca { i32 }",
            "store i32 %local, ptr %tmp3",
            "define private void @__orison_task_thunk.__orison_task_thunk_main_5_0.7.0(ptr %environment, ptr %result_storage)",
            "call void @__orison_task_await(ptr %inner)",
        }
    );
    assert(nested_local_task_ir.stdout_text.find("%outer.task.env = alloca { i32, i32 }") == std::string::npos);
    auto nested_local_task = run_program(app, nested_local_task_path);
    assert(nested_local_task.exit_code == 0);
    assert(nested_local_task.stdout_text.empty());
    assert(nested_local_task.stderr_text.empty());

    auto nested_local_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_nested_local_capture_thread_main.or";
    auto nested_local_thread_ir = run_emit_llvm(app, nested_local_thread_path);
    assert_success_with_stdout_contains(
        nested_local_thread_ir,
        {
            "%outer.thread.env = alloca { i32 }",
            "%local = add i32 0, %tmp2",
            "%inner.thread.env = alloca { i32 }",
            "store i32 %local, ptr %tmp3",
            "define private void @__orison_thread_thunk.__orison_thread_thunk_main_5_0.7.0(ptr %environment, ptr %result_storage)",
            "call void @__orison_thread_join(ptr %inner)",
        }
    );
    assert(nested_local_thread_ir.stdout_text.find("%outer.thread.env = alloca { i32, i32 }") == std::string::npos);
    auto nested_local_thread = run_program(app, nested_local_thread_path);
    assert(nested_local_thread.exit_code == 0);
    assert(nested_local_thread.stdout_text.empty());
    assert(nested_local_thread.stderr_text.empty());

    auto mixed_task_in_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_mixed_task_in_thread_main.or";
    auto mixed_task_in_thread_ir = run_emit_llvm(app, mixed_task_in_thread_path);
    assert_success_with_stdout_contains(
        mixed_task_in_thread_ir,
        {
            "declare ptr @__orison_thread_spawn(ptr, ptr, ptr, i64, ptr)",
            "declare ptr @__orison_task_spawn(ptr, ptr, ptr, i64, ptr)",
            "define private void @__orison_task_thunk.__orison_thread_thunk_main_5_0.6.0(ptr %environment, ptr %result_storage)",
            "define private void @__orison_thread_thunk.main.5.0(ptr %environment, ptr %result_storage)",
            "%inner.task.env = alloca { i32 }",
            "call void @__orison_task_await(ptr %inner)",
            "call void @__orison_thread_join(ptr %outer)",
        }
    );
    auto mixed_task_in_thread = run_program(app, mixed_task_in_thread_path);
    assert(mixed_task_in_thread.exit_code == 0);
    assert(mixed_task_in_thread.stdout_text.empty());
    assert(mixed_task_in_thread.stderr_text.empty());

    auto mixed_thread_in_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_mixed_thread_in_task_main.or";
    auto mixed_thread_in_task_ir = run_emit_llvm(app, mixed_thread_in_task_path);
    assert_success_with_stdout_contains(
        mixed_thread_in_task_ir,
        {
            "declare ptr @__orison_task_spawn(ptr, ptr, ptr, i64, ptr)",
            "declare ptr @__orison_thread_spawn(ptr, ptr, ptr, i64, ptr)",
            "define private void @__orison_thread_thunk.__orison_task_thunk_main_5_0.6.0(ptr %environment, ptr %result_storage)",
            "define private void @__orison_task_thunk.main.5.0(ptr %environment, ptr %result_storage)",
            "%inner.thread.env = alloca { i32 }",
            "call void @__orison_thread_join(ptr %inner)",
            "call void @__orison_task_await(ptr %outer)",
        }
    );
    auto mixed_thread_in_task = run_program(app, mixed_thread_in_task_path);
    assert(mixed_thread_in_task.exit_code == 0);
    assert(mixed_thread_in_task.stdout_text.empty());
    assert(mixed_thread_in_task.stderr_text.empty());

    auto nested_array_result_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_nested_array_result_task_main.or";
    auto nested_array_result_task_ir = run_emit_llvm(app, nested_array_result_task_path);
    assert_success_with_stdout_contains(
        nested_array_result_task_ir,
        {
            "%outer.task.result = alloca [2 x i32]",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.10.0, ptr %outer.task.env, ptr %outer.task.result, i64 8",
            "%inner.task.result = alloca [2 x i32]",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.__orison_task_thunk_main_10_0.11.0, ptr %inner.task.env, ptr %inner.task.result, i64 8",
            "%tmp7 = load [2 x i32], ptr %inner.task.result",
            "store [2 x i32] %tmp7, ptr %result_storage",
            "%tmp3 = load [2 x i32], ptr %outer.task.result",
        }
    );
    auto nested_array_result_task = run_program(app, nested_array_result_task_path);
    assert(nested_array_result_task.exit_code == 0);
    assert(nested_array_result_task.stdout_text.empty());
    assert(nested_array_result_task.stderr_text.empty());

    auto nested_array_result_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_nested_array_result_thread_main.or";
    auto nested_array_result_thread_ir = run_emit_llvm(app, nested_array_result_thread_path);
    assert_success_with_stdout_contains(
        nested_array_result_thread_ir,
        {
            "%outer.thread.result = alloca [2 x i32]",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.10.0, ptr %outer.thread.env, ptr %outer.thread.result, i64 8",
            "%inner.thread.result = alloca [2 x i32]",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.__orison_thread_thunk_main_10_0.11.0, ptr %inner.thread.env, ptr %inner.thread.result, i64 8",
            "%tmp7 = load [2 x i32], ptr %inner.thread.result",
            "store [2 x i32] %tmp7, ptr %result_storage",
            "%tmp3 = load [2 x i32], ptr %outer.thread.result",
        }
    );
    auto nested_array_result_thread = run_program(app, nested_array_result_thread_path);
    assert(nested_array_result_thread.exit_code == 0);
    assert(nested_array_result_thread.stdout_text.empty());
    assert(nested_array_result_thread.stderr_text.empty());

    auto nested_record_result_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_nested_record_result_task_main.or";
    auto nested_record_result_task_ir = run_emit_llvm(app, nested_record_result_task_path);
    assert_success_with_stdout_contains(
        nested_record_result_task_ir,
        {
            "%record.Pair = type { i32, i32 }",
            "%outer.task.result = alloca %record.Pair",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.14.0, ptr %outer.task.env, ptr %outer.task.result, i64 8",
            "%inner.task.result = alloca %record.Pair",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.__orison_task_thunk_main_14_0.15.0, ptr %inner.task.env, ptr %inner.task.result, i64 8",
            "%tmp7 = load %record.Pair, ptr %inner.task.result",
            "store %record.Pair %tmp7, ptr %result_storage",
            "%tmp3 = load %record.Pair, ptr %outer.task.result",
        }
    );
    auto nested_record_result_task = run_program(app, nested_record_result_task_path);
    assert(nested_record_result_task.exit_code == 0);
    assert(nested_record_result_task.stdout_text.empty());
    assert(nested_record_result_task.stderr_text.empty());

    auto nested_record_result_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_nested_record_result_thread_main.or";
    auto nested_record_result_thread_ir = run_emit_llvm(app, nested_record_result_thread_path);
    assert_success_with_stdout_contains(
        nested_record_result_thread_ir,
        {
            "%record.Pair = type { i32, i32 }",
            "%outer.thread.result = alloca %record.Pair",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.14.0, ptr %outer.thread.env, ptr %outer.thread.result, i64 8",
            "%inner.thread.result = alloca %record.Pair",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.__orison_thread_thunk_main_14_0.15.0, ptr %inner.thread.env, ptr %inner.thread.result, i64 8",
            "%tmp7 = load %record.Pair, ptr %inner.thread.result",
            "store %record.Pair %tmp7, ptr %result_storage",
            "%tmp3 = load %record.Pair, ptr %outer.thread.result",
        }
    );
    auto nested_record_result_thread = run_program(app, nested_record_result_thread_path);
    assert(nested_record_result_thread.exit_code == 0);
    assert(nested_record_result_thread.stdout_text.empty());
    assert(nested_record_result_thread.stderr_text.empty());

    auto nested_choice_result_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_nested_choice_result_task_main.or";
    auto nested_choice_result_task_ir = run_emit_llvm(app, nested_choice_result_task_path);
    assert_success_with_stdout_contains(
        nested_choice_result_task_ir,
        {
            "%outer.task.result = alloca { i32, i32 }",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.13.0, ptr %outer.task.env, ptr %outer.task.result, i64 8",
            "%inner.task.result = alloca { i32, i32 }",
            "call ptr @__orison_task_spawn(ptr @__orison_task_thunk.__orison_task_thunk_main_13_0.14.0, ptr %inner.task.env, ptr %inner.task.result, i64 8",
            "%tmp4 = load { i32, i32 }, ptr %inner.task.result",
            "store { i32, i32 } %tmp4, ptr %result_storage",
            "%tmp2 = load { i32, i32 }, ptr %outer.task.result",
            "extractvalue { i32, i32 } %tmp2, 0",
            "extractvalue { i32, i32 } %tmp2, 1",
        }
    );
    auto nested_choice_result_task = run_program(app, nested_choice_result_task_path);
    assert(nested_choice_result_task.exit_code == 0);
    assert(nested_choice_result_task.stdout_text.empty());
    assert(nested_choice_result_task.stderr_text.empty());

    auto nested_choice_result_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_nested_choice_result_thread_main.or";
    auto nested_choice_result_thread_ir = run_emit_llvm(app, nested_choice_result_thread_path);
    assert_success_with_stdout_contains(
        nested_choice_result_thread_ir,
        {
            "%outer.thread.result = alloca { i32, i32 }",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.main.13.0, ptr %outer.thread.env, ptr %outer.thread.result, i64 8",
            "%inner.thread.result = alloca { i32, i32 }",
            "call ptr @__orison_thread_spawn(ptr @__orison_thread_thunk.__orison_thread_thunk_main_13_0.14.0, ptr %inner.thread.env, ptr %inner.thread.result, i64 8",
            "%tmp4 = load { i32, i32 }, ptr %inner.thread.result",
            "store { i32, i32 } %tmp4, ptr %result_storage",
            "%tmp2 = load { i32, i32 }, ptr %outer.thread.result",
            "extractvalue { i32, i32 } %tmp2, 0",
            "extractvalue { i32, i32 } %tmp2, 1",
        }
    );
    auto nested_choice_result_thread = run_program(app, nested_choice_result_thread_path);
    assert(nested_choice_result_thread.exit_code == 0);
    assert(nested_choice_result_thread.stdout_text.empty());
    assert(nested_choice_result_thread.stderr_text.empty());

    auto nested_distinct_choice_result_task_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_nested_distinct_choice_result_task_main.or";
    auto nested_distinct_choice_result_task_ir = run_emit_llvm(app, nested_distinct_choice_result_task_path);
    assert_success_with_stdout_contains(
        nested_distinct_choice_result_task_ir,
        {
            "%outer.task.result = alloca { i32, [4 x i8] }",
            "ptr %outer.task.result, i64 8",
            "%inner.task.result = alloca { i32, [4 x i8] }",
            "ptr %inner.task.result, i64 8",
            "load { i32, [4 x i8] }, ptr %inner.task.result",
            "store { i32, [4 x i8] }",
            "load { i32, [4 x i8] }, ptr %outer.task.result",
            "load i1, ptr",
            "load i32, ptr",
        }
    );
    auto nested_distinct_choice_result_task = run_program(app, nested_distinct_choice_result_task_path);
    assert(nested_distinct_choice_result_task.exit_code == 0);
    assert(nested_distinct_choice_result_task.stdout_text.empty());
    assert(nested_distinct_choice_result_task.stderr_text.empty());

    auto nested_distinct_choice_result_thread_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_nested_distinct_choice_result_thread_main.or";
    auto nested_distinct_choice_result_thread_ir = run_emit_llvm(app, nested_distinct_choice_result_thread_path);
    assert_success_with_stdout_contains(
        nested_distinct_choice_result_thread_ir,
        {
            "%outer.thread.result = alloca { i32, [4 x i8] }",
            "ptr %outer.thread.result, i64 8",
            "%inner.thread.result = alloca { i32, [4 x i8] }",
            "ptr %inner.thread.result, i64 8",
            "load { i32, [4 x i8] }, ptr %inner.thread.result",
            "store { i32, [4 x i8] }",
            "load { i32, [4 x i8] }, ptr %outer.thread.result",
            "load i1, ptr",
            "load i32, ptr",
        }
    );
    auto nested_distinct_choice_result_thread = run_program(app, nested_distinct_choice_result_thread_path);
    assert(nested_distinct_choice_result_thread.exit_code == 0);
    assert(nested_distinct_choice_result_thread.stdout_text.empty());
    assert(nested_distinct_choice_result_thread.stderr_text.empty());

    auto composed_await_ternary_left_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_composed_await_ternary_left_main.or";
    auto composed_await_ternary_left_ir = run_emit_llvm(app, composed_await_ternary_left_path);
    assert_success_with_stdout_contains(
        composed_await_ternary_left_ir,
        {
            "br i1 1, label %ternary.then.",
            "call void @__orison_task_await(ptr %left_pending)",
            "call void @__orison_task_await(ptr %right_pending)",
            " = phi ptr [null, %ternary.then.",
            " = phi ptr [%right_pending, %ternary.then.",
            "call void @__orison_concurrency_handle_destroy(ptr %tmp8)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %tmp7)",
        }
    );
    auto composed_await_ternary_left = run_program(app, composed_await_ternary_left_path);
    assert(composed_await_ternary_left.exit_code == 0);
    assert(composed_await_ternary_left.stdout_text.empty());
    assert(composed_await_ternary_left.stderr_text.empty());

    auto composed_await_ternary_right_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_composed_await_ternary_right_main.or";
    auto composed_await_ternary_right_ir = run_emit_llvm(app, composed_await_ternary_right_path);
    assert_success_with_stdout_contains(
        composed_await_ternary_right_ir,
        {
            "br i1 0, label %ternary.then.",
            "call void @__orison_task_await(ptr %left_pending)",
            "call void @__orison_task_await(ptr %right_pending)",
            " = phi ptr [null, %ternary.then.",
            " = phi ptr [%right_pending, %ternary.then.",
            "call void @__orison_concurrency_handle_destroy(ptr %tmp8)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %tmp7)",
        }
    );
    auto composed_await_ternary_right = run_program(app, composed_await_ternary_right_path);
    assert(composed_await_ternary_right.exit_code == 0);
    assert(composed_await_ternary_right.stdout_text.empty());
    assert(composed_await_ternary_right.stderr_text.empty());

    auto await_if_true_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_await_if_true_main.or";
    auto await_if_true_ir = run_emit_llvm(app, await_if_true_path);
    assert_success_with_stdout_contains(
        await_if_true_ir,
        {
            "store i1 1, ptr %result_storage",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load i1, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  br i1 %tmp1, label %if.then.1, label %if.else.1",
            "%tmp2 = phi i32 [0, %if.then.1], [1, %if.else.1]",
        }
    );
    auto await_if_true = run_program(app, await_if_true_path);
    assert(await_if_true.exit_code == 0);
    assert(await_if_true.stdout_text.empty());
    assert(await_if_true.stderr_text.empty());

    auto await_if_false_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_await_if_false_main.or";
    auto await_if_false_ir = run_emit_llvm(app, await_if_false_path);
    assert_success_with_stdout_contains(
        await_if_false_ir,
        {
            "store i1 0, ptr %result_storage",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load i1, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  br i1 %tmp1, label %if.then.1, label %if.else.1",
            "%tmp2 = phi i32 [1, %if.then.1], [0, %if.else.1]",
        }
    );
    auto await_if_false = run_program(app, await_if_false_path);
    assert(await_if_false.exit_code == 0);
    assert(await_if_false.stdout_text.empty());
    assert(await_if_false.stderr_text.empty());

    auto await_guard_continue_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_await_guard_continue_main.or";
    auto await_guard_continue_ir = run_emit_llvm(app, await_guard_continue_path);
    assert_success_with_stdout_contains(
        await_guard_continue_ir,
        {
            "store i1 1, ptr %result_storage",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load i1, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  br i1 %tmp1, label %guard.merge.1, label %guard.failure.1",
            "guard.failure.1:\n  ret i32 1",
            "guard.merge.1:\n  ret i32 0",
        }
    );
    auto await_guard_continue = run_program(app, await_guard_continue_path);
    assert(await_guard_continue.exit_code == 0);
    assert(await_guard_continue.stdout_text.empty());
    assert(await_guard_continue.stderr_text.empty());

    auto await_guard_return_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_await_guard_return_main.or";
    auto await_guard_return_ir = run_emit_llvm(app, await_guard_return_path);
    assert_success_with_stdout_contains(
        await_guard_return_ir,
        {
            "store i1 0, ptr %result_storage",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load i1, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  br i1 %tmp1, label %guard.merge.1, label %guard.failure.1",
            "guard.failure.1:\n  ret i32 0",
            "guard.merge.1:\n  ret i32 1",
        }
    );
    auto await_guard_return = run_program(app, await_guard_return_path);
    assert(await_guard_return.exit_code == 0);
    assert(await_guard_return.stdout_text.empty());
    assert(await_guard_return.stderr_text.empty());

    auto await_switch_match_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_await_switch_match_main.or";
    auto await_switch_match_ir = run_emit_llvm(app, await_switch_match_path);
    assert_success_with_stdout_contains(
        await_switch_match_ir,
        {
            "store i32 7, ptr %result_storage",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load i32, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  switch i32 %tmp1, label %switch.default.1 [",
            "i32 7, label %switch.case.1.0",
            "%tmp2 = phi i32 [0, %switch.case.1.0], [1, %switch.default.1]",
        }
    );
    auto await_switch_match = run_program(app, await_switch_match_path);
    assert(await_switch_match.exit_code == 0);
    assert(await_switch_match.stdout_text.empty());
    assert(await_switch_match.stderr_text.empty());

    auto await_switch_default_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_await_switch_default_main.or";
    auto await_switch_default_ir = run_emit_llvm(app, await_switch_default_path);
    assert_success_with_stdout_contains(
        await_switch_default_ir,
        {
            "store i32 8, ptr %result_storage",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load i32, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  switch i32 %tmp1, label %switch.default.1 [",
            "i32 7, label %switch.case.1.0",
            "%tmp2 = phi i32 [1, %switch.case.1.0], [0, %switch.default.1]",
        }
    );
    auto await_switch_default = run_program(app, await_switch_default_path);
    assert(await_switch_default.exit_code == 0);
    assert(await_switch_default.stdout_text.empty());
    assert(await_switch_default.stderr_text.empty());

    auto await_fixed_array_index_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_await_fixed_array_index_main.or";
    auto await_fixed_array_index_ir = run_emit_llvm(app, await_fixed_array_index_path);
    assert_success_with_stdout_contains(
        await_fixed_array_index_ir,
        {
            "declare void @__orison_dynamic_array_bounds_failed()",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp3 = load i64, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  %aggregate_path_index4.in_bounds = icmp ult i64 %tmp3, 2",
            "br i1 %aggregate_path_index4.in_bounds, label %fixed_array.index.in_bounds.1, "
            "label %fixed_array.index.out_of_bounds.1",
            "call void @__orison_dynamic_array_bounds_failed()\n  unreachable",
            "%tmp5 = getelementptr [2 x i32], ptr %values.addr, i64 0, i64 %tmp3",
            "%tmp6 = load i32, ptr %tmp5",
        }
    );
    auto await_fixed_array_index = run_program(app, await_fixed_array_index_path);
    assert(await_fixed_array_index.exit_code == 0);
    assert(await_fixed_array_index.stdout_text.empty());
    assert(await_fixed_array_index.stderr_text.empty());

    auto await_fixed_array_index_out_of_bounds_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_await_fixed_array_index_out_of_bounds_main.or";
    auto await_fixed_array_index_out_of_bounds_ir =
        run_emit_llvm(app, await_fixed_array_index_out_of_bounds_path);
    assert_success_with_stdout_contains(
        await_fixed_array_index_out_of_bounds_ir,
        {
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp3 = load i64, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  %aggregate_path_index4.in_bounds = icmp ult i64 %tmp3, 2",
            "br i1 %aggregate_path_index4.in_bounds, label %fixed_array.index.in_bounds.1, "
            "label %fixed_array.index.out_of_bounds.1",
            "fixed_array.index.out_of_bounds.1:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable",
        }
    );
    auto await_fixed_array_index_out_of_bounds =
        run_program(app, await_fixed_array_index_out_of_bounds_path);
    assert(await_fixed_array_index_out_of_bounds.exit_code == 134);
    assert(await_fixed_array_index_out_of_bounds.stdout_text.empty());
    assert(await_fixed_array_index_out_of_bounds.stderr_text.empty());

    auto await_fixed_array_assignment_index_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_await_fixed_array_assignment_index_main.or";
    auto await_fixed_array_assignment_index_ir =
        run_emit_llvm(app, await_fixed_array_assignment_index_path);
    assert_success_with_stdout_contains(
        await_fixed_array_assignment_index_ir,
        {
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp3 = load i64, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  %aggregate_path_index4.in_bounds = icmp ult i64 %tmp3, 2",
            "br i1 %aggregate_path_index4.in_bounds, label %fixed_array.index.in_bounds.1, "
            "label %fixed_array.index.out_of_bounds.1",
            "%tmp5 = getelementptr [2 x i32], ptr %values.addr, i64 0, i64 %tmp3\n"
            "  store i32 47, ptr %tmp5",
            "%tmp6 = getelementptr [2 x i32], ptr %values.addr, i64 0, i64 1\n"
            "  %tmp7 = load i32, ptr %tmp6",
        }
    );
    auto await_fixed_array_assignment_index =
        run_program(app, await_fixed_array_assignment_index_path);
    assert(await_fixed_array_assignment_index.exit_code == 0);
    assert(await_fixed_array_assignment_index.stdout_text.empty());
    assert(await_fixed_array_assignment_index.stderr_text.empty());

    auto await_fixed_array_assignment_index_out_of_bounds_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_await_fixed_array_assignment_index_out_of_bounds_main.or";
    auto await_fixed_array_assignment_index_out_of_bounds_ir =
        run_emit_llvm(app, await_fixed_array_assignment_index_out_of_bounds_path);
    assert_success_with_stdout_contains(
        await_fixed_array_assignment_index_out_of_bounds_ir,
        {
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp3 = load i64, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  %aggregate_path_index4.in_bounds = icmp ult i64 %tmp3, 2",
            "br i1 %aggregate_path_index4.in_bounds, label %fixed_array.index.in_bounds.1, "
            "label %fixed_array.index.out_of_bounds.1",
            "fixed_array.index.out_of_bounds.1:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "fixed_array.index.in_bounds.1:\n"
            "  %tmp5 = getelementptr [2 x i32], ptr %values.addr, i64 0, i64 %tmp3\n"
            "  store i32 47, ptr %tmp5",
        }
    );
    auto await_fixed_array_assignment_index_out_of_bounds =
        run_program(app, await_fixed_array_assignment_index_out_of_bounds_path);
    assert(await_fixed_array_assignment_index_out_of_bounds.exit_code == 134);
    assert(await_fixed_array_assignment_index_out_of_bounds.stdout_text.empty());
    assert(await_fixed_array_assignment_index_out_of_bounds.stderr_text.empty());

    auto await_dynamic_array_index_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_await_dynamic_array_index_main.or";
    auto await_dynamic_array_index_ir = run_emit_llvm(app, await_dynamic_array_index_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_index_ir,
        {
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp3 = load i64, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  %values.dynamic_array_index4.descriptor = load { ptr, i64, i64 }, ptr %values.addr",
            "%values.dynamic_array_index4.length = extractvalue { ptr, i64, i64 } "
            "%values.dynamic_array_index4.descriptor, 1\n"
            "  %values.dynamic_array_index4.in_bounds = icmp ult i64 %tmp3, "
            "%values.dynamic_array_index4.length",
            "br i1 %values.dynamic_array_index4.in_bounds, label %dynamic_array.index.in_bounds.3, "
            "label %dynamic_array.index.out_of_bounds.3",
            "%values.dynamic_array_index4.data = extractvalue { ptr, i64, i64 } "
            "%values.dynamic_array_index4.descriptor, 0\n"
            "  %values.dynamic_array_index4.element.addr = getelementptr i32, "
            "ptr %values.dynamic_array_index4.data, i64 %tmp3\n"
            "  %values.dynamic_array_index4.value = load i32, "
            "ptr %values.dynamic_array_index4.element.addr",
            "call void @__orison_dynamic_array_deallocate("
            "ptr %values.dynamic_array_cleanup6.cleanup.data, i64 4, "
            "i64 %values.dynamic_array_cleanup6.cleanup.capacity)\n"
            "  store { ptr, i64, i64 } zeroinitializer, ptr %values.addr\n"
            "  ret i32 %tmp5",
        }
    );
    auto await_dynamic_array_index = run_program(app, await_dynamic_array_index_path);
    assert(await_dynamic_array_index.exit_code == 0);
    assert(await_dynamic_array_index.stdout_text.empty());
    assert(await_dynamic_array_index.stderr_text.empty());

    auto await_dynamic_array_index_out_of_bounds_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_await_dynamic_array_index_out_of_bounds_main.or";
    auto await_dynamic_array_index_out_of_bounds_ir =
        run_emit_llvm(app, await_dynamic_array_index_out_of_bounds_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_index_out_of_bounds_ir,
        {
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp3 = load i64, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  %values.dynamic_array_index4.descriptor = load { ptr, i64, i64 }, ptr %values.addr",
            "%values.dynamic_array_index4.length = extractvalue { ptr, i64, i64 } "
            "%values.dynamic_array_index4.descriptor, 1\n"
            "  %values.dynamic_array_index4.in_bounds = icmp ult i64 %tmp3, "
            "%values.dynamic_array_index4.length",
            "br i1 %values.dynamic_array_index4.in_bounds, label %dynamic_array.index.in_bounds.3, "
            "label %dynamic_array.index.out_of_bounds.3",
            "dynamic_array.index.out_of_bounds.3:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "dynamic_array.index.in_bounds.3:\n"
            "  %values.dynamic_array_index4.data = extractvalue { ptr, i64, i64 } "
            "%values.dynamic_array_index4.descriptor, 0\n"
            "  %values.dynamic_array_index4.element.addr = getelementptr i32, "
            "ptr %values.dynamic_array_index4.data, i64 %tmp3\n"
            "  %values.dynamic_array_index4.value = load i32, "
            "ptr %values.dynamic_array_index4.element.addr",
        }
    );
    auto await_dynamic_array_index_out_of_bounds =
        run_program(app, await_dynamic_array_index_out_of_bounds_path);
    assert(await_dynamic_array_index_out_of_bounds.exit_code == 134);
    assert(await_dynamic_array_index_out_of_bounds.stdout_text.empty());
    assert(await_dynamic_array_index_out_of_bounds.stderr_text.empty());

    auto await_dynamic_array_assignment_index_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_await_dynamic_array_assignment_index_main.or";
    auto await_dynamic_array_assignment_index_ir =
        run_emit_llvm(app, await_dynamic_array_assignment_index_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_assignment_index_ir,
        {
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp3 = load i64, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  %values.dynamic_array_assign4.descriptor = load { ptr, i64, i64 }, ptr %values.addr",
            "%values.dynamic_array_assign4.length = extractvalue { ptr, i64, i64 } "
            "%values.dynamic_array_assign4.descriptor, 1\n"
            "  %values.dynamic_array_assign4.in_bounds = icmp ult i64 %tmp3, "
            "%values.dynamic_array_assign4.length",
            "br i1 %values.dynamic_array_assign4.in_bounds, label %dynamic_array.assign.in_bounds.3, "
            "label %dynamic_array.assign.out_of_bounds.3",
            "%values.dynamic_array_assign4.element.addr = getelementptr i32, "
            "ptr %values.dynamic_array_assign4.data, i64 %tmp3\n"
            "  store i32 47, ptr %values.dynamic_array_assign4.element.addr",
            "%values.dynamic_array_index5.element.addr = getelementptr i32, "
            "ptr %values.dynamic_array_index5.data, i64 1\n"
            "  %values.dynamic_array_index5.value = load i32, "
            "ptr %values.dynamic_array_index5.element.addr",
            "call void @__orison_dynamic_array_deallocate("
            "ptr %values.dynamic_array_cleanup7.cleanup.data, i64 4, "
            "i64 %values.dynamic_array_cleanup7.cleanup.capacity)\n"
            "  store { ptr, i64, i64 } zeroinitializer, ptr %values.addr\n"
            "  ret i32 %tmp6",
        }
    );
    auto await_dynamic_array_assignment_index =
        run_program(app, await_dynamic_array_assignment_index_path);
    assert(await_dynamic_array_assignment_index.exit_code == 0);
    assert(await_dynamic_array_assignment_index.stdout_text.empty());
    assert(await_dynamic_array_assignment_index.stderr_text.empty());

    auto await_dynamic_array_assignment_index_out_of_bounds_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_await_dynamic_array_assignment_index_out_of_bounds_main.or";
    auto await_dynamic_array_assignment_index_out_of_bounds_ir =
        run_emit_llvm(app, await_dynamic_array_assignment_index_out_of_bounds_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_assignment_index_out_of_bounds_ir,
        {
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp3 = load i64, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  %values.dynamic_array_assign4.descriptor = load { ptr, i64, i64 }, ptr %values.addr",
            "%values.dynamic_array_assign4.length = extractvalue { ptr, i64, i64 } "
            "%values.dynamic_array_assign4.descriptor, 1\n"
            "  %values.dynamic_array_assign4.in_bounds = icmp ult i64 %tmp3, "
            "%values.dynamic_array_assign4.length",
            "br i1 %values.dynamic_array_assign4.in_bounds, label %dynamic_array.assign.in_bounds.3, "
            "label %dynamic_array.assign.out_of_bounds.3",
            "dynamic_array.assign.out_of_bounds.3:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "dynamic_array.assign.in_bounds.3:\n"
            "  %values.dynamic_array_assign4.element.addr = getelementptr i32, "
            "ptr %values.dynamic_array_assign4.data, i64 %tmp3\n"
            "  store i32 47, ptr %values.dynamic_array_assign4.element.addr",
        }
    );
    auto await_dynamic_array_assignment_index_out_of_bounds =
        run_program(app, await_dynamic_array_assignment_index_out_of_bounds_path);
    assert(await_dynamic_array_assignment_index_out_of_bounds.exit_code == 134);
    assert(await_dynamic_array_assignment_index_out_of_bounds.stdout_text.empty());
    assert(await_dynamic_array_assignment_index_out_of_bounds.stderr_text.empty());

    auto await_dynamic_array_record_field_index_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_await_dynamic_array_record_field_index_main.or";
    auto await_dynamic_array_record_field_index_ir =
        run_emit_llvm(app, await_dynamic_array_record_field_index_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_record_field_index_ir,
        {
            "%tmp6 = getelementptr %record.Holder, ptr %holder.addr, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending)\n"
            "  %tmp7 = load i64, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  %holder.values.dynamic_array_element_path8.descriptor = load { ptr, i64, i64 }, ptr %tmp6",
            "%holder.values.dynamic_array_element_path8.length = extractvalue { ptr, i64, i64 } "
            "%holder.values.dynamic_array_element_path8.descriptor, 1\n"
            "  %holder.values.dynamic_array_element_path8.in_bounds = icmp ult i64 %tmp7, "
            "%holder.values.dynamic_array_element_path8.length",
            "br i1 %holder.values.dynamic_array_element_path8.in_bounds, "
            "label %dynamic_array.element_path.in_bounds.3, "
            "label %dynamic_array.element_path.out_of_bounds.3",
            "%holder.values.dynamic_array_element_path8.element.addr = getelementptr i32, "
            "ptr %holder.values.dynamic_array_element_path8.data, i64 %tmp7\n"
            "  %tmp9 = load i32, ptr %holder.values.dynamic_array_element_path8.element.addr",
            "call void @__orison_owned_cleanup.Holder.examples.concurrency_await_dynamic_array_record_field_index"
            "(ptr %holder.addr)\n"
            "  store %record.Holder zeroinitializer, ptr %holder.addr\n"
            "  ret i32 %tmp10",
        }
    );
    auto await_dynamic_array_record_field_index =
        run_program(app, await_dynamic_array_record_field_index_path);
    assert(await_dynamic_array_record_field_index.exit_code == 0);
    assert(await_dynamic_array_record_field_index.stdout_text.empty());
    assert(await_dynamic_array_record_field_index.stderr_text.empty());

    auto await_dynamic_array_record_field_index_out_of_bounds_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_record_field_index_out_of_bounds_main.or";
    auto await_dynamic_array_record_field_index_out_of_bounds_ir =
        run_emit_llvm(app, await_dynamic_array_record_field_index_out_of_bounds_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_record_field_index_out_of_bounds_ir,
        {
            "%tmp6 = getelementptr %record.Holder, ptr %holder.addr, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending)\n"
            "  %tmp7 = load i64, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  %holder.values.dynamic_array_element_path8.descriptor = load { ptr, i64, i64 }, ptr %tmp6",
            "%holder.values.dynamic_array_element_path8.length = extractvalue { ptr, i64, i64 } "
            "%holder.values.dynamic_array_element_path8.descriptor, 1\n"
            "  %holder.values.dynamic_array_element_path8.in_bounds = icmp ult i64 %tmp7, "
            "%holder.values.dynamic_array_element_path8.length",
            "br i1 %holder.values.dynamic_array_element_path8.in_bounds, "
            "label %dynamic_array.element_path.in_bounds.3, "
            "label %dynamic_array.element_path.out_of_bounds.3",
            "dynamic_array.element_path.out_of_bounds.3:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "dynamic_array.element_path.in_bounds.3:\n"
            "  %holder.values.dynamic_array_element_path8.data = extractvalue { ptr, i64, i64 } "
            "%holder.values.dynamic_array_element_path8.descriptor, 0\n"
            "  %holder.values.dynamic_array_element_path8.element.addr = getelementptr i32, "
            "ptr %holder.values.dynamic_array_element_path8.data, i64 %tmp7\n"
            "  %tmp9 = load i32, ptr %holder.values.dynamic_array_element_path8.element.addr",
        }
    );
    auto await_dynamic_array_record_field_index_out_of_bounds =
        run_program(app, await_dynamic_array_record_field_index_out_of_bounds_path);
    assert(await_dynamic_array_record_field_index_out_of_bounds.exit_code == 134);
    assert(await_dynamic_array_record_field_index_out_of_bounds.stdout_text.empty());
    assert(await_dynamic_array_record_field_index_out_of_bounds.stderr_text.empty());

    auto await_dynamic_array_nested_record_field_index_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_record_field_index_main.or";
    auto await_dynamic_array_nested_record_field_index_ir =
        run_emit_llvm(app, await_dynamic_array_nested_record_field_index_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_record_field_index_ir,
        {
            "%tmp8 = getelementptr %record.Outer, ptr %outer.addr, i32 0, i32 0\n"
            "  %tmp9 = getelementptr %record.Inner, ptr %tmp8, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending)\n"
            "  %tmp10 = load i64, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "%outer.inner.values.dynamic_array_element_path11.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp9\n"
            "  %outer.inner.values.dynamic_array_element_path11.length = "
            "extractvalue { ptr, i64, i64 } "
            "%outer.inner.values.dynamic_array_element_path11.descriptor, 1",
            "%outer.inner.values.dynamic_array_element_path11.in_bounds = icmp ult i64 %tmp10, "
            "%outer.inner.values.dynamic_array_element_path11.length\n"
            "  br i1 %outer.inner.values.dynamic_array_element_path11.in_bounds, "
            "label %dynamic_array.element_path.in_bounds.3, "
            "label %dynamic_array.element_path.out_of_bounds.3",
            "%outer.inner.values.dynamic_array_element_path11.element.addr = getelementptr i32, "
            "ptr %outer.inner.values.dynamic_array_element_path11.data, i64 %tmp10\n"
            "  %tmp12 = load i32, ptr %outer.inner.values.dynamic_array_element_path11.element.addr",
            "call void @__orison_owned_cleanup.Outer."
            "examples.concurrency_await_dynamic_array_nested_record_field_index(ptr %outer.addr)\n"
            "  store %record.Outer zeroinitializer, ptr %outer.addr\n"
            "  ret i32 %tmp13",
            "call void @__orison_owned_cleanup.Inner."
            "examples.concurrency_await_dynamic_array_nested_record_field_index"
            "(ptr %Outer.drop.inner.addr)",
        }
    );
    auto await_dynamic_array_nested_record_field_index =
        run_program(app, await_dynamic_array_nested_record_field_index_path);
    assert(await_dynamic_array_nested_record_field_index.exit_code == 0);
    assert(await_dynamic_array_nested_record_field_index.stdout_text.empty());
    assert(await_dynamic_array_nested_record_field_index.stderr_text.empty());

    auto await_dynamic_array_nested_record_field_index_out_of_bounds_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_record_field_index_out_of_bounds_main.or";
    auto await_dynamic_array_nested_record_field_index_out_of_bounds_ir =
        run_emit_llvm(app, await_dynamic_array_nested_record_field_index_out_of_bounds_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_record_field_index_out_of_bounds_ir,
        {
            "%tmp8 = getelementptr %record.Outer, ptr %outer.addr, i32 0, i32 0\n"
            "  %tmp9 = getelementptr %record.Inner, ptr %tmp8, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending)\n"
            "  %tmp10 = load i64, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "%outer.inner.values.dynamic_array_element_path11.length = "
            "extractvalue { ptr, i64, i64 } "
            "%outer.inner.values.dynamic_array_element_path11.descriptor, 1\n"
            "  %outer.inner.values.dynamic_array_element_path11.in_bounds = icmp ult i64 %tmp10, "
            "%outer.inner.values.dynamic_array_element_path11.length",
            "br i1 %outer.inner.values.dynamic_array_element_path11.in_bounds, "
            "label %dynamic_array.element_path.in_bounds.3, "
            "label %dynamic_array.element_path.out_of_bounds.3",
            "dynamic_array.element_path.out_of_bounds.3:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "dynamic_array.element_path.in_bounds.3:\n"
            "  %outer.inner.values.dynamic_array_element_path11.data = "
            "extractvalue { ptr, i64, i64 } "
            "%outer.inner.values.dynamic_array_element_path11.descriptor, 0\n"
            "  %outer.inner.values.dynamic_array_element_path11.element.addr = getelementptr i32, "
            "ptr %outer.inner.values.dynamic_array_element_path11.data, i64 %tmp10\n"
            "  %tmp12 = load i32, ptr %outer.inner.values.dynamic_array_element_path11.element.addr",
        }
    );
    auto await_dynamic_array_nested_record_field_index_out_of_bounds =
        run_program(app, await_dynamic_array_nested_record_field_index_out_of_bounds_path);
    assert(await_dynamic_array_nested_record_field_index_out_of_bounds.exit_code == 134);
    assert(await_dynamic_array_nested_record_field_index_out_of_bounds.stdout_text.empty());
    assert(await_dynamic_array_nested_record_field_index_out_of_bounds.stderr_text.empty());

    auto await_dynamic_array_record_field_assignment_index_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_record_field_assignment_index_main.or";
    auto await_dynamic_array_record_field_assignment_index_ir =
        run_emit_llvm(app, await_dynamic_array_record_field_assignment_index_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_record_field_assignment_index_ir,
        {
            "%tmp6 = getelementptr %record.Holder, ptr %holder.addr, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending)\n"
            "  %tmp7 = load i64, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  %holder.values.dynamic_array_index8.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp6",
            "%holder.values.dynamic_array_index8.length = extractvalue { ptr, i64, i64 } "
            "%holder.values.dynamic_array_index8.descriptor, 1\n"
            "  %holder.values.dynamic_array_index8.in_bounds = icmp ult i64 %tmp7, "
            "%holder.values.dynamic_array_index8.length",
            "br i1 %holder.values.dynamic_array_index8.in_bounds, "
            "label %dynamic_array.aggregate_index.in_bounds.3, "
            "label %dynamic_array.aggregate_index.out_of_bounds.3",
            "%holder.values.dynamic_array_index8.element.addr = getelementptr i32, "
            "ptr %holder.values.dynamic_array_index8.data, i64 %tmp7\n"
            "  store i32 47, ptr %holder.values.dynamic_array_index8.element.addr",
            "%holder.values.dynamic_array_element_path10.element.addr = getelementptr i32, "
            "ptr %holder.values.dynamic_array_element_path10.data, i64 1\n"
            "  %tmp11 = load i32, ptr %holder.values.dynamic_array_element_path10.element.addr",
            "call void @__orison_owned_cleanup.Holder."
            "examples.concurrency_await_dynamic_array_record_field_assignment_index(ptr %holder.addr)\n"
            "  store %record.Holder zeroinitializer, ptr %holder.addr\n"
            "  ret i32 %tmp12",
        }
    );
    auto await_dynamic_array_record_field_assignment_index =
        run_program(app, await_dynamic_array_record_field_assignment_index_path);
    assert(await_dynamic_array_record_field_assignment_index.exit_code == 0);
    assert(await_dynamic_array_record_field_assignment_index.stdout_text.empty());
    assert(await_dynamic_array_record_field_assignment_index.stderr_text.empty());

    auto await_dynamic_array_record_field_assignment_index_out_of_bounds_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_record_field_assignment_index_out_of_bounds_main.or";
    auto await_dynamic_array_record_field_assignment_index_out_of_bounds_ir =
        run_emit_llvm(app, await_dynamic_array_record_field_assignment_index_out_of_bounds_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_record_field_assignment_index_out_of_bounds_ir,
        {
            "%tmp6 = getelementptr %record.Holder, ptr %holder.addr, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending)\n"
            "  %tmp7 = load i64, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  %holder.values.dynamic_array_index8.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp6",
            "%holder.values.dynamic_array_index8.length = extractvalue { ptr, i64, i64 } "
            "%holder.values.dynamic_array_index8.descriptor, 1\n"
            "  %holder.values.dynamic_array_index8.in_bounds = icmp ult i64 %tmp7, "
            "%holder.values.dynamic_array_index8.length",
            "br i1 %holder.values.dynamic_array_index8.in_bounds, "
            "label %dynamic_array.aggregate_index.in_bounds.3, "
            "label %dynamic_array.aggregate_index.out_of_bounds.3",
            "dynamic_array.aggregate_index.out_of_bounds.3:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "dynamic_array.aggregate_index.in_bounds.3:\n"
            "  %holder.values.dynamic_array_index8.element.addr = getelementptr i32, "
            "ptr %holder.values.dynamic_array_index8.data, i64 %tmp7\n"
            "  store i32 47, ptr %holder.values.dynamic_array_index8.element.addr",
        }
    );
    auto await_dynamic_array_record_field_assignment_index_out_of_bounds =
        run_program(app, await_dynamic_array_record_field_assignment_index_out_of_bounds_path);
    assert(await_dynamic_array_record_field_assignment_index_out_of_bounds.exit_code == 134);
    assert(await_dynamic_array_record_field_assignment_index_out_of_bounds.stdout_text.empty());
    assert(await_dynamic_array_record_field_assignment_index_out_of_bounds.stderr_text.empty());

    auto await_dynamic_array_nested_record_field_assignment_index_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_record_field_assignment_index_main.or";
    auto await_dynamic_array_nested_record_field_assignment_index_ir =
        run_emit_llvm(app, await_dynamic_array_nested_record_field_assignment_index_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_record_field_assignment_index_ir,
        {
            "%tmp8 = getelementptr %record.Outer, ptr %outer.addr, i32 0, i32 0\n"
            "  %tmp9 = getelementptr %record.Inner, ptr %tmp8, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending)\n"
            "  %tmp10 = load i64, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "%outer.inner.values.dynamic_array_index11.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp9\n"
            "  %outer.inner.values.dynamic_array_index11.data = "
            "extractvalue { ptr, i64, i64 } %outer.inner.values.dynamic_array_index11.descriptor, 0\n"
            "  %outer.inner.values.dynamic_array_index11.length = "
            "extractvalue { ptr, i64, i64 } %outer.inner.values.dynamic_array_index11.descriptor, 1",
            "%outer.inner.values.dynamic_array_index11.in_bounds = icmp ult i64 %tmp10, "
            "%outer.inner.values.dynamic_array_index11.length\n"
            "  br i1 %outer.inner.values.dynamic_array_index11.in_bounds, "
            "label %dynamic_array.aggregate_index.in_bounds.3, "
            "label %dynamic_array.aggregate_index.out_of_bounds.3",
            "%outer.inner.values.dynamic_array_index11.element.addr = getelementptr i32, "
            "ptr %outer.inner.values.dynamic_array_index11.data, i64 %tmp10\n"
            "  store i32 47, ptr %outer.inner.values.dynamic_array_index11.element.addr",
            "%outer.inner.values.dynamic_array_element_path14.element.addr = getelementptr i32, "
            "ptr %outer.inner.values.dynamic_array_element_path14.data, i64 1\n"
            "  %tmp15 = load i32, ptr %outer.inner.values.dynamic_array_element_path14.element.addr",
            "call void @__orison_owned_cleanup.Outer."
            "examples.concurrency_await_dynamic_array_nested_record_field_assignment_index(ptr %outer.addr)\n"
            "  store %record.Outer zeroinitializer, ptr %outer.addr\n"
            "  ret i32 %tmp16",
            "call void @__orison_owned_cleanup.Inner."
            "examples.concurrency_await_dynamic_array_nested_record_field_assignment_index"
            "(ptr %Outer.drop.inner.addr)",
        }
    );
    auto await_dynamic_array_nested_record_field_assignment_index =
        run_program(app, await_dynamic_array_nested_record_field_assignment_index_path);
    assert(await_dynamic_array_nested_record_field_assignment_index.exit_code == 0);
    assert(await_dynamic_array_nested_record_field_assignment_index.stdout_text.empty());
    assert(await_dynamic_array_nested_record_field_assignment_index.stderr_text.empty());

    auto await_dynamic_array_nested_record_field_assignment_index_out_of_bounds_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_record_field_assignment_index_out_of_bounds_main.or";
    auto await_dynamic_array_nested_record_field_assignment_index_out_of_bounds_ir =
        run_emit_llvm(app, await_dynamic_array_nested_record_field_assignment_index_out_of_bounds_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_record_field_assignment_index_out_of_bounds_ir,
        {
            "%tmp8 = getelementptr %record.Outer, ptr %outer.addr, i32 0, i32 0\n"
            "  %tmp9 = getelementptr %record.Inner, ptr %tmp8, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending)\n"
            "  %tmp10 = load i64, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "%outer.inner.values.dynamic_array_index11.length = "
            "extractvalue { ptr, i64, i64 } %outer.inner.values.dynamic_array_index11.descriptor, 1\n"
            "  %outer.inner.values.dynamic_array_index11.in_bounds = icmp ult i64 %tmp10, "
            "%outer.inner.values.dynamic_array_index11.length",
            "br i1 %outer.inner.values.dynamic_array_index11.in_bounds, "
            "label %dynamic_array.aggregate_index.in_bounds.3, "
            "label %dynamic_array.aggregate_index.out_of_bounds.3",
            "dynamic_array.aggregate_index.out_of_bounds.3:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "dynamic_array.aggregate_index.in_bounds.3:\n"
            "  %outer.inner.values.dynamic_array_index11.element.addr = getelementptr i32, "
            "ptr %outer.inner.values.dynamic_array_index11.data, i64 %tmp10\n"
            "  store i32 47, ptr %outer.inner.values.dynamic_array_index11.element.addr",
        }
    );
    auto await_dynamic_array_nested_record_field_assignment_index_out_of_bounds =
        run_program(app, await_dynamic_array_nested_record_field_assignment_index_out_of_bounds_path);
    assert(await_dynamic_array_nested_record_field_assignment_index_out_of_bounds.exit_code == 134);
    assert(await_dynamic_array_nested_record_field_assignment_index_out_of_bounds.stdout_text.empty());
    assert(await_dynamic_array_nested_record_field_assignment_index_out_of_bounds.stderr_text.empty());

    auto await_dynamic_array_push_value_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "examples" / "concurrency_await_dynamic_array_push_value_main.or";
    auto await_dynamic_array_push_value_ir = run_emit_llvm(app, await_dynamic_array_push_value_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_push_value_ir,
        {
            "%pending.task.result = alloca i32",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load i32, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  %values.dynamic_array_append2.descriptor = "
            "load { ptr, i64, i64 }, ptr %values.addr",
            "%values.dynamic_array_append2.has_capacity = icmp ult i64 "
            "%values.dynamic_array_append2.length, %values.dynamic_array_append2.capacity\n"
            "  br i1 %values.dynamic_array_append2.has_capacity, "
            "label %dynamic_array.append.ready.1, label %dynamic_array.append.grow.1",
            "call void @__orison_dynamic_array_grow(ptr sret({ ptr, i64, i64 }) "
            "%values.dynamic_array_append2.grown.addr, ptr byval({ ptr, i64, i64 }) "
            "%values.dynamic_array_append2.grown.input, i64 4, "
            "i64 %values.dynamic_array_append2.next.capacity)",
            "%values.dynamic_array_append2.element.addr = getelementptr i32, "
            "ptr %values.dynamic_array_append2.active.data, "
            "i64 %values.dynamic_array_append2.active.length\n"
            "  store i32 %tmp1, ptr %values.dynamic_array_append2.element.addr",
            "%values.dynamic_array_append2.updated = insertvalue { ptr, i64, i64 } "
            "%values.dynamic_array_append2.active, i64 %values.dynamic_array_append2.next.length, 1\n"
            "  store { ptr, i64, i64 } %values.dynamic_array_append2.updated, ptr %values.addr",
            "%values.dynamic_array_index3.value = load i32, ptr "
            "%values.dynamic_array_index3.element.addr\n"
            "  %tmp4 = sub i32 %values.dynamic_array_index3.value, 47",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%values.dynamic_array_cleanup5.cleanup.data, i64 4, "
            "i64 %values.dynamic_array_cleanup5.cleanup.capacity)\n"
            "  store { ptr, i64, i64 } zeroinitializer, ptr %values.addr\n"
            "  ret i32 %tmp4",
        }
    );
    auto await_dynamic_array_push_value = run_program(app, await_dynamic_array_push_value_path);
    assert(await_dynamic_array_push_value.exit_code == 0);
    assert(await_dynamic_array_push_value.stdout_text.empty());
    assert(await_dynamic_array_push_value.stderr_text.empty());

    auto await_dynamic_array_record_field_push_value_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_record_field_push_value_main.or";
    auto await_dynamic_array_record_field_push_value_ir =
        run_emit_llvm(app, await_dynamic_array_record_field_push_value_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_record_field_push_value_ir,
        {
            "declare void @__orison_dynamic_array_grow(ptr sret({ ptr, i64, i64 }), "
            "ptr byval({ ptr, i64, i64 }), i64, i64)",
            "%tmp4 = getelementptr %record.Holder, ptr %holder.addr, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending)\n"
            "  %tmp5 = load i32, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  %holder.values.dynamic_array_append6.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp4",
            "%holder.values.dynamic_array_append6.has_capacity = icmp ult i64 "
            "%holder.values.dynamic_array_append6.length, "
            "%holder.values.dynamic_array_append6.capacity\n"
            "  br i1 %holder.values.dynamic_array_append6.has_capacity, "
            "label %dynamic_array.append.ready.1, label %dynamic_array.append.grow.1",
            "call void @__orison_dynamic_array_grow(ptr sret({ ptr, i64, i64 }) "
            "%holder.values.dynamic_array_append6.grown.addr, ptr byval({ ptr, i64, i64 }) "
            "%holder.values.dynamic_array_append6.grown.input, i64 4, "
            "i64 %holder.values.dynamic_array_append6.next.capacity)",
            "%holder.values.dynamic_array_append6.element.addr = getelementptr i32, "
            "ptr %holder.values.dynamic_array_append6.active.data, "
            "i64 %holder.values.dynamic_array_append6.active.length\n"
            "  store i32 %tmp5, ptr %holder.values.dynamic_array_append6.element.addr",
            "%holder.values.dynamic_array_append6.updated = insertvalue { ptr, i64, i64 } "
            "%holder.values.dynamic_array_append6.active, "
            "i64 %holder.values.dynamic_array_append6.next.length, 1\n"
            "  store { ptr, i64, i64 } %holder.values.dynamic_array_append6.updated, ptr %tmp4",
            "%tmp9 = load i32, ptr %holder.values.dynamic_array_element_path8.element.addr\n"
            "  %tmp10 = sub i32 %tmp9, 47\n"
            "  call void @__orison_owned_cleanup.Holder."
            "examples.concurrency_await_dynamic_array_record_field_push_value(ptr %holder.addr)\n"
            "  store %record.Holder zeroinitializer, ptr %holder.addr\n"
            "  ret i32 %tmp10",
        }
    );
    auto await_dynamic_array_record_field_push_value =
        run_program(app, await_dynamic_array_record_field_push_value_path);
    assert(await_dynamic_array_record_field_push_value.exit_code == 0);
    assert(await_dynamic_array_record_field_push_value.stdout_text.empty());
    assert(await_dynamic_array_record_field_push_value.stderr_text.empty());

    auto await_dynamic_array_nested_record_field_push_value_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_record_field_push_value_main.or";
    auto await_dynamic_array_nested_record_field_push_value_ir =
        run_emit_llvm(app, await_dynamic_array_nested_record_field_push_value_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_record_field_push_value_ir,
        {
            "%tmp6 = getelementptr %record.Outer, ptr %outer.addr, i32 0, i32 0\n"
            "  %tmp7 = getelementptr %record.Inner, ptr %tmp6, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending)\n"
            "  %tmp8 = load i32, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "%outer.inner.values.dynamic_array_append9.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp7\n"
            "  %outer.inner.values.dynamic_array_append9.data = "
            "extractvalue { ptr, i64, i64 } %outer.inner.values.dynamic_array_append9.descriptor, 0",
            "%outer.inner.values.dynamic_array_append9.has_capacity = icmp ult i64 "
            "%outer.inner.values.dynamic_array_append9.length, "
            "%outer.inner.values.dynamic_array_append9.capacity\n"
            "  br i1 %outer.inner.values.dynamic_array_append9.has_capacity, "
            "label %dynamic_array.append.ready.1, label %dynamic_array.append.grow.1",
            "call void @__orison_dynamic_array_grow(ptr sret({ ptr, i64, i64 }) "
            "%outer.inner.values.dynamic_array_append9.grown.addr, "
            "ptr byval({ ptr, i64, i64 }) %outer.inner.values.dynamic_array_append9.grown.input, "
            "i64 4, i64 %outer.inner.values.dynamic_array_append9.next.capacity)",
            "%outer.inner.values.dynamic_array_append9.element.addr = getelementptr i32, "
            "ptr %outer.inner.values.dynamic_array_append9.active.data, "
            "i64 %outer.inner.values.dynamic_array_append9.active.length\n"
            "  store i32 %tmp8, ptr %outer.inner.values.dynamic_array_append9.element.addr",
            "%outer.inner.values.dynamic_array_append9.updated = insertvalue { ptr, i64, i64 } "
            "%outer.inner.values.dynamic_array_append9.active, "
            "i64 %outer.inner.values.dynamic_array_append9.next.length, 1\n"
            "  store { ptr, i64, i64 } %outer.inner.values.dynamic_array_append9.updated, ptr %tmp7",
            "%tmp13 = load i32, ptr %outer.inner.values.dynamic_array_element_path12.element.addr\n"
            "  %tmp14 = sub i32 %tmp13, 47\n"
            "  call void @__orison_owned_cleanup.Outer."
            "examples.concurrency_await_dynamic_array_nested_record_field_push_value(ptr %outer.addr)",
            "call void @__orison_owned_cleanup.Inner."
            "examples.concurrency_await_dynamic_array_nested_record_field_push_value"
            "(ptr %Outer.drop.inner.addr)",
        }
    );
    auto await_dynamic_array_nested_record_field_push_value =
        run_program(app, await_dynamic_array_nested_record_field_push_value_path);
    assert(await_dynamic_array_nested_record_field_push_value.exit_code == 0);
    assert(await_dynamic_array_nested_record_field_push_value.stdout_text.empty());
    assert(await_dynamic_array_nested_record_field_push_value.stderr_text.empty());

    auto await_dynamic_array_indexed_record_field_push_value_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_indexed_record_field_push_value_main.or";
    auto await_dynamic_array_indexed_record_field_push_value_ir =
        run_emit_llvm(app, await_dynamic_array_indexed_record_field_push_value_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_indexed_record_field_push_value_ir,
        {
            "%tmp13 = getelementptr %record.Holder, ptr %holder.addr, i32 0, i32 0\n"
            "  %tmp14 = getelementptr [2 x %record.Bucket], ptr %tmp13, i64 0, i64 1\n"
            "  %tmp15 = getelementptr %record.Bucket, ptr %tmp14, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending)\n"
            "  %tmp16 = load i32, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "%holder.buckets.element1.values.dynamic_array_append17.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp15",
            "call void @__orison_dynamic_array_grow(ptr sret({ ptr, i64, i64 }) "
            "%holder.buckets.element1.values.dynamic_array_append17.grown.addr, "
            "ptr byval({ ptr, i64, i64 }) "
            "%holder.buckets.element1.values.dynamic_array_append17.grown.input, i64 4, "
            "i64 %holder.buckets.element1.values.dynamic_array_append17.next.capacity)",
            "store i32 %tmp16, ptr "
            "%holder.buckets.element1.values.dynamic_array_append17.element.addr",
            "store { ptr, i64, i64 } "
            "%holder.buckets.element1.values.dynamic_array_append17.updated, ptr %tmp15",
            "%tmp18 = getelementptr %record.Holder, ptr %holder.addr, i32 0, i32 0\n"
            "  %tmp19 = getelementptr [2 x %record.Bucket], ptr %tmp18, i64 0, i64 1\n"
            "  %tmp20 = getelementptr %record.Bucket, ptr %tmp19, i32 0, i32 0\n"
            "  %holder.buckets.element1.values.dynamic_array_element_path21.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp20",
            "%tmp22 = load i32, ptr "
            "%holder.buckets.element1.values.dynamic_array_element_path21.element.addr\n"
            "  %tmp23 = sub i32 %tmp22, 47\n"
            "  call void @__orison_owned_cleanup.Holder."
            "examples.concurrency_await_dynamic_array_indexed_record_field_push_value"
            "(ptr %holder.addr)",
            "call void @__orison_owned_cleanup.Bucket."
            "examples.concurrency_await_dynamic_array_indexed_record_field_push_value"
            "(ptr %Holder.drop.buckets.drop.element.addr)",
        }
    );
    auto await_dynamic_array_indexed_record_field_push_value =
        run_program(app, await_dynamic_array_indexed_record_field_push_value_path);
    assert(await_dynamic_array_indexed_record_field_push_value.exit_code == 0);
    assert(await_dynamic_array_indexed_record_field_push_value.stdout_text.empty());
    assert(await_dynamic_array_indexed_record_field_push_value.stderr_text.empty());

    auto await_dynamic_array_runtime_indexed_record_field_push_value_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_runtime_indexed_record_field_push_value_main.or";
    auto await_dynamic_array_runtime_indexed_record_field_push_value_ir =
        run_emit_llvm(app, await_dynamic_array_runtime_indexed_record_field_push_value_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_runtime_indexed_record_field_push_value_ir,
        {
            "%aggregate_path_index14.in_bounds = icmp ult i64 %selected, 2\n"
            "  br i1 %aggregate_path_index14.in_bounds, label %fixed_array.index.in_bounds.1, "
            "label %fixed_array.index.out_of_bounds.1",
            "%tmp15 = getelementptr [2 x %record.Bucket], ptr %tmp13, i64 0, i64 %selected\n"
            "  %tmp16 = getelementptr %record.Bucket, ptr %tmp15, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending)\n"
            "  %tmp17 = load i32, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "%holder.buckets.element.values.dynamic_array_append18.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp16",
            "store i32 %tmp17, ptr "
            "%holder.buckets.element.values.dynamic_array_append18.element.addr",
            "store { ptr, i64, i64 } "
            "%holder.buckets.element.values.dynamic_array_append18.updated, ptr %tmp16",
            "%aggregate_path_index20.in_bounds = icmp ult i64 %selected, 2\n"
            "  br i1 %aggregate_path_index20.in_bounds, label %fixed_array.index.in_bounds.3, "
            "label %fixed_array.index.out_of_bounds.3",
            "%tmp21 = getelementptr [2 x %record.Bucket], ptr %tmp19, i64 0, i64 %selected\n"
            "  %tmp22 = getelementptr %record.Bucket, ptr %tmp21, i32 0, i32 0\n"
            "  %holder.buckets.element.values.dynamic_array_element_path23.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp22",
            "%tmp24 = load i32, ptr "
            "%holder.buckets.element.values.dynamic_array_element_path23.element.addr\n"
            "  %tmp25 = sub i32 %tmp24, 47\n"
            "  call void @__orison_owned_cleanup.Holder."
            "examples.concurrency_await_dynamic_array_runtime_indexed_record_field_push_value"
            "(ptr %holder.addr)",
        }
    );
    assert(
        await_dynamic_array_runtime_indexed_record_field_push_value_ir.stdout_text.find(
            "%holder.buckets[selected]"
        ) == std::string::npos
    );
    auto await_dynamic_array_runtime_indexed_record_field_push_value =
        run_program(app, await_dynamic_array_runtime_indexed_record_field_push_value_path);
    assert(await_dynamic_array_runtime_indexed_record_field_push_value.exit_code == 0);
    assert(await_dynamic_array_runtime_indexed_record_field_push_value.stdout_text.empty());
    assert(await_dynamic_array_runtime_indexed_record_field_push_value.stderr_text.empty());

    auto await_dynamic_array_runtime_indexed_record_field_push_value_out_of_bounds_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_runtime_indexed_record_field_push_value_out_of_bounds_main.or";
    auto await_dynamic_array_runtime_indexed_record_field_push_value_out_of_bounds_ir =
        run_emit_llvm(app, await_dynamic_array_runtime_indexed_record_field_push_value_out_of_bounds_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_runtime_indexed_record_field_push_value_out_of_bounds_ir,
        {
            "store i64 2, ptr %position.addr",
            "%selected = add i64 0, %tmp12",
            "%aggregate_path_index15.in_bounds = icmp ult i64 %selected, 2\n"
            "  br i1 %aggregate_path_index15.in_bounds, label %fixed_array.index.in_bounds.1, "
            "label %fixed_array.index.out_of_bounds.1\n"
            "fixed_array.index.out_of_bounds.1:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "fixed_array.index.in_bounds.1:\n"
            "  %tmp16 = getelementptr [2 x %record.Bucket], ptr %tmp14, i64 0, i64 %selected\n"
            "  %tmp17 = getelementptr %record.Bucket, ptr %tmp16, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending)",
            "call void @__orison_dynamic_array_grow(ptr sret({ ptr, i64, i64 }) "
            "%holder.buckets.element.values.dynamic_array_append19.grown.addr",
            "store { ptr, i64, i64 } "
            "%holder.buckets.element.values.dynamic_array_append19.updated, ptr %tmp17",
            "%aggregate_path_index21.in_bounds = icmp ult i64 %selected, 2",
            "%holder.buckets.element.values.dynamic_array_element_path24.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp23",
        }
    );
    auto await_dynamic_array_runtime_indexed_record_field_push_value_out_of_bounds =
        run_program(app, await_dynamic_array_runtime_indexed_record_field_push_value_out_of_bounds_path);
    assert(await_dynamic_array_runtime_indexed_record_field_push_value_out_of_bounds.exit_code == 134);
    assert(await_dynamic_array_runtime_indexed_record_field_push_value_out_of_bounds.stdout_text.empty());
    assert(await_dynamic_array_runtime_indexed_record_field_push_value_out_of_bounds.stderr_text.empty());

    auto await_dynamic_array_nested_runtime_indexed_record_field_push_value_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_runtime_indexed_record_field_push_value_main.or";
    auto await_dynamic_array_nested_runtime_indexed_record_field_push_value_ir =
        run_emit_llvm(app, await_dynamic_array_nested_runtime_indexed_record_field_push_value_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_runtime_indexed_record_field_push_value_ir,
        {
            "%aggregate_path_index32.in_bounds = icmp ult i64 %row, 2\n"
            "  br i1 %aggregate_path_index32.in_bounds, label %fixed_array.index.in_bounds.1, "
            "label %fixed_array.index.out_of_bounds.1",
            "%tmp33 = getelementptr [2 x %record.Group], ptr %tmp31, i64 0, i64 %row\n"
            "  %tmp34 = getelementptr %record.Group, ptr %tmp33, i32 0, i32 0\n"
            "  %aggregate_path_index35.in_bounds = icmp ult i64 %column, 2\n"
            "  br i1 %aggregate_path_index35.in_bounds, label %fixed_array.index.in_bounds.2, "
            "label %fixed_array.index.out_of_bounds.2",
            "%tmp36 = getelementptr [2 x %record.Bucket], ptr %tmp34, i64 0, i64 %column\n"
            "  %tmp37 = getelementptr %record.Bucket, ptr %tmp36, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending)\n"
            "  %tmp38 = load i32, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "%holder.groups.element.buckets.element.values.dynamic_array_append39.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp37",
            "store i32 %tmp38, ptr "
            "%holder.groups.element.buckets.element.values.dynamic_array_append39.element.addr",
            "store { ptr, i64, i64 } "
            "%holder.groups.element.buckets.element.values.dynamic_array_append39.updated, ptr %tmp37",
            "%aggregate_path_index41.in_bounds = icmp ult i64 %row, 2",
            "%aggregate_path_index44.in_bounds = icmp ult i64 %column, 2",
            "%holder.groups.element.buckets.element.values.dynamic_array_element_path47.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp46",
            "%tmp48 = load i32, ptr "
            "%holder.groups.element.buckets.element.values.dynamic_array_element_path47.element.addr\n"
            "  %tmp49 = sub i32 %tmp48, 47\n"
            "  call void @__orison_owned_cleanup.Holder."
            "examples.concurrency_await_dynamic_array_nested_runtime_indexed_record_field_push_value"
            "(ptr %holder.addr)",
            "call void @__orison_owned_cleanup.Group."
            "examples.concurrency_await_dynamic_array_nested_runtime_indexed_record_field_push_value"
            "(ptr %Holder.drop.groups.drop.element.addr)",
            "call void @__orison_owned_cleanup.Bucket."
            "examples.concurrency_await_dynamic_array_nested_runtime_indexed_record_field_push_value"
            "(ptr %Group.drop.buckets.drop.element.addr)",
        }
    );
    auto await_dynamic_array_nested_runtime_indexed_record_field_push_value =
        run_program(app, await_dynamic_array_nested_runtime_indexed_record_field_push_value_path);
    assert(await_dynamic_array_nested_runtime_indexed_record_field_push_value.exit_code == 0);
    assert(await_dynamic_array_nested_runtime_indexed_record_field_push_value.stdout_text.empty());
    assert(await_dynamic_array_nested_runtime_indexed_record_field_push_value.stderr_text.empty());

    auto await_dynamic_array_nested_runtime_indexed_record_field_push_value_outer_out_of_bounds_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_runtime_indexed_record_field_push_value_outer_out_of_bounds_main.or";
    auto await_dynamic_array_nested_runtime_indexed_record_field_push_value_outer_out_of_bounds_ir =
        run_emit_llvm(
            app,
            await_dynamic_array_nested_runtime_indexed_record_field_push_value_outer_out_of_bounds_path
        );
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_runtime_indexed_record_field_push_value_outer_out_of_bounds_ir,
        {
            "store i64 2, ptr %position.addr",
            "%row = add i64 0, %tmp30",
            "%aggregate_path_index33.in_bounds = icmp ult i64 %row, 2\n"
            "  br i1 %aggregate_path_index33.in_bounds, label %fixed_array.index.in_bounds.1, "
            "label %fixed_array.index.out_of_bounds.1\n"
            "fixed_array.index.out_of_bounds.1:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "fixed_array.index.in_bounds.1:\n"
            "  %tmp34 = getelementptr [2 x %record.Group], ptr %tmp32, i64 0, i64 %row\n"
            "  %tmp35 = getelementptr %record.Group, ptr %tmp34, i32 0, i32 0\n"
            "  %aggregate_path_index36.in_bounds = icmp ult i64 %column, 2",
            "call void @__orison_task_await(ptr %pending)",
            "call void @__orison_dynamic_array_grow(ptr sret({ ptr, i64, i64 }) "
            "%holder.groups.element.buckets.element.values.dynamic_array_append40.grown.addr",
            "store { ptr, i64, i64 } "
            "%holder.groups.element.buckets.element.values.dynamic_array_append40.updated, ptr %tmp38",
            "%holder.groups.element.buckets.element.values.dynamic_array_element_path48.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp47",
        }
    );
    auto await_dynamic_array_nested_runtime_indexed_record_field_push_value_outer_out_of_bounds =
        run_program(
            app,
            await_dynamic_array_nested_runtime_indexed_record_field_push_value_outer_out_of_bounds_path
        );
    assert(
        await_dynamic_array_nested_runtime_indexed_record_field_push_value_outer_out_of_bounds.exit_code == 134
    );
    assert(
        await_dynamic_array_nested_runtime_indexed_record_field_push_value_outer_out_of_bounds.stdout_text.empty()
    );
    assert(
        await_dynamic_array_nested_runtime_indexed_record_field_push_value_outer_out_of_bounds.stderr_text.empty()
    );

    auto await_dynamic_array_nested_runtime_indexed_record_field_push_value_inner_out_of_bounds_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_runtime_indexed_record_field_push_value_inner_out_of_bounds_main.or";
    auto await_dynamic_array_nested_runtime_indexed_record_field_push_value_inner_out_of_bounds_ir =
        run_emit_llvm(
            app,
            await_dynamic_array_nested_runtime_indexed_record_field_push_value_inner_out_of_bounds_path
        );
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_runtime_indexed_record_field_push_value_inner_out_of_bounds_ir,
        {
            "store i64 2, ptr %position.addr",
            "%column = add i64 0, %tmp30",
            "%row = add i64 0, 1",
            "%aggregate_path_index33.in_bounds = icmp ult i64 %row, 2\n"
            "  br i1 %aggregate_path_index33.in_bounds, label %fixed_array.index.in_bounds.1, "
            "label %fixed_array.index.out_of_bounds.1",
            "fixed_array.index.in_bounds.1:\n"
            "  %tmp34 = getelementptr [2 x %record.Group], ptr %tmp32, i64 0, i64 %row\n"
            "  %tmp35 = getelementptr %record.Group, ptr %tmp34, i32 0, i32 0\n"
            "  %aggregate_path_index36.in_bounds = icmp ult i64 %column, 2\n"
            "  br i1 %aggregate_path_index36.in_bounds, label %fixed_array.index.in_bounds.2, "
            "label %fixed_array.index.out_of_bounds.2\n"
            "fixed_array.index.out_of_bounds.2:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "fixed_array.index.in_bounds.2:\n"
            "  %tmp37 = getelementptr [2 x %record.Bucket], ptr %tmp35, i64 0, i64 %column",
            "call void @__orison_task_await(ptr %pending)",
            "call void @__orison_dynamic_array_grow(ptr sret({ ptr, i64, i64 }) "
            "%holder.groups.element.buckets.element.values.dynamic_array_append40.grown.addr",
            "store { ptr, i64, i64 } "
            "%holder.groups.element.buckets.element.values.dynamic_array_append40.updated, ptr %tmp38",
            "%holder.groups.element.buckets.element.values.dynamic_array_element_path48.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp47",
        }
    );
    auto await_dynamic_array_nested_runtime_indexed_record_field_push_value_inner_out_of_bounds =
        run_program(
            app,
            await_dynamic_array_nested_runtime_indexed_record_field_push_value_inner_out_of_bounds_path
        );
    assert(
        await_dynamic_array_nested_runtime_indexed_record_field_push_value_inner_out_of_bounds.exit_code == 134
    );
    assert(
        await_dynamic_array_nested_runtime_indexed_record_field_push_value_inner_out_of_bounds.stdout_text.empty()
    );
    assert(
        await_dynamic_array_nested_runtime_indexed_record_field_push_value_inner_out_of_bounds.stderr_text.empty()
    );

    auto await_dynamic_array_owned_record_push_value_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_owned_record_push_value_main.or";
    auto await_dynamic_array_owned_record_push_value_ir =
        run_emit_llvm(app, await_dynamic_array_owned_record_push_value_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_owned_record_push_value_ir,
        {
            "%pending.task.result = alloca %record.Payload\n"
            "  %pending = call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.12.0, "
            "ptr %pending.task.env, ptr %pending.task.result, i64 4, ptr null)",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load %record.Payload, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "call void @__orison_dynamic_array_grow(ptr sret({ ptr, i64, i64 }) "
            "%values.dynamic_array_append2.grown.addr, ptr byval({ ptr, i64, i64 }) "
            "%values.dynamic_array_append2.grown.input, i64 4, "
            "i64 %values.dynamic_array_append2.next.capacity)",
            "%values.dynamic_array_append2.element.addr = getelementptr %record.Payload, "
            "ptr %values.dynamic_array_append2.active.data, "
            "i64 %values.dynamic_array_append2.active.length\n"
            "  store %record.Payload %tmp1, ptr %values.dynamic_array_append2.element.addr",
            "store { ptr, i64, i64 } %values.dynamic_array_append2.updated, ptr %values.addr",
            "%tmp4 = getelementptr %record.Payload, "
            "ptr %values.dynamic_array_element_path3.element.addr, i32 0, i32 0\n"
            "  %tmp5 = load i32, ptr %tmp4\n"
            "  %tmp6 = sub i32 %tmp5, 47",
            "%values.dynamic_array_cleanup7.drop.more = icmp ult i64 "
            "%values.dynamic_array_cleanup7.drop.index, %values.dynamic_array_cleanup7.cleanup.length",
            "call void @__orison_owned_cleanup.Payload."
            "examples.concurrency_await_dynamic_array_owned_record_push_value"
            "(ptr %values.dynamic_array_cleanup7.drop.element.addr)",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%values.dynamic_array_cleanup7.cleanup.data, i64 4, "
            "i64 %values.dynamic_array_cleanup7.cleanup.capacity)",
        }
    );
    auto await_dynamic_array_owned_record_push_value =
        run_program(app, await_dynamic_array_owned_record_push_value_path);
    assert(await_dynamic_array_owned_record_push_value.exit_code == 0);
    assert(await_dynamic_array_owned_record_push_value.stdout_text.empty());
    assert(await_dynamic_array_owned_record_push_value.stderr_text.empty());

    auto await_dynamic_array_nested_owned_record_push_value_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_owned_record_push_value_main.or";
    auto await_dynamic_array_nested_owned_record_push_value_ir =
        run_emit_llvm(app, await_dynamic_array_nested_owned_record_push_value_path);
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_owned_record_push_value_ir,
        {
            "%record.Payload = type { { ptr, i64, i64 } }",
            "%pending.task.result = alloca %record.Payload\n"
            "  %pending = call ptr @__orison_task_spawn(ptr @__orison_task_thunk.main.12.0, "
            "ptr %pending.task.env, ptr %pending.task.result, i64 24, ptr null)",
            "call void @__orison_dynamic_array_allocate(ptr sret({ ptr, i64, i64 }) "
            "%values.dynamic_array_alloc.addr, i64 4, i64 0)",
            "store i32 47, ptr %values.dynamic_array_append0.element.addr",
            "%tmp2 = insertvalue %record.Payload undef, { ptr, i64, i64 } %tmp1, 0\n"
            "  store %record.Payload %tmp2, ptr %result_storage\n"
            "  ret void",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load %record.Payload, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "call void @__orison_dynamic_array_grow(ptr sret({ ptr, i64, i64 }) "
            "%payloads.dynamic_array_append2.grown.addr, ptr byval({ ptr, i64, i64 }) "
            "%payloads.dynamic_array_append2.grown.input, i64 24, "
            "i64 %payloads.dynamic_array_append2.next.capacity)",
            "store %record.Payload %tmp1, ptr %payloads.dynamic_array_append2.element.addr",
            "%payloads.dynamic_array_element_path3.in_bounds = icmp ult i64 0, "
            "%payloads.dynamic_array_element_path3.length\n"
            "  br i1 %payloads.dynamic_array_element_path3.in_bounds, "
            "label %dynamic_array.element_path.in_bounds.2, "
            "label %dynamic_array.element_path.out_of_bounds.2",
            "%tmp4 = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_element_path3.element.addr, i32 0, i32 0\n"
            "  %aggregate_path_dynamic_array_index5.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp4",
            "%aggregate_path_dynamic_array_index5.in_bounds = icmp ult i64 0, "
            "%aggregate_path_dynamic_array_index5.length\n"
            "  br i1 %aggregate_path_dynamic_array_index5.in_bounds, "
            "label %aggregate_path.dynamic_array.in_bounds.3, "
            "label %aggregate_path.dynamic_array.out_of_bounds.3",
            "%aggregate_path_dynamic_array_index5.element.addr = getelementptr i32, "
            "ptr %aggregate_path_dynamic_array_index5.data, i64 0\n"
            "  %tmp6 = load i32, ptr %aggregate_path_dynamic_array_index5.element.addr\n"
            "  %tmp7 = sub i32 %tmp6, 47",
            "define void @__orison_owned_cleanup.Payload."
            "examples.concurrency_await_dynamic_array_nested_owned_record_push_value(ptr %value)",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%Payload.drop.values.cleanup.data, i64 4, "
            "i64 %Payload.drop.values.cleanup.capacity)",
            "call void @__orison_owned_cleanup.Payload."
            "examples.concurrency_await_dynamic_array_nested_owned_record_push_value"
            "(ptr %payloads.dynamic_array_cleanup8.drop.element.addr)",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%payloads.dynamic_array_cleanup8.cleanup.data, i64 24, "
            "i64 %payloads.dynamic_array_cleanup8.cleanup.capacity)",
        }
    );
    auto await_dynamic_array_nested_owned_record_push_value =
        run_program(app, await_dynamic_array_nested_owned_record_push_value_path);
    assert(await_dynamic_array_nested_owned_record_push_value.exit_code == 0);
    assert(await_dynamic_array_nested_owned_record_push_value.stdout_text.empty());
    assert(await_dynamic_array_nested_owned_record_push_value.stderr_text.empty());

    auto await_dynamic_array_nested_owned_record_push_value_inner_out_of_bounds_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_owned_record_push_value_inner_out_of_bounds_main.or";
    auto await_dynamic_array_nested_owned_record_push_value_inner_out_of_bounds_ir =
        run_emit_llvm(
            app,
            await_dynamic_array_nested_owned_record_push_value_inner_out_of_bounds_path
        );
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_owned_record_push_value_inner_out_of_bounds_ir,
        {
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load %record.Payload, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "store %record.Payload %tmp1, ptr %payloads.dynamic_array_append2.element.addr",
            "%payloads.dynamic_array_element_path3.in_bounds = icmp ult i64 0, "
            "%payloads.dynamic_array_element_path3.length\n"
            "  br i1 %payloads.dynamic_array_element_path3.in_bounds, "
            "label %dynamic_array.element_path.in_bounds.2, "
            "label %dynamic_array.element_path.out_of_bounds.2",
            "dynamic_array.element_path.in_bounds.2:\n"
            "  %payloads.dynamic_array_element_path3.data = "
            "extractvalue { ptr, i64, i64 } %payloads.dynamic_array_element_path3.descriptor, 0\n"
            "  %payloads.dynamic_array_element_path3.element.addr = "
            "getelementptr %record.Payload, ptr %payloads.dynamic_array_element_path3.data, i64 0\n"
            "  %tmp4 = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_element_path3.element.addr, i32 0, i32 0",
            "%aggregate_path_dynamic_array_index5.in_bounds = icmp ult i64 1, "
            "%aggregate_path_dynamic_array_index5.length\n"
            "  br i1 %aggregate_path_dynamic_array_index5.in_bounds, "
            "label %aggregate_path.dynamic_array.in_bounds.3, "
            "label %aggregate_path.dynamic_array.out_of_bounds.3\n"
            "aggregate_path.dynamic_array.out_of_bounds.3:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "aggregate_path.dynamic_array.in_bounds.3:\n"
            "  %aggregate_path_dynamic_array_index5.data = "
            "extractvalue { ptr, i64, i64 } %aggregate_path_dynamic_array_index5.descriptor, 0\n"
            "  %aggregate_path_dynamic_array_index5.element.addr = getelementptr i32, "
            "ptr %aggregate_path_dynamic_array_index5.data, i64 1\n"
            "  %tmp6 = load i32, ptr %aggregate_path_dynamic_array_index5.element.addr",
        }
    );
    auto await_dynamic_array_nested_owned_record_push_value_inner_out_of_bounds =
        run_program(
            app,
            await_dynamic_array_nested_owned_record_push_value_inner_out_of_bounds_path
        );
    assert(await_dynamic_array_nested_owned_record_push_value_inner_out_of_bounds.exit_code == 134);
    assert(await_dynamic_array_nested_owned_record_push_value_inner_out_of_bounds.stdout_text.empty());
    assert(await_dynamic_array_nested_owned_record_push_value_inner_out_of_bounds.stderr_text.empty());

    auto await_dynamic_array_nested_owned_record_push_value_outer_out_of_bounds_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_owned_record_push_value_outer_out_of_bounds_main.or";
    auto await_dynamic_array_nested_owned_record_push_value_outer_out_of_bounds_ir =
        run_emit_llvm(
            app,
            await_dynamic_array_nested_owned_record_push_value_outer_out_of_bounds_path
        );
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_owned_record_push_value_outer_out_of_bounds_ir,
        {
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load %record.Payload, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "store %record.Payload %tmp1, ptr %payloads.dynamic_array_append2.element.addr",
            "%payloads.dynamic_array_element_path3.in_bounds = icmp ult i64 1, "
            "%payloads.dynamic_array_element_path3.length\n"
            "  br i1 %payloads.dynamic_array_element_path3.in_bounds, "
            "label %dynamic_array.element_path.in_bounds.2, "
            "label %dynamic_array.element_path.out_of_bounds.2\n"
            "dynamic_array.element_path.out_of_bounds.2:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "dynamic_array.element_path.in_bounds.2:\n"
            "  %payloads.dynamic_array_element_path3.data = "
            "extractvalue { ptr, i64, i64 } %payloads.dynamic_array_element_path3.descriptor, 0\n"
            "  %payloads.dynamic_array_element_path3.element.addr = "
            "getelementptr %record.Payload, ptr %payloads.dynamic_array_element_path3.data, i64 1\n"
            "  %tmp4 = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_element_path3.element.addr, i32 0, i32 0\n"
            "  %aggregate_path_dynamic_array_index5.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp4",
            "%aggregate_path_dynamic_array_index5.in_bounds = icmp ult i64 0, "
            "%aggregate_path_dynamic_array_index5.length",
        }
    );
    auto await_dynamic_array_nested_owned_record_push_value_outer_out_of_bounds =
        run_program(
            app,
            await_dynamic_array_nested_owned_record_push_value_outer_out_of_bounds_path
        );
    assert(await_dynamic_array_nested_owned_record_push_value_outer_out_of_bounds.exit_code == 134);
    assert(await_dynamic_array_nested_owned_record_push_value_outer_out_of_bounds.stdout_text.empty());
    assert(await_dynamic_array_nested_owned_record_push_value_outer_out_of_bounds.stderr_text.empty());

    auto await_dynamic_array_nested_owned_record_push_value_runtime_indexed_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_owned_record_push_value_runtime_indexed_main.or";
    auto await_dynamic_array_nested_owned_record_push_value_runtime_indexed_ir =
        run_emit_llvm(
            app,
            await_dynamic_array_nested_owned_record_push_value_runtime_indexed_path
        );
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_owned_record_push_value_runtime_indexed_ir,
        {
            "%outer = add i64 0, 0\n"
            "  %inner = add i64 0, 0",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load %record.Payload, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "%payloads.dynamic_array_element_path3.in_bounds = icmp ult i64 %outer, "
            "%payloads.dynamic_array_element_path3.length",
            "%payloads.dynamic_array_element_path3.element.addr = "
            "getelementptr %record.Payload, ptr %payloads.dynamic_array_element_path3.data, i64 %outer",
            "%aggregate_path_dynamic_array_index5.in_bounds = icmp ult i64 %inner, "
            "%aggregate_path_dynamic_array_index5.length",
            "%aggregate_path_dynamic_array_index5.element.addr = getelementptr i32, "
            "ptr %aggregate_path_dynamic_array_index5.data, i64 %inner\n"
            "  %tmp6 = load i32, ptr %aggregate_path_dynamic_array_index5.element.addr\n"
            "  %tmp7 = sub i32 %tmp6, 47",
            "call void @__orison_owned_cleanup.Payload."
            "examples.concurrency_await_dynamic_array_nested_owned_record_push_value_runtime_indexed"
            "(ptr %payloads.dynamic_array_cleanup8.drop.element.addr)",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%payloads.dynamic_array_cleanup8.cleanup.data, i64 24, "
            "i64 %payloads.dynamic_array_cleanup8.cleanup.capacity)",
        }
    );
    auto await_dynamic_array_nested_owned_record_push_value_runtime_indexed =
        run_program(
            app,
            await_dynamic_array_nested_owned_record_push_value_runtime_indexed_path
        );
    assert(await_dynamic_array_nested_owned_record_push_value_runtime_indexed.exit_code == 0);
    assert(await_dynamic_array_nested_owned_record_push_value_runtime_indexed.stdout_text.empty());
    assert(await_dynamic_array_nested_owned_record_push_value_runtime_indexed.stderr_text.empty());

    auto await_dynamic_array_nested_owned_record_push_value_runtime_indexed_inner_out_of_bounds_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_owned_record_push_value_runtime_indexed_inner_out_of_bounds_main.or";
    auto await_dynamic_array_nested_owned_record_push_value_runtime_indexed_inner_out_of_bounds_ir =
        run_emit_llvm(
            app,
            await_dynamic_array_nested_owned_record_push_value_runtime_indexed_inner_out_of_bounds_path
        );
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_owned_record_push_value_runtime_indexed_inner_out_of_bounds_ir,
        {
            "%outer = add i64 0, 0\n"
            "  %inner = add i64 0, 1",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load %record.Payload, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "%payloads.dynamic_array_element_path3.in_bounds = icmp ult i64 %outer, "
            "%payloads.dynamic_array_element_path3.length",
            "dynamic_array.element_path.in_bounds.2:\n"
            "  %payloads.dynamic_array_element_path3.data = "
            "extractvalue { ptr, i64, i64 } %payloads.dynamic_array_element_path3.descriptor, 0\n"
            "  %payloads.dynamic_array_element_path3.element.addr = "
            "getelementptr %record.Payload, ptr %payloads.dynamic_array_element_path3.data, i64 %outer\n"
            "  %tmp4 = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_element_path3.element.addr, i32 0, i32 0",
            "%aggregate_path_dynamic_array_index5.in_bounds = icmp ult i64 %inner, "
            "%aggregate_path_dynamic_array_index5.length\n"
            "  br i1 %aggregate_path_dynamic_array_index5.in_bounds, "
            "label %aggregate_path.dynamic_array.in_bounds.3, "
            "label %aggregate_path.dynamic_array.out_of_bounds.3\n"
            "aggregate_path.dynamic_array.out_of_bounds.3:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "aggregate_path.dynamic_array.in_bounds.3:\n"
            "  %aggregate_path_dynamic_array_index5.data = "
            "extractvalue { ptr, i64, i64 } %aggregate_path_dynamic_array_index5.descriptor, 0\n"
            "  %aggregate_path_dynamic_array_index5.element.addr = getelementptr i32, "
            "ptr %aggregate_path_dynamic_array_index5.data, i64 %inner\n"
            "  %tmp6 = load i32, ptr %aggregate_path_dynamic_array_index5.element.addr",
        }
    );
    auto await_dynamic_array_nested_owned_record_push_value_runtime_indexed_inner_out_of_bounds =
        run_program(
            app,
            await_dynamic_array_nested_owned_record_push_value_runtime_indexed_inner_out_of_bounds_path
        );
    assert(
        await_dynamic_array_nested_owned_record_push_value_runtime_indexed_inner_out_of_bounds.exit_code == 134
    );
    assert(
        await_dynamic_array_nested_owned_record_push_value_runtime_indexed_inner_out_of_bounds.stdout_text.empty()
    );
    assert(
        await_dynamic_array_nested_owned_record_push_value_runtime_indexed_inner_out_of_bounds.stderr_text.empty()
    );

    auto await_dynamic_array_nested_owned_record_push_value_runtime_indexed_outer_out_of_bounds_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_owned_record_push_value_runtime_indexed_outer_out_of_bounds_main.or";
    auto await_dynamic_array_nested_owned_record_push_value_runtime_indexed_outer_out_of_bounds_ir =
        run_emit_llvm(
            app,
            await_dynamic_array_nested_owned_record_push_value_runtime_indexed_outer_out_of_bounds_path
        );
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_owned_record_push_value_runtime_indexed_outer_out_of_bounds_ir,
        {
            "%outer = add i64 0, 1\n"
            "  %inner = add i64 0, 0",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load %record.Payload, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "%payloads.dynamic_array_element_path3.in_bounds = icmp ult i64 %outer, "
            "%payloads.dynamic_array_element_path3.length\n"
            "  br i1 %payloads.dynamic_array_element_path3.in_bounds, "
            "label %dynamic_array.element_path.in_bounds.2, "
            "label %dynamic_array.element_path.out_of_bounds.2\n"
            "dynamic_array.element_path.out_of_bounds.2:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "dynamic_array.element_path.in_bounds.2:\n"
            "  %payloads.dynamic_array_element_path3.data = "
            "extractvalue { ptr, i64, i64 } %payloads.dynamic_array_element_path3.descriptor, 0\n"
            "  %payloads.dynamic_array_element_path3.element.addr = "
            "getelementptr %record.Payload, ptr %payloads.dynamic_array_element_path3.data, i64 %outer\n"
            "  %tmp4 = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_element_path3.element.addr, i32 0, i32 0\n"
            "  %aggregate_path_dynamic_array_index5.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp4",
            "%aggregate_path_dynamic_array_index5.in_bounds = icmp ult i64 %inner, "
            "%aggregate_path_dynamic_array_index5.length",
        }
    );
    auto await_dynamic_array_nested_owned_record_push_value_runtime_indexed_outer_out_of_bounds =
        run_program(
            app,
            await_dynamic_array_nested_owned_record_push_value_runtime_indexed_outer_out_of_bounds_path
        );
    assert(
        await_dynamic_array_nested_owned_record_push_value_runtime_indexed_outer_out_of_bounds.exit_code == 134
    );
    assert(
        await_dynamic_array_nested_owned_record_push_value_runtime_indexed_outer_out_of_bounds.stdout_text.empty()
    );
    assert(
        await_dynamic_array_nested_owned_record_push_value_runtime_indexed_outer_out_of_bounds.stderr_text.empty()
    );

    auto await_dynamic_array_nested_owned_record_runtime_indexed_assignment_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_owned_record_runtime_indexed_assignment_main.or";
    auto await_dynamic_array_nested_owned_record_runtime_indexed_assignment_ir =
        run_emit_llvm(
            app,
            await_dynamic_array_nested_owned_record_runtime_indexed_assignment_path
        );
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_owned_record_runtime_indexed_assignment_ir,
        {
            "%outer = add i64 0, 0\n"
            "  %inner = add i64 0, 0",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load %record.Payload, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "%payloads.dynamic_array_index3.in_bounds = icmp ult i64 %outer, "
            "%payloads.dynamic_array_index3.length",
            "%payloads.dynamic_array_index3.element.addr = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_index3.data, i64 %outer",
            "%payloads.element.values.dynamic_array_index5.in_bounds = icmp ult i64 %inner, "
            "%payloads.element.values.dynamic_array_index5.length",
            "%payloads.element.values.dynamic_array_index5.element.addr = getelementptr i32, "
            "ptr %payloads.element.values.dynamic_array_index5.data, i64 %inner\n"
            "  store i32 53, ptr %payloads.element.values.dynamic_array_index5.element.addr",
            "%payloads.dynamic_array_element_path6.in_bounds = icmp ult i64 %outer, "
            "%payloads.dynamic_array_element_path6.length",
            "%aggregate_path_dynamic_array_index8.in_bounds = icmp ult i64 %inner, "
            "%aggregate_path_dynamic_array_index8.length",
            "%aggregate_path_dynamic_array_index8.element.addr = getelementptr i32, "
            "ptr %aggregate_path_dynamic_array_index8.data, i64 %inner\n"
            "  %tmp9 = load i32, ptr %aggregate_path_dynamic_array_index8.element.addr\n"
            "  %tmp10 = sub i32 %tmp9, 53",
            "call void @__orison_owned_cleanup.Payload."
            "examples.concurrency_await_dynamic_array_nested_owned_record_runtime_indexed_assignment"
            "(ptr %payloads.dynamic_array_cleanup11.drop.element.addr)",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%payloads.dynamic_array_cleanup11.cleanup.data, i64 24, "
            "i64 %payloads.dynamic_array_cleanup11.cleanup.capacity)",
        }
    );
    auto await_dynamic_array_nested_owned_record_runtime_indexed_assignment =
        run_program(
            app,
            await_dynamic_array_nested_owned_record_runtime_indexed_assignment_path
        );
    assert(await_dynamic_array_nested_owned_record_runtime_indexed_assignment.exit_code == 0);
    assert(await_dynamic_array_nested_owned_record_runtime_indexed_assignment.stdout_text.empty());
    assert(await_dynamic_array_nested_owned_record_runtime_indexed_assignment.stderr_text.empty());

    auto await_dynamic_array_nested_owned_record_runtime_indexed_assignment_inner_out_of_bounds_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_owned_record_runtime_indexed_assignment_"
        "inner_out_of_bounds_main.or";
    auto await_dynamic_array_nested_owned_record_runtime_indexed_assignment_inner_out_of_bounds_ir =
        run_emit_llvm(
            app,
            await_dynamic_array_nested_owned_record_runtime_indexed_assignment_inner_out_of_bounds_path
        );
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_owned_record_runtime_indexed_assignment_inner_out_of_bounds_ir,
        {
            "%outer = add i64 0, 0\n"
            "  %inner = add i64 0, 1",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load %record.Payload, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "%payloads.dynamic_array_index3.in_bounds = icmp ult i64 %outer, "
            "%payloads.dynamic_array_index3.length\n"
            "  br i1 %payloads.dynamic_array_index3.in_bounds, "
            "label %dynamic_array.aggregate_index.in_bounds.2, "
            "label %dynamic_array.aggregate_index.out_of_bounds.2",
            "dynamic_array.aggregate_index.in_bounds.2:\n"
            "  %payloads.dynamic_array_index3.element.addr = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_index3.data, i64 %outer\n"
            "  %tmp4 = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_index3.element.addr, i32 0, i32 0",
            "%payloads.element.values.dynamic_array_index5.in_bounds = icmp ult i64 %inner, "
            "%payloads.element.values.dynamic_array_index5.length\n"
            "  br i1 %payloads.element.values.dynamic_array_index5.in_bounds, "
            "label %dynamic_array.aggregate_index.in_bounds.3, "
            "label %dynamic_array.aggregate_index.out_of_bounds.3\n"
            "dynamic_array.aggregate_index.out_of_bounds.3:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "dynamic_array.aggregate_index.in_bounds.3:\n"
            "  %payloads.element.values.dynamic_array_index5.element.addr = getelementptr i32, "
            "ptr %payloads.element.values.dynamic_array_index5.data, i64 %inner\n"
            "  store i32 53, ptr %payloads.element.values.dynamic_array_index5.element.addr",
        }
    );
    auto await_dynamic_array_nested_owned_record_runtime_indexed_assignment_inner_out_of_bounds =
        run_program(
            app,
            await_dynamic_array_nested_owned_record_runtime_indexed_assignment_inner_out_of_bounds_path
        );
    assert(
        await_dynamic_array_nested_owned_record_runtime_indexed_assignment_inner_out_of_bounds.exit_code == 134
    );
    assert(
        await_dynamic_array_nested_owned_record_runtime_indexed_assignment_inner_out_of_bounds.stdout_text.empty()
    );
    assert(
        await_dynamic_array_nested_owned_record_runtime_indexed_assignment_inner_out_of_bounds.stderr_text.empty()
    );

    auto await_dynamic_array_nested_owned_record_runtime_indexed_assignment_outer_out_of_bounds_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_owned_record_runtime_indexed_assignment_"
        "outer_out_of_bounds_main.or";
    auto await_dynamic_array_nested_owned_record_runtime_indexed_assignment_outer_out_of_bounds_ir =
        run_emit_llvm(
            app,
            await_dynamic_array_nested_owned_record_runtime_indexed_assignment_outer_out_of_bounds_path
        );
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_owned_record_runtime_indexed_assignment_outer_out_of_bounds_ir,
        {
            "%outer = add i64 0, 1\n"
            "  %inner = add i64 0, 0",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load %record.Payload, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "%payloads.dynamic_array_index3.in_bounds = icmp ult i64 %outer, "
            "%payloads.dynamic_array_index3.length\n"
            "  br i1 %payloads.dynamic_array_index3.in_bounds, "
            "label %dynamic_array.aggregate_index.in_bounds.2, "
            "label %dynamic_array.aggregate_index.out_of_bounds.2\n"
            "dynamic_array.aggregate_index.out_of_bounds.2:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "dynamic_array.aggregate_index.in_bounds.2:\n"
            "  %payloads.dynamic_array_index3.element.addr = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_index3.data, i64 %outer\n"
            "  %tmp4 = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_index3.element.addr, i32 0, i32 0\n"
            "  %payloads.element.values.dynamic_array_index5.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp4",
            "%payloads.element.values.dynamic_array_index5.in_bounds = icmp ult i64 %inner, "
            "%payloads.element.values.dynamic_array_index5.length",
            "%payloads.element.values.dynamic_array_index5.element.addr = getelementptr i32, "
            "ptr %payloads.element.values.dynamic_array_index5.data, i64 %inner\n"
            "  store i32 53, ptr %payloads.element.values.dynamic_array_index5.element.addr",
        }
    );
    auto await_dynamic_array_nested_owned_record_runtime_indexed_assignment_outer_out_of_bounds =
        run_program(
            app,
            await_dynamic_array_nested_owned_record_runtime_indexed_assignment_outer_out_of_bounds_path
        );
    assert(
        await_dynamic_array_nested_owned_record_runtime_indexed_assignment_outer_out_of_bounds.exit_code == 134
    );
    assert(
        await_dynamic_array_nested_owned_record_runtime_indexed_assignment_outer_out_of_bounds.stdout_text.empty()
    );
    assert(
        await_dynamic_array_nested_owned_record_runtime_indexed_assignment_outer_out_of_bounds.stderr_text.empty()
    );

    auto await_dynamic_array_nested_owned_record_awaited_inner_assignment_index_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_owned_record_awaited_inner_assignment_index_main.or";
    auto await_dynamic_array_nested_owned_record_awaited_inner_assignment_index_ir =
        run_emit_llvm(
            app,
            await_dynamic_array_nested_owned_record_awaited_inner_assignment_index_path
        );
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_owned_record_awaited_inner_assignment_index_ir,
        {
            "%pending_payload.task.result = alloca %record.Payload",
            "%pending_index.task.result = alloca i64",
            "call void @__orison_task_await(ptr %pending_payload)\n"
            "  %tmp2 = load %record.Payload, ptr %pending_payload.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending_payload)",
            "%payloads.dynamic_array_index4.in_bounds = icmp ult i64 %outer, "
            "%payloads.dynamic_array_index4.length",
            "dynamic_array.aggregate_index.in_bounds.3:\n"
            "  %payloads.dynamic_array_index4.element.addr = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_index4.data, i64 %outer\n"
            "  %tmp5 = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_index4.element.addr, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending_index)\n"
            "  %tmp6 = load i64, ptr %pending_index.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending_index)",
            "%payloads.element.values.dynamic_array_index7.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp5",
            "%payloads.element.values.dynamic_array_index7.in_bounds = icmp ult i64 %tmp6, "
            "%payloads.element.values.dynamic_array_index7.length",
            "%payloads.element.values.dynamic_array_index7.element.addr = getelementptr i32, "
            "ptr %payloads.element.values.dynamic_array_index7.data, i64 %tmp6\n"
            "  store i32 53, ptr %payloads.element.values.dynamic_array_index7.element.addr",
            "%aggregate_path_dynamic_array_index10.element.addr = getelementptr i32, "
            "ptr %aggregate_path_dynamic_array_index10.data, i64 0\n"
            "  %tmp11 = load i32, ptr %aggregate_path_dynamic_array_index10.element.addr\n"
            "  %tmp12 = sub i32 %tmp11, 53",
            "call void @__orison_owned_cleanup.Payload."
            "examples.concurrency_await_dynamic_array_nested_owned_record_awaited_inner_assignment_index"
            "(ptr %payloads.dynamic_array_cleanup13.drop.element.addr)",
        }
    );
    auto await_dynamic_array_nested_owned_record_awaited_inner_assignment_index =
        run_program(
            app,
            await_dynamic_array_nested_owned_record_awaited_inner_assignment_index_path
        );
    assert(await_dynamic_array_nested_owned_record_awaited_inner_assignment_index.exit_code == 0);
    assert(await_dynamic_array_nested_owned_record_awaited_inner_assignment_index.stdout_text.empty());
    assert(await_dynamic_array_nested_owned_record_awaited_inner_assignment_index.stderr_text.empty());

    auto await_dynamic_array_nested_owned_record_awaited_inner_assignment_index_out_of_bounds_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_owned_record_awaited_inner_assignment_index_"
        "out_of_bounds_main.or";
    auto await_dynamic_array_nested_owned_record_awaited_inner_assignment_index_out_of_bounds_ir =
        run_emit_llvm(
            app,
            await_dynamic_array_nested_owned_record_awaited_inner_assignment_index_out_of_bounds_path
        );
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_owned_record_awaited_inner_assignment_index_out_of_bounds_ir,
        {
            "%pending_index.task.result = alloca i64",
            "dynamic_array.aggregate_index.in_bounds.3:\n"
            "  %payloads.dynamic_array_index4.element.addr = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_index4.data, i64 %outer\n"
            "  %tmp5 = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_index4.element.addr, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending_index)\n"
            "  %tmp6 = load i64, ptr %pending_index.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending_index)",
            "%payloads.element.values.dynamic_array_index7.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp5",
            "%payloads.element.values.dynamic_array_index7.in_bounds = icmp ult i64 %tmp6, "
            "%payloads.element.values.dynamic_array_index7.length\n"
            "  br i1 %payloads.element.values.dynamic_array_index7.in_bounds, "
            "label %dynamic_array.aggregate_index.in_bounds.4, "
            "label %dynamic_array.aggregate_index.out_of_bounds.4\n"
            "dynamic_array.aggregate_index.out_of_bounds.4:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "dynamic_array.aggregate_index.in_bounds.4:\n"
            "  %payloads.element.values.dynamic_array_index7.element.addr = getelementptr i32, "
            "ptr %payloads.element.values.dynamic_array_index7.data, i64 %tmp6\n"
            "  store i32 53, ptr %payloads.element.values.dynamic_array_index7.element.addr",
            "store i64 1, ptr %result_storage",
        }
    );
    auto await_dynamic_array_nested_owned_record_awaited_inner_assignment_index_out_of_bounds =
        run_program(
            app,
            await_dynamic_array_nested_owned_record_awaited_inner_assignment_index_out_of_bounds_path
        );
    assert(
        await_dynamic_array_nested_owned_record_awaited_inner_assignment_index_out_of_bounds.exit_code == 134
    );
    assert(
        await_dynamic_array_nested_owned_record_awaited_inner_assignment_index_out_of_bounds.stdout_text.empty()
    );
    assert(
        await_dynamic_array_nested_owned_record_awaited_inner_assignment_index_out_of_bounds.stderr_text.empty()
    );

    auto await_dynamic_array_nested_owned_record_awaited_outer_assignment_index_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_owned_record_awaited_outer_assignment_index_main.or";
    auto await_dynamic_array_nested_owned_record_awaited_outer_assignment_index_ir =
        run_emit_llvm(
            app,
            await_dynamic_array_nested_owned_record_awaited_outer_assignment_index_path
        );
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_owned_record_awaited_outer_assignment_index_ir,
        {
            "%pending_index.task.result = alloca i64",
            "call void @__orison_task_await(ptr %pending_index)\n"
            "  %tmp4 = load i64, ptr %pending_index.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending_index)\n"
            "  %payloads.dynamic_array_index5.descriptor = "
            "load { ptr, i64, i64 }, ptr %payloads.addr",
            "%payloads.dynamic_array_index5.in_bounds = icmp ult i64 %tmp4, "
            "%payloads.dynamic_array_index5.length",
            "dynamic_array.aggregate_index.in_bounds.3:\n"
            "  %payloads.dynamic_array_index5.element.addr = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_index5.data, i64 %tmp4\n"
            "  %tmp6 = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_index5.element.addr, i32 0, i32 0\n"
            "  %payloads.element.values.dynamic_array_index7.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp6",
            "%payloads.element.values.dynamic_array_index7.in_bounds = icmp ult i64 %inner, "
            "%payloads.element.values.dynamic_array_index7.length",
            "%payloads.element.values.dynamic_array_index7.element.addr = getelementptr i32, "
            "ptr %payloads.element.values.dynamic_array_index7.data, i64 %inner\n"
            "  store i32 53, ptr %payloads.element.values.dynamic_array_index7.element.addr",
            "%aggregate_path_dynamic_array_index10.element.addr = getelementptr i32, "
            "ptr %aggregate_path_dynamic_array_index10.data, i64 %inner\n"
            "  %tmp11 = load i32, ptr %aggregate_path_dynamic_array_index10.element.addr\n"
            "  %tmp12 = sub i32 %tmp11, 53",
            "call void @__orison_owned_cleanup.Payload."
            "examples.concurrency_await_dynamic_array_nested_owned_record_awaited_outer_assignment_index"
            "(ptr %payloads.dynamic_array_cleanup13.drop.element.addr)",
            "store i64 0, ptr %result_storage",
        }
    );
    auto await_dynamic_array_nested_owned_record_awaited_outer_assignment_index =
        run_program(
            app,
            await_dynamic_array_nested_owned_record_awaited_outer_assignment_index_path
        );
    assert(await_dynamic_array_nested_owned_record_awaited_outer_assignment_index.exit_code == 0);
    assert(await_dynamic_array_nested_owned_record_awaited_outer_assignment_index.stdout_text.empty());
    assert(await_dynamic_array_nested_owned_record_awaited_outer_assignment_index.stderr_text.empty());

    auto await_dynamic_array_nested_owned_record_awaited_outer_assignment_index_out_of_bounds_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_owned_record_awaited_outer_assignment_index_"
        "out_of_bounds_main.or";
    auto await_dynamic_array_nested_owned_record_awaited_outer_assignment_index_out_of_bounds_ir =
        run_emit_llvm(
            app,
            await_dynamic_array_nested_owned_record_awaited_outer_assignment_index_out_of_bounds_path
        );
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_owned_record_awaited_outer_assignment_index_out_of_bounds_ir,
        {
            "%pending_index.task.result = alloca i64",
            "call void @__orison_task_await(ptr %pending_index)\n"
            "  %tmp4 = load i64, ptr %pending_index.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending_index)\n"
            "  %payloads.dynamic_array_index5.descriptor = "
            "load { ptr, i64, i64 }, ptr %payloads.addr",
            "%payloads.dynamic_array_index5.in_bounds = icmp ult i64 %tmp4, "
            "%payloads.dynamic_array_index5.length\n"
            "  br i1 %payloads.dynamic_array_index5.in_bounds, "
            "label %dynamic_array.aggregate_index.in_bounds.3, "
            "label %dynamic_array.aggregate_index.out_of_bounds.3\n"
            "dynamic_array.aggregate_index.out_of_bounds.3:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "dynamic_array.aggregate_index.in_bounds.3:\n"
            "  %payloads.dynamic_array_index5.element.addr = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_index5.data, i64 %tmp4\n"
            "  %tmp6 = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_index5.element.addr, i32 0, i32 0\n"
            "  %payloads.element.values.dynamic_array_index7.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp6",
            "%payloads.element.values.dynamic_array_index7.in_bounds = icmp ult i64 %inner, "
            "%payloads.element.values.dynamic_array_index7.length",
            "%payloads.element.values.dynamic_array_index7.element.addr = getelementptr i32, "
            "ptr %payloads.element.values.dynamic_array_index7.data, i64 %inner\n"
            "  store i32 53, ptr %payloads.element.values.dynamic_array_index7.element.addr",
            "store i64 1, ptr %result_storage",
        }
    );
    auto await_dynamic_array_nested_owned_record_awaited_outer_assignment_index_out_of_bounds =
        run_program(
            app,
            await_dynamic_array_nested_owned_record_awaited_outer_assignment_index_out_of_bounds_path
        );
    assert(
        await_dynamic_array_nested_owned_record_awaited_outer_assignment_index_out_of_bounds.exit_code == 134
    );
    assert(
        await_dynamic_array_nested_owned_record_awaited_outer_assignment_index_out_of_bounds.stdout_text.empty()
    );
    assert(
        await_dynamic_array_nested_owned_record_awaited_outer_assignment_index_out_of_bounds.stderr_text.empty()
    );

    auto await_dynamic_array_nested_owned_record_awaited_assignment_indices_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_owned_record_awaited_assignment_indices_main.or";
    auto await_dynamic_array_nested_owned_record_awaited_assignment_indices_ir =
        run_emit_llvm(
            app,
            await_dynamic_array_nested_owned_record_awaited_assignment_indices_path
        );
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_owned_record_awaited_assignment_indices_ir,
        {
            "%pending_outer.task.result = alloca i64",
            "%pending_inner.task.result = alloca i64",
            "call void @__orison_task_await(ptr %pending_outer)\n"
            "  %tmp5 = load i64, ptr %pending_outer.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending_outer)\n"
            "  %payloads.dynamic_array_index6.descriptor = "
            "load { ptr, i64, i64 }, ptr %payloads.addr",
            "%payloads.dynamic_array_index6.in_bounds = icmp ult i64 %tmp5, "
            "%payloads.dynamic_array_index6.length",
            "dynamic_array.aggregate_index.in_bounds.4:\n"
            "  %payloads.dynamic_array_index6.element.addr = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_index6.data, i64 %tmp5\n"
            "  %tmp7 = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_index6.element.addr, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending_inner)\n"
            "  %tmp8 = load i64, ptr %pending_inner.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending_inner)\n"
            "  %payloads.element.values.dynamic_array_index9.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp7",
            "%payloads.element.values.dynamic_array_index9.in_bounds = icmp ult i64 %tmp8, "
            "%payloads.element.values.dynamic_array_index9.length",
            "%payloads.element.values.dynamic_array_index9.element.addr = getelementptr i32, "
            "ptr %payloads.element.values.dynamic_array_index9.data, i64 %tmp8\n"
            "  store i32 53, ptr %payloads.element.values.dynamic_array_index9.element.addr",
            "%aggregate_path_dynamic_array_index12.element.addr = getelementptr i32, "
            "ptr %aggregate_path_dynamic_array_index12.data, i64 0\n"
            "  %tmp13 = load i32, ptr %aggregate_path_dynamic_array_index12.element.addr\n"
            "  %tmp14 = sub i32 %tmp13, 53",
            "call void @__orison_owned_cleanup.Payload."
            "examples.concurrency_await_dynamic_array_nested_owned_record_awaited_assignment_indices"
            "(ptr %payloads.dynamic_array_cleanup15.drop.element.addr)",
            "define private void @__orison_task_thunk.main.16.1(ptr %environment, ptr %result_storage) {\n"
            "entry:\n"
            "  store i64 0, ptr %result_storage",
            "define private void @__orison_task_thunk.main.18.2(ptr %environment, ptr %result_storage) {\n"
            "entry:\n"
            "  store i64 0, ptr %result_storage",
        }
    );
    auto await_dynamic_array_nested_owned_record_awaited_assignment_indices =
        run_program(
            app,
            await_dynamic_array_nested_owned_record_awaited_assignment_indices_path
        );
    assert(await_dynamic_array_nested_owned_record_awaited_assignment_indices.exit_code == 0);
    assert(await_dynamic_array_nested_owned_record_awaited_assignment_indices.stdout_text.empty());
    assert(await_dynamic_array_nested_owned_record_awaited_assignment_indices.stderr_text.empty());

    auto await_dynamic_array_nested_owned_record_awaited_assignment_indices_inner_out_of_bounds_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_owned_record_awaited_assignment_indices_"
        "inner_out_of_bounds_main.or";
    auto await_dynamic_array_nested_owned_record_awaited_assignment_indices_inner_out_of_bounds_ir =
        run_emit_llvm(
            app,
            await_dynamic_array_nested_owned_record_awaited_assignment_indices_inner_out_of_bounds_path
        );
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_owned_record_awaited_assignment_indices_inner_out_of_bounds_ir,
        {
            "%pending_outer.task.result = alloca i64",
            "%pending_inner.task.result = alloca i64",
            "call void @__orison_task_await(ptr %pending_outer)\n"
            "  %tmp5 = load i64, ptr %pending_outer.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending_outer)\n"
            "  %payloads.dynamic_array_index6.descriptor = "
            "load { ptr, i64, i64 }, ptr %payloads.addr",
            "%payloads.dynamic_array_index6.in_bounds = icmp ult i64 %tmp5, "
            "%payloads.dynamic_array_index6.length",
            "dynamic_array.aggregate_index.in_bounds.4:\n"
            "  %payloads.dynamic_array_index6.element.addr = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_index6.data, i64 %tmp5\n"
            "  %tmp7 = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_index6.element.addr, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending_inner)\n"
            "  %tmp8 = load i64, ptr %pending_inner.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending_inner)\n"
            "  %payloads.element.values.dynamic_array_index9.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp7",
            "%payloads.element.values.dynamic_array_index9.in_bounds = icmp ult i64 %tmp8, "
            "%payloads.element.values.dynamic_array_index9.length\n"
            "  br i1 %payloads.element.values.dynamic_array_index9.in_bounds, "
            "label %dynamic_array.aggregate_index.in_bounds.5, "
            "label %dynamic_array.aggregate_index.out_of_bounds.5\n"
            "dynamic_array.aggregate_index.out_of_bounds.5:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "dynamic_array.aggregate_index.in_bounds.5:\n"
            "  %payloads.element.values.dynamic_array_index9.element.addr = getelementptr i32, "
            "ptr %payloads.element.values.dynamic_array_index9.data, i64 %tmp8\n"
            "  store i32 53, ptr %payloads.element.values.dynamic_array_index9.element.addr",
            "define private void @__orison_task_thunk.main.16.1(ptr %environment, ptr %result_storage) {\n"
            "entry:\n"
            "  store i64 0, ptr %result_storage",
            "define private void @__orison_task_thunk.main.18.2(ptr %environment, ptr %result_storage) {\n"
            "entry:\n"
            "  store i64 1, ptr %result_storage",
        }
    );
    auto await_dynamic_array_nested_owned_record_awaited_assignment_indices_inner_out_of_bounds =
        run_program(
            app,
            await_dynamic_array_nested_owned_record_awaited_assignment_indices_inner_out_of_bounds_path
        );
    assert(
        await_dynamic_array_nested_owned_record_awaited_assignment_indices_inner_out_of_bounds.exit_code == 134
    );
    assert(
        await_dynamic_array_nested_owned_record_awaited_assignment_indices_inner_out_of_bounds.stdout_text.empty()
    );
    assert(
        await_dynamic_array_nested_owned_record_awaited_assignment_indices_inner_out_of_bounds.stderr_text.empty()
    );

    auto await_dynamic_array_nested_owned_record_awaited_assignment_indices_outer_out_of_bounds_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_owned_record_awaited_assignment_indices_"
        "outer_out_of_bounds_main.or";
    auto await_dynamic_array_nested_owned_record_awaited_assignment_indices_outer_out_of_bounds_ir =
        run_emit_llvm(
            app,
            await_dynamic_array_nested_owned_record_awaited_assignment_indices_outer_out_of_bounds_path
        );
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_owned_record_awaited_assignment_indices_outer_out_of_bounds_ir,
        {
            "%pending_outer.task.result = alloca i64",
            "%pending_inner.task.result = alloca i64",
            "call void @__orison_task_await(ptr %pending_outer)\n"
            "  %tmp5 = load i64, ptr %pending_outer.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending_outer)\n"
            "  %payloads.dynamic_array_index6.descriptor = "
            "load { ptr, i64, i64 }, ptr %payloads.addr",
            "%payloads.dynamic_array_index6.in_bounds = icmp ult i64 %tmp5, "
            "%payloads.dynamic_array_index6.length\n"
            "  br i1 %payloads.dynamic_array_index6.in_bounds, "
            "label %dynamic_array.aggregate_index.in_bounds.4, "
            "label %dynamic_array.aggregate_index.out_of_bounds.4\n"
            "dynamic_array.aggregate_index.out_of_bounds.4:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "dynamic_array.aggregate_index.in_bounds.4:\n"
            "  %payloads.dynamic_array_index6.element.addr = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_index6.data, i64 %tmp5\n"
            "  %tmp7 = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_index6.element.addr, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending_inner)\n"
            "  %tmp8 = load i64, ptr %pending_inner.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending_inner)\n"
            "  %payloads.element.values.dynamic_array_index9.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp7",
            "%payloads.element.values.dynamic_array_index9.element.addr = getelementptr i32, "
            "ptr %payloads.element.values.dynamic_array_index9.data, i64 %tmp8\n"
            "  store i32 53, ptr %payloads.element.values.dynamic_array_index9.element.addr",
            "define private void @__orison_task_thunk.main.16.1(ptr %environment, ptr %result_storage) {\n"
            "entry:\n"
            "  store i64 1, ptr %result_storage",
            "define private void @__orison_task_thunk.main.18.2(ptr %environment, ptr %result_storage) {\n"
            "entry:\n"
            "  store i64 0, ptr %result_storage",
        }
    );
    auto await_dynamic_array_nested_owned_record_awaited_assignment_indices_outer_out_of_bounds =
        run_program(
            app,
            await_dynamic_array_nested_owned_record_awaited_assignment_indices_outer_out_of_bounds_path
        );
    assert(
        await_dynamic_array_nested_owned_record_awaited_assignment_indices_outer_out_of_bounds.exit_code == 134
    );
    assert(
        await_dynamic_array_nested_owned_record_awaited_assignment_indices_outer_out_of_bounds.stdout_text.empty()
    );
    assert(
        await_dynamic_array_nested_owned_record_awaited_assignment_indices_outer_out_of_bounds.stderr_text.empty()
    );

    auto await_dynamic_array_nested_owned_record_awaited_read_indices_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_owned_record_awaited_read_indices_main.or";
    auto await_dynamic_array_nested_owned_record_awaited_read_indices_ir =
        run_emit_llvm(
            app,
            await_dynamic_array_nested_owned_record_awaited_read_indices_path
        );
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_owned_record_awaited_read_indices_ir,
        {
            "%pending_outer.task.result = alloca i64",
            "%pending_inner.task.result = alloca i64",
            "call void @__orison_task_await(ptr %pending_outer)\n"
            "  %tmp5 = load i64, ptr %pending_outer.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending_outer)\n"
            "  %payloads.dynamic_array_element_path6.descriptor = "
            "load { ptr, i64, i64 }, ptr %payloads.addr",
            "%payloads.dynamic_array_element_path6.in_bounds = icmp ult i64 %tmp5, "
            "%payloads.dynamic_array_element_path6.length",
            "dynamic_array.element_path.in_bounds.4:\n"
            "  %payloads.dynamic_array_element_path6.data = extractvalue { ptr, i64, i64 } "
            "%payloads.dynamic_array_element_path6.descriptor, 0\n"
            "  %payloads.dynamic_array_element_path6.element.addr = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_element_path6.data, i64 %tmp5\n"
            "  %tmp7 = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_element_path6.element.addr, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending_inner)\n"
            "  %tmp8 = load i64, ptr %pending_inner.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending_inner)\n"
            "  %aggregate_path_dynamic_array_index9.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp7",
            "%aggregate_path_dynamic_array_index9.in_bounds = icmp ult i64 %tmp8, "
            "%aggregate_path_dynamic_array_index9.length",
            "%aggregate_path_dynamic_array_index9.element.addr = getelementptr i32, "
            "ptr %aggregate_path_dynamic_array_index9.data, i64 %tmp8\n"
            "  %tmp10 = load i32, ptr %aggregate_path_dynamic_array_index9.element.addr\n"
            "  %tmp11 = sub i32 %tmp10, 47",
            "call void @__orison_owned_cleanup.Payload."
            "examples.concurrency_await_dynamic_array_nested_owned_record_awaited_read_indices"
            "(ptr %payloads.dynamic_array_cleanup12.drop.element.addr)",
            "define private void @__orison_task_thunk.main.16.1(ptr %environment, ptr %result_storage) {\n"
            "entry:\n"
            "  store i64 0, ptr %result_storage",
            "define private void @__orison_task_thunk.main.18.2(ptr %environment, ptr %result_storage) {\n"
            "entry:\n"
            "  store i64 0, ptr %result_storage",
        }
    );
    auto await_dynamic_array_nested_owned_record_awaited_read_indices =
        run_program(
            app,
            await_dynamic_array_nested_owned_record_awaited_read_indices_path
        );
    assert(await_dynamic_array_nested_owned_record_awaited_read_indices.exit_code == 0);
    assert(await_dynamic_array_nested_owned_record_awaited_read_indices.stdout_text.empty());
    assert(await_dynamic_array_nested_owned_record_awaited_read_indices.stderr_text.empty());

    auto await_dynamic_array_nested_owned_record_awaited_read_indices_inner_out_of_bounds_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_owned_record_awaited_read_indices_"
        "inner_out_of_bounds_main.or";
    auto await_dynamic_array_nested_owned_record_awaited_read_indices_inner_out_of_bounds_ir =
        run_emit_llvm(
            app,
            await_dynamic_array_nested_owned_record_awaited_read_indices_inner_out_of_bounds_path
        );
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_owned_record_awaited_read_indices_inner_out_of_bounds_ir,
        {
            "%pending_outer.task.result = alloca i64",
            "%pending_inner.task.result = alloca i64",
            "call void @__orison_task_await(ptr %pending_outer)\n"
            "  %tmp5 = load i64, ptr %pending_outer.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending_outer)\n"
            "  %payloads.dynamic_array_element_path6.descriptor = "
            "load { ptr, i64, i64 }, ptr %payloads.addr",
            "dynamic_array.element_path.in_bounds.4:\n"
            "  %payloads.dynamic_array_element_path6.data = extractvalue { ptr, i64, i64 } "
            "%payloads.dynamic_array_element_path6.descriptor, 0\n"
            "  %payloads.dynamic_array_element_path6.element.addr = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_element_path6.data, i64 %tmp5\n"
            "  %tmp7 = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_element_path6.element.addr, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending_inner)\n"
            "  %tmp8 = load i64, ptr %pending_inner.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending_inner)\n"
            "  %aggregate_path_dynamic_array_index9.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp7",
            "%aggregate_path_dynamic_array_index9.in_bounds = icmp ult i64 %tmp8, "
            "%aggregate_path_dynamic_array_index9.length\n"
            "  br i1 %aggregate_path_dynamic_array_index9.in_bounds, "
            "label %aggregate_path.dynamic_array.in_bounds.5, "
            "label %aggregate_path.dynamic_array.out_of_bounds.5\n"
            "aggregate_path.dynamic_array.out_of_bounds.5:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "aggregate_path.dynamic_array.in_bounds.5:\n"
            "  %aggregate_path_dynamic_array_index9.data = extractvalue { ptr, i64, i64 } "
            "%aggregate_path_dynamic_array_index9.descriptor, 0\n"
            "  %aggregate_path_dynamic_array_index9.element.addr = getelementptr i32, "
            "ptr %aggregate_path_dynamic_array_index9.data, i64 %tmp8\n"
            "  %tmp10 = load i32, ptr %aggregate_path_dynamic_array_index9.element.addr",
            "define private void @__orison_task_thunk.main.16.1(ptr %environment, ptr %result_storage) {\n"
            "entry:\n"
            "  store i64 0, ptr %result_storage",
            "define private void @__orison_task_thunk.main.18.2(ptr %environment, ptr %result_storage) {\n"
            "entry:\n"
            "  store i64 1, ptr %result_storage",
        }
    );
    auto await_dynamic_array_nested_owned_record_awaited_read_indices_inner_out_of_bounds =
        run_program(
            app,
            await_dynamic_array_nested_owned_record_awaited_read_indices_inner_out_of_bounds_path
        );
    assert(
        await_dynamic_array_nested_owned_record_awaited_read_indices_inner_out_of_bounds.exit_code == 134
    );
    assert(
        await_dynamic_array_nested_owned_record_awaited_read_indices_inner_out_of_bounds.stdout_text.empty()
    );
    assert(
        await_dynamic_array_nested_owned_record_awaited_read_indices_inner_out_of_bounds.stderr_text.empty()
    );

    auto await_dynamic_array_nested_owned_record_awaited_read_indices_outer_out_of_bounds_path =
        std::filesystem::path(ORISON_SOURCE_DIR) / "examples" /
        "concurrency_await_dynamic_array_nested_owned_record_awaited_read_indices_"
        "outer_out_of_bounds_main.or";
    auto await_dynamic_array_nested_owned_record_awaited_read_indices_outer_out_of_bounds_ir =
        run_emit_llvm(
            app,
            await_dynamic_array_nested_owned_record_awaited_read_indices_outer_out_of_bounds_path
        );
    assert_success_with_stdout_contains(
        await_dynamic_array_nested_owned_record_awaited_read_indices_outer_out_of_bounds_ir,
        {
            "%pending_outer.task.result = alloca i64",
            "%pending_inner.task.result = alloca i64",
            "call void @__orison_task_await(ptr %pending_outer)\n"
            "  %tmp5 = load i64, ptr %pending_outer.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending_outer)\n"
            "  %payloads.dynamic_array_element_path6.descriptor = "
            "load { ptr, i64, i64 }, ptr %payloads.addr",
            "%payloads.dynamic_array_element_path6.in_bounds = icmp ult i64 %tmp5, "
            "%payloads.dynamic_array_element_path6.length\n"
            "  br i1 %payloads.dynamic_array_element_path6.in_bounds, "
            "label %dynamic_array.element_path.in_bounds.4, "
            "label %dynamic_array.element_path.out_of_bounds.4\n"
            "dynamic_array.element_path.out_of_bounds.4:\n"
            "  call void @__orison_dynamic_array_bounds_failed()\n"
            "  unreachable\n"
            "dynamic_array.element_path.in_bounds.4:\n"
            "  %payloads.dynamic_array_element_path6.data = extractvalue { ptr, i64, i64 } "
            "%payloads.dynamic_array_element_path6.descriptor, 0\n"
            "  %payloads.dynamic_array_element_path6.element.addr = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_element_path6.data, i64 %tmp5\n"
            "  %tmp7 = getelementptr %record.Payload, "
            "ptr %payloads.dynamic_array_element_path6.element.addr, i32 0, i32 0\n"
            "  call void @__orison_task_await(ptr %pending_inner)\n"
            "  %tmp8 = load i64, ptr %pending_inner.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending_inner)\n"
            "  %aggregate_path_dynamic_array_index9.descriptor = "
            "load { ptr, i64, i64 }, ptr %tmp7",
            "%aggregate_path_dynamic_array_index9.element.addr = getelementptr i32, "
            "ptr %aggregate_path_dynamic_array_index9.data, i64 %tmp8\n"
            "  %tmp10 = load i32, ptr %aggregate_path_dynamic_array_index9.element.addr",
            "define private void @__orison_task_thunk.main.16.1(ptr %environment, ptr %result_storage) {\n"
            "entry:\n"
            "  store i64 1, ptr %result_storage",
            "define private void @__orison_task_thunk.main.18.2(ptr %environment, ptr %result_storage) {\n"
            "entry:\n"
            "  store i64 0, ptr %result_storage",
        }
    );
    auto await_dynamic_array_nested_owned_record_awaited_read_indices_outer_out_of_bounds =
        run_program(
            app,
            await_dynamic_array_nested_owned_record_awaited_read_indices_outer_out_of_bounds_path
        );
    assert(
        await_dynamic_array_nested_owned_record_awaited_read_indices_outer_out_of_bounds.exit_code == 134
    );
    assert(
        await_dynamic_array_nested_owned_record_awaited_read_indices_outer_out_of_bounds.stdout_text.empty()
    );
    assert(
        await_dynamic_array_nested_owned_record_awaited_read_indices_outer_out_of_bounds.stderr_text.empty()
    );

    auto tail_call_abandoned_cleanup_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "tail_call_abandoned_concurrency_cleanup_run.or";

    auto abandoned_dynamic_array_results_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "concurrency_abandoned_dynamic_array_results_run.or";
    auto abandoned_dynamic_array_results_ir = run_emit_llvm(app, abandoned_dynamic_array_results_path);
    assert_success_with_stdout_contains(
        abandoned_dynamic_array_results_ir,
        {
            "declare void @__orison_task_await(ptr)",
            "declare void @__orison_thread_join(ptr)",
            "call void @__orison_thread_join(ptr %worker)\n"
            "  %tmp2.descriptor = load { ptr, i64, i64 }, ptr %worker.thread.result",
            "call void @__orison_dynamic_array_deallocate(ptr %tmp2.cleanup.data, "
            "i64 4, i64 %tmp2.cleanup.capacity)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %worker)",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp3.descriptor = load { ptr, i64, i64 }, ptr %pending.task.result",
            "call void @__orison_dynamic_array_deallocate(ptr %tmp3.cleanup.data, "
            "i64 4, i64 %tmp3.cleanup.capacity)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
        }
    );
    auto abandoned_dynamic_array_results_run = run_program(app, abandoned_dynamic_array_results_path);
    assert(abandoned_dynamic_array_results_run.exit_code == 0);
    assert(abandoned_dynamic_array_results_run.stdout_text.empty());
    assert(abandoned_dynamic_array_results_run.stderr_text.empty());

    auto abandoned_nested_dynamic_array_results_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "concurrency_abandoned_nested_dynamic_array_results_run.or";
    auto abandoned_nested_dynamic_array_results_ir = run_emit_llvm(
        app,
        abandoned_nested_dynamic_array_results_path
    );
    assert_success_with_stdout_contains(
        abandoned_nested_dynamic_array_results_ir,
        {
            "define void @__orison_owned_cleanup.DynamicArray_UInt32_."
            "tests.concurrency_abandoned_nested_dynamic_array_results(ptr %value)",
            "call void @__orison_thread_join(ptr %worker)\n"
            "  br label %worker.dynamic_array_cleanup2.cleanup.entry",
            "%worker.dynamic_array_cleanup2.drop.index = phi i64",
            "%worker.dynamic_array_cleanup2.drop.more = icmp ult i64 "
            "%worker.dynamic_array_cleanup2.drop.index, "
            "%worker.dynamic_array_cleanup2.cleanup.length",
            "call void @__orison_owned_cleanup.DynamicArray_UInt32_."
            "tests.concurrency_abandoned_nested_dynamic_array_results"
            "(ptr %worker.dynamic_array_cleanup2.drop.element.addr)",
            "worker.dynamic_array_cleanup2.drop.done:\n"
            "  call void @__orison_dynamic_array_deallocate(ptr "
            "%worker.dynamic_array_cleanup2.cleanup.data, i64 24, "
            "i64 %worker.dynamic_array_cleanup2.cleanup.capacity)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %worker)",
            "call void @__orison_task_await(ptr %pending)\n"
            "  br label %pending.dynamic_array_cleanup3.cleanup.entry",
            "%pending.dynamic_array_cleanup3.drop.index = phi i64",
            "%pending.dynamic_array_cleanup3.drop.more = icmp ult i64 "
            "%pending.dynamic_array_cleanup3.drop.index, "
            "%pending.dynamic_array_cleanup3.cleanup.length",
            "call void @__orison_owned_cleanup.DynamicArray_UInt32_."
            "tests.concurrency_abandoned_nested_dynamic_array_results"
            "(ptr %pending.dynamic_array_cleanup3.drop.element.addr)",
            "pending.dynamic_array_cleanup3.drop.done:\n"
            "  call void @__orison_dynamic_array_deallocate(ptr "
            "%pending.dynamic_array_cleanup3.cleanup.data, i64 24, "
            "i64 %pending.dynamic_array_cleanup3.cleanup.capacity)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
        }
    );
    auto const& abandoned_nested_ir = abandoned_nested_dynamic_array_results_ir.stdout_text;
    auto abandoned_nested_task_thunk = abandoned_nested_ir.find(
        "define private void @__orison_task_thunk.main.12.0"
    );
    auto abandoned_nested_thread_thunk = abandoned_nested_ir.find(
        "define private void @__orison_thread_thunk.main.22.1"
    );
    auto abandoned_nested_task_second_element = abandoned_nested_ir.find(
        "store { ptr, i64, i64 } %tmp4, ptr %outer.dynamic_array_append5.element.addr",
        abandoned_nested_task_thunk
    );
    auto abandoned_nested_task_second_length = abandoned_nested_ir.find(
        "%outer.dynamic_array_append5.next.length = add i64 "
        "%outer.dynamic_array_append5.active.length, 1",
        abandoned_nested_task_second_element
    );
    auto abandoned_nested_task_result_store = abandoned_nested_ir.find(
        "store { ptr, i64, i64 } %tmp6, ptr %result_storage",
        abandoned_nested_task_second_length
    );
    auto abandoned_nested_thread_second_element = abandoned_nested_ir.find(
        "store { ptr, i64, i64 } %tmp4, ptr %outer.dynamic_array_append5.element.addr",
        abandoned_nested_thread_thunk
    );
    auto abandoned_nested_thread_second_length = abandoned_nested_ir.find(
        "%outer.dynamic_array_append5.next.length = add i64 "
        "%outer.dynamic_array_append5.active.length, 1",
        abandoned_nested_thread_second_element
    );
    auto abandoned_nested_thread_result_store = abandoned_nested_ir.find(
        "store { ptr, i64, i64 } %tmp6, ptr %result_storage",
        abandoned_nested_thread_second_length
    );
    assert(abandoned_nested_task_thunk != std::string::npos);
    assert(abandoned_nested_thread_thunk != std::string::npos);
    assert(abandoned_nested_task_second_element != std::string::npos);
    assert(abandoned_nested_task_second_length != std::string::npos);
    assert(abandoned_nested_task_result_store != std::string::npos);
    assert(abandoned_nested_thread_second_element != std::string::npos);
    assert(abandoned_nested_thread_second_length != std::string::npos);
    assert(abandoned_nested_thread_result_store != std::string::npos);
    assert(abandoned_nested_task_thunk < abandoned_nested_task_second_element);
    assert(abandoned_nested_task_second_element < abandoned_nested_task_second_length);
    assert(abandoned_nested_task_second_length < abandoned_nested_task_result_store);
    assert(abandoned_nested_task_result_store < abandoned_nested_thread_thunk);
    assert(abandoned_nested_thread_thunk < abandoned_nested_thread_second_element);
    assert(abandoned_nested_thread_second_element < abandoned_nested_thread_second_length);
    assert(abandoned_nested_thread_second_length < abandoned_nested_thread_result_store);
    auto abandoned_nested_dynamic_array_results_run = run_program(
        app,
        abandoned_nested_dynamic_array_results_path
    );
    assert(abandoned_nested_dynamic_array_results_run.exit_code == 0);
    assert(abandoned_nested_dynamic_array_results_run.stdout_text.empty());
    assert(abandoned_nested_dynamic_array_results_run.stderr_text.empty());

    auto consumed_nested_dynamic_array_results_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "concurrency_consumed_nested_dynamic_array_results_run.or";
    auto consumed_nested_dynamic_array_results_ir = run_emit_llvm(
        app,
        consumed_nested_dynamic_array_results_path
    );
    assert_success_with_stdout_contains(
        consumed_nested_dynamic_array_results_ir,
        {
            "define void @__orison_owned_cleanup.DynamicArray_UInt32_."
            "tests.concurrency_consumed_nested_dynamic_array_results(ptr %value)",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load { ptr, i64, i64 }, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  %task_values.addr = alloca { ptr, i64, i64 }\n"
            "  store { ptr, i64, i64 } %tmp1, ptr %task_values.addr",
            "%task_values.element.dynamic_array_index3.in_bounds = icmp ult i64 0, "
            "%task_values.element.dynamic_array_index3.length",
            "store i32 19, ptr %task_values.element.dynamic_array_index3.element.addr",
            "call void @__orison_thread_join(ptr %worker)\n"
            "  %tmp5 = load { ptr, i64, i64 }, ptr %worker.thread.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %worker)\n"
            "  %thread_values.addr = alloca { ptr, i64, i64 }\n"
            "  store { ptr, i64, i64 } %tmp5, ptr %thread_values.addr",
            "%thread_values.element.dynamic_array_index7.in_bounds = icmp ult i64 0, "
            "%thread_values.element.dynamic_array_index7.length",
            "store i32 23, ptr %thread_values.element.dynamic_array_index7.element.addr",
            "call void @__orison_owned_cleanup.DynamicArray_UInt32_."
            "tests.concurrency_consumed_nested_dynamic_array_results"
            "(ptr %thread_values.dynamic_array_cleanup16.drop.element.addr)",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%thread_values.dynamic_array_cleanup16.cleanup.data, i64 24, "
            "i64 %thread_values.dynamic_array_cleanup16.cleanup.capacity)",
            "call void @__orison_owned_cleanup.DynamicArray_UInt32_."
            "tests.concurrency_consumed_nested_dynamic_array_results"
            "(ptr %task_values.dynamic_array_cleanup17.drop.element.addr)",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%task_values.dynamic_array_cleanup17.cleanup.data, i64 24, "
            "i64 %task_values.dynamic_array_cleanup17.cleanup.capacity)",
        }
    );
    auto consumed_thread_cleanup = consumed_nested_dynamic_array_results_ir.stdout_text.find(
        "thread_values.dynamic_array_cleanup16.cleanup.entry:"
    );
    auto consumed_task_cleanup = consumed_nested_dynamic_array_results_ir.stdout_text.find(
        "task_values.dynamic_array_cleanup17.cleanup.entry:"
    );
    assert(consumed_thread_cleanup != std::string::npos);
    assert(consumed_task_cleanup != std::string::npos);
    assert(consumed_thread_cleanup < consumed_task_cleanup);
    auto consumed_nested_dynamic_array_results_run = run_program(
        app,
        consumed_nested_dynamic_array_results_path
    );
    assert(consumed_nested_dynamic_array_results_run.exit_code == 0);
    assert(consumed_nested_dynamic_array_results_run.stdout_text.empty());
    assert(consumed_nested_dynamic_array_results_run.stderr_text.empty());

    auto multi_element_nested_dynamic_array_results_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "concurrency_multi_element_nested_dynamic_array_results_run.or";
    auto multi_element_nested_dynamic_array_results_ir = run_emit_llvm(
        app,
        multi_element_nested_dynamic_array_results_path
    );
    assert_success_with_stdout_contains(
        multi_element_nested_dynamic_array_results_ir,
        {
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load { ptr, i64, i64 }, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "%task_values.element.dynamic_array_index3.in_bounds = icmp ult i64 1, "
            "%task_values.element.dynamic_array_index3.length",
            "store i32 5, ptr %task_values.element.dynamic_array_index3.element.addr",
            "call void @__orison_thread_join(ptr %worker)\n"
            "  %tmp5 = load { ptr, i64, i64 }, ptr %worker.thread.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %worker)",
            "%thread_values.element.dynamic_array_index7.in_bounds = icmp ult i64 0, "
            "%thread_values.element.dynamic_array_index7.length",
            "store i32 10, ptr %thread_values.element.dynamic_array_index7.element.addr",
            "%thread_values.dynamic_array_cleanup40.drop.more = icmp ult i64 "
            "%thread_values.dynamic_array_cleanup40.drop.index, "
            "%thread_values.dynamic_array_cleanup40.cleanup.length",
            "call void @__orison_owned_cleanup.DynamicArray_UInt32_."
            "tests.concurrency_multi_element_nested_dynamic_array_results"
            "(ptr %thread_values.dynamic_array_cleanup40.drop.element.addr)",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%thread_values.dynamic_array_cleanup40.cleanup.data, i64 24, "
            "i64 %thread_values.dynamic_array_cleanup40.cleanup.capacity)",
            "%task_values.dynamic_array_cleanup41.drop.more = icmp ult i64 "
            "%task_values.dynamic_array_cleanup41.drop.index, "
            "%task_values.dynamic_array_cleanup41.cleanup.length",
            "call void @__orison_owned_cleanup.DynamicArray_UInt32_."
            "tests.concurrency_multi_element_nested_dynamic_array_results"
            "(ptr %task_values.dynamic_array_cleanup41.drop.element.addr)",
            "call void @__orison_dynamic_array_deallocate(ptr "
            "%task_values.dynamic_array_cleanup41.cleanup.data, i64 24, "
            "i64 %task_values.dynamic_array_cleanup41.cleanup.capacity)",
        }
    );
    auto const& multi_element_nested_ir = multi_element_nested_dynamic_array_results_ir.stdout_text;
    auto multi_element_task_thunk = multi_element_nested_ir.find(
        "define private void @__orison_task_thunk.main.12.0"
    );
    auto multi_element_thread_thunk = multi_element_nested_ir.find(
        "define private void @__orison_thread_thunk.main.27.1"
    );
    auto multi_element_task_inner_growth = multi_element_nested_ir.find(
        "i64 4, i64 %first.dynamic_array_append0.next.capacity)",
        multi_element_task_thunk
    );
    auto multi_element_task_outer_growth = multi_element_nested_ir.find(
        "i64 24, i64 %outer.dynamic_array_append7.next.capacity)",
        multi_element_task_inner_growth
    );
    auto multi_element_task_result_store = multi_element_nested_ir.find(
        "store { ptr, i64, i64 } %tmp8, ptr %result_storage",
        multi_element_task_outer_growth
    );
    auto multi_element_thread_inner_growth = multi_element_nested_ir.find(
        "i64 4, i64 %first.dynamic_array_append0.next.capacity)",
        multi_element_thread_thunk
    );
    auto multi_element_thread_outer_growth = multi_element_nested_ir.find(
        "i64 24, i64 %outer.dynamic_array_append7.next.capacity)",
        multi_element_thread_inner_growth
    );
    auto multi_element_thread_result_store = multi_element_nested_ir.find(
        "store { ptr, i64, i64 } %tmp8, ptr %result_storage",
        multi_element_thread_outer_growth
    );
    assert(multi_element_task_thunk != std::string::npos);
    assert(multi_element_thread_thunk != std::string::npos);
    assert(multi_element_task_inner_growth != std::string::npos);
    assert(multi_element_task_outer_growth != std::string::npos);
    assert(multi_element_task_result_store != std::string::npos);
    assert(multi_element_thread_inner_growth != std::string::npos);
    assert(multi_element_thread_outer_growth != std::string::npos);
    assert(multi_element_thread_result_store != std::string::npos);
    assert(multi_element_task_thunk < multi_element_task_inner_growth);
    assert(multi_element_task_inner_growth < multi_element_task_outer_growth);
    assert(multi_element_task_outer_growth < multi_element_task_result_store);
    assert(multi_element_task_result_store < multi_element_thread_thunk);
    assert(multi_element_thread_thunk < multi_element_thread_inner_growth);
    assert(multi_element_thread_inner_growth < multi_element_thread_outer_growth);
    assert(multi_element_thread_outer_growth < multi_element_thread_result_store);
    auto multi_element_thread_cleanup = multi_element_nested_ir.find(
        "thread_values.dynamic_array_cleanup40.cleanup.entry:"
    );
    auto multi_element_task_cleanup = multi_element_nested_ir.find(
        "task_values.dynamic_array_cleanup41.cleanup.entry:"
    );
    assert(multi_element_thread_cleanup != std::string::npos);
    assert(multi_element_task_cleanup != std::string::npos);
    assert(multi_element_thread_cleanup < multi_element_task_cleanup);
    auto multi_element_nested_dynamic_array_results_run = run_program(
        app,
        multi_element_nested_dynamic_array_results_path
    );
    assert(multi_element_nested_dynamic_array_results_run.exit_code == 0);
    assert(multi_element_nested_dynamic_array_results_run.stdout_text.empty());
    assert(multi_element_nested_dynamic_array_results_run.stderr_text.empty());

    auto three_level_dynamic_array_results_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "concurrency_three_level_dynamic_array_results_run.or";
    auto three_level_dynamic_array_results_ir = run_emit_llvm(
        app,
        three_level_dynamic_array_results_path
    );
    assert_success_with_stdout_contains(
        three_level_dynamic_array_results_ir,
        {
            "define void @__orison_owned_cleanup.DynamicArray_UInt32_."
            "tests.concurrency_three_level_dynamic_array_results(ptr %value)",
            "define void @__orison_owned_cleanup.DynamicArray_DynamicArray_UInt32__."
            "tests.concurrency_three_level_dynamic_array_results(ptr %value)",
            "call void @__orison_owned_cleanup.DynamicArray_UInt32_."
            "tests.concurrency_three_level_dynamic_array_results"
            "(ptr %DynamicArray_DynamicArray_UInt32__.drop.drop.element.addr)",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load { ptr, i64, i64 }, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "store i32 2, ptr %task_values.element.element.dynamic_array_index4.element.addr",
            "call void @__orison_thread_join(ptr %worker)\n"
            "  %tmp6 = load { ptr, i64, i64 }, ptr %worker.thread.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %worker)",
            "store i32 4, ptr %thread_values.element.element.dynamic_array_index9.element.addr",
            "call void @__orison_thread_join(ptr %abandoned_thread)\n"
            "  br label %abandoned_thread.dynamic_array_cleanup22.cleanup.entry",
            "call void @__orison_owned_cleanup.DynamicArray_DynamicArray_UInt32__."
            "tests.concurrency_three_level_dynamic_array_results"
            "(ptr %abandoned_thread.dynamic_array_cleanup22.drop.element.addr)",
            "call void @__orison_task_await(ptr %abandoned_task)\n"
            "  br label %abandoned_task.dynamic_array_cleanup23.cleanup.entry",
            "call void @__orison_owned_cleanup.DynamicArray_DynamicArray_UInt32__."
            "tests.concurrency_three_level_dynamic_array_results"
            "(ptr %abandoned_task.dynamic_array_cleanup23.drop.element.addr)",
            "call void @__orison_owned_cleanup.DynamicArray_DynamicArray_UInt32__."
            "tests.concurrency_three_level_dynamic_array_results"
            "(ptr %thread_values.dynamic_array_cleanup24.drop.element.addr)",
            "call void @__orison_owned_cleanup.DynamicArray_DynamicArray_UInt32__."
            "tests.concurrency_three_level_dynamic_array_results"
            "(ptr %task_values.dynamic_array_cleanup25.drop.element.addr)",
        }
    );
    auto const& three_level_ir = three_level_dynamic_array_results_ir.stdout_text;
    auto three_level_abandoned_thread_cleanup = three_level_ir.find(
        "abandoned_thread.dynamic_array_cleanup22.cleanup.entry:"
    );
    auto three_level_abandoned_task_cleanup = three_level_ir.find(
        "abandoned_task.dynamic_array_cleanup23.cleanup.entry:"
    );
    auto three_level_thread_values_cleanup = three_level_ir.find(
        "thread_values.dynamic_array_cleanup24.cleanup.entry:"
    );
    auto three_level_task_values_cleanup = three_level_ir.find(
        "task_values.dynamic_array_cleanup25.cleanup.entry:"
    );
    assert(three_level_abandoned_thread_cleanup != std::string::npos);
    assert(three_level_abandoned_task_cleanup != std::string::npos);
    assert(three_level_thread_values_cleanup != std::string::npos);
    assert(three_level_task_values_cleanup != std::string::npos);
    assert(three_level_abandoned_thread_cleanup < three_level_abandoned_task_cleanup);
    assert(three_level_abandoned_task_cleanup < three_level_thread_values_cleanup);
    assert(three_level_thread_values_cleanup < three_level_task_values_cleanup);
    auto three_level_dynamic_array_results_run = run_program(
        app,
        three_level_dynamic_array_results_path
    );
    assert(three_level_dynamic_array_results_run.exit_code == 0);
    assert(three_level_dynamic_array_results_run.stdout_text.empty());
    assert(three_level_dynamic_array_results_run.stderr_text.empty());

    auto early_return_three_level_results_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" /
        "concurrency_early_return_three_level_dynamic_array_results_run.or";
    auto early_return_three_level_results_ir = run_emit_llvm(
        app,
        early_return_three_level_results_path
    );
    assert_success_with_stdout_contains(
        early_return_three_level_results_ir,
        {
            "define void @__orison_owned_cleanup.DynamicArray_DynamicArray_UInt32__."
            "tests.concurrency_early_return_three_level_dynamic_array_results(ptr %value)",
            "call void @__orison_owned_cleanup.DynamicArray_UInt32_."
            "tests.concurrency_early_return_three_level_dynamic_array_results"
            "(ptr %DynamicArray_DynamicArray_UInt32__.drop.drop.element.addr)",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load { ptr, i64, i64 }, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "store i32 13, ptr %task_values.element.element.dynamic_array_index4.element.addr",
            "call void @__orison_thread_join(ptr %worker)\n"
            "  %tmp6 = load { ptr, i64, i64 }, ptr %worker.thread.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %worker)",
            "store i32 19, ptr %thread_values.element.element.dynamic_array_index9.element.addr",
            "call void @__orison_owned_cleanup.DynamicArray_DynamicArray_UInt32__."
            "tests.concurrency_early_return_three_level_dynamic_array_results"
            "(ptr %thread_values.dynamic_array_cleanup20.drop.element.addr)",
            "call void @__orison_owned_cleanup.DynamicArray_DynamicArray_UInt32__."
            "tests.concurrency_early_return_three_level_dynamic_array_results"
            "(ptr %task_values.dynamic_array_cleanup21.drop.element.addr)",
        }
    );
    auto const& early_return_three_level_ir = early_return_three_level_results_ir.stdout_text;
    auto early_return_three_level_task_thunk = early_return_three_level_ir.find(
        "define private void @__orison_task_thunk.main.12.0"
    );
    auto early_return_three_level_task_end = early_return_three_level_ir.find(
        "\n}\n",
        early_return_three_level_task_thunk
    );
    auto early_return_three_level_task_failure = early_return_three_level_ir.find(
        "guard.failure.6:",
        early_return_three_level_task_thunk
    );
    auto early_return_three_level_task_scratch_cleanup = early_return_three_level_ir.find(
        "call void @__orison_owned_cleanup.DynamicArray_DynamicArray_UInt32__."
        "tests.concurrency_early_return_three_level_dynamic_array_results"
        "(ptr %scratch.dynamic_array_cleanup11.drop.element.addr)",
        early_return_three_level_task_failure
    );
    auto early_return_three_level_task_scratch_deallocation = early_return_three_level_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%scratch.dynamic_array_cleanup11.cleanup.data, i64 24, "
        "i64 %scratch.dynamic_array_cleanup11.cleanup.capacity)",
        early_return_three_level_task_scratch_cleanup
    );
    auto early_return_three_level_task_result_store = early_return_three_level_ir.find(
        "store { ptr, i64, i64 } %tmp10, ptr %result_storage",
        early_return_three_level_task_scratch_deallocation
    );
    assert(early_return_three_level_task_thunk != std::string::npos);
    assert(early_return_three_level_task_end != std::string::npos);
    assert(early_return_three_level_task_failure != std::string::npos);
    assert(early_return_three_level_task_scratch_cleanup != std::string::npos);
    assert(early_return_three_level_task_scratch_deallocation != std::string::npos);
    assert(early_return_three_level_task_result_store != std::string::npos);
    assert(early_return_three_level_task_failure < early_return_three_level_task_scratch_cleanup);
    assert(
        early_return_three_level_task_scratch_cleanup <
        early_return_three_level_task_scratch_deallocation
    );
    assert(
        early_return_three_level_task_scratch_deallocation <
        early_return_three_level_task_result_store
    );
    assert(early_return_three_level_task_result_store < early_return_three_level_task_end);

    auto early_return_three_level_thread_thunk = early_return_three_level_ir.find(
        "define private void @__orison_thread_thunk.main.35.1"
    );
    auto early_return_three_level_thread_end = early_return_three_level_ir.find(
        "\n}\n",
        early_return_three_level_thread_thunk
    );
    auto early_return_three_level_thread_failure = early_return_three_level_ir.find(
        "guard.failure.6:",
        early_return_three_level_thread_thunk
    );
    auto early_return_three_level_thread_scratch_cleanup = early_return_three_level_ir.find(
        "call void @__orison_owned_cleanup.DynamicArray_DynamicArray_UInt32__."
        "tests.concurrency_early_return_three_level_dynamic_array_results"
        "(ptr %scratch.dynamic_array_cleanup11.drop.element.addr)",
        early_return_three_level_thread_failure
    );
    auto early_return_three_level_thread_scratch_deallocation = early_return_three_level_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%scratch.dynamic_array_cleanup11.cleanup.data, i64 24, "
        "i64 %scratch.dynamic_array_cleanup11.cleanup.capacity)",
        early_return_three_level_thread_scratch_cleanup
    );
    auto early_return_three_level_thread_result_store = early_return_three_level_ir.find(
        "store { ptr, i64, i64 } %tmp10, ptr %result_storage",
        early_return_three_level_thread_scratch_deallocation
    );
    assert(early_return_three_level_thread_thunk != std::string::npos);
    assert(early_return_three_level_thread_end != std::string::npos);
    assert(early_return_three_level_thread_failure != std::string::npos);
    assert(early_return_three_level_thread_scratch_cleanup != std::string::npos);
    assert(early_return_three_level_thread_scratch_deallocation != std::string::npos);
    assert(early_return_three_level_thread_result_store != std::string::npos);
    assert(early_return_three_level_thread_failure < early_return_three_level_thread_scratch_cleanup);
    assert(
        early_return_three_level_thread_scratch_cleanup <
        early_return_three_level_thread_scratch_deallocation
    );
    assert(
        early_return_three_level_thread_scratch_deallocation <
        early_return_three_level_thread_result_store
    );
    assert(early_return_three_level_thread_result_store < early_return_three_level_thread_end);
    assert(early_return_three_level_ir.find("%returned.dynamic_array_cleanup") == std::string::npos);
    auto early_return_three_level_results_run = run_program(
        app,
        early_return_three_level_results_path
    );
    assert(early_return_three_level_results_run.exit_code == 0);
    assert(early_return_three_level_results_run.stdout_text.empty());
    assert(early_return_three_level_results_run.stderr_text.empty());

    auto early_return_nested_dynamic_array_results_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "concurrency_early_return_nested_dynamic_array_results_run.or";
    auto early_return_nested_dynamic_array_results_ir = run_emit_llvm(
        app,
        early_return_nested_dynamic_array_results_path
    );
    assert_success_with_stdout_contains(
        early_return_nested_dynamic_array_results_ir,
        {
            "define void @__orison_owned_cleanup.DynamicArray_UInt32_."
            "tests.concurrency_early_return_nested_dynamic_array_results(ptr %value)",
            "call void @__orison_task_await(ptr %pending)\n"
            "  %tmp1 = load { ptr, i64, i64 }, ptr %pending.task.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)",
            "call void @__orison_thread_join(ptr %worker)\n"
            "  %tmp5 = load { ptr, i64, i64 }, ptr %worker.thread.result\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %worker)",
            "call void @__orison_owned_cleanup.DynamicArray_UInt32_."
            "tests.concurrency_early_return_nested_dynamic_array_results"
            "(ptr %thread_values.dynamic_array_cleanup16.drop.element.addr)",
            "call void @__orison_owned_cleanup.DynamicArray_UInt32_."
            "tests.concurrency_early_return_nested_dynamic_array_results"
            "(ptr %task_values.dynamic_array_cleanup17.drop.element.addr)",
        }
    );
    auto const& early_return_nested_ir = early_return_nested_dynamic_array_results_ir.stdout_text;
    auto early_return_task_thunk = early_return_nested_ir.find(
        "define private void @__orison_task_thunk.main.12.0"
    );
    auto early_return_task_thunk_end = early_return_nested_ir.find("\n}\n", early_return_task_thunk);
    auto early_return_task_guard_failure = early_return_nested_ir.find(
        "guard.failure.4:",
        early_return_task_thunk
    );
    auto early_return_task_scratch_element_cleanup = early_return_nested_ir.find(
        "call void @__orison_owned_cleanup.DynamicArray_UInt32_."
        "tests.concurrency_early_return_nested_dynamic_array_results"
        "(ptr %scratch.dynamic_array_cleanup7.drop.element.addr)",
        early_return_task_guard_failure
    );
    auto early_return_task_scratch_outer_cleanup = early_return_nested_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%scratch.dynamic_array_cleanup7.cleanup.data, i64 24, "
        "i64 %scratch.dynamic_array_cleanup7.cleanup.capacity)",
        early_return_task_scratch_element_cleanup
    );
    auto early_return_task_result_store = early_return_nested_ir.find(
        "store { ptr, i64, i64 } %tmp6, ptr %result_storage",
        early_return_task_scratch_outer_cleanup
    );
    assert(early_return_task_thunk != std::string::npos);
    assert(early_return_task_thunk_end != std::string::npos);
    assert(early_return_task_guard_failure != std::string::npos);
    assert(early_return_task_scratch_element_cleanup != std::string::npos);
    assert(early_return_task_scratch_outer_cleanup != std::string::npos);
    assert(early_return_task_result_store != std::string::npos);
    assert(early_return_task_guard_failure < early_return_task_scratch_element_cleanup);
    assert(early_return_task_scratch_element_cleanup < early_return_task_scratch_outer_cleanup);
    assert(early_return_task_scratch_outer_cleanup < early_return_task_result_store);
    assert(early_return_task_result_store < early_return_task_thunk_end);

    auto early_return_thread_thunk = early_return_nested_ir.find(
        "define private void @__orison_thread_thunk.main.31.1"
    );
    auto early_return_thread_thunk_end = early_return_nested_ir.find("\n}\n", early_return_thread_thunk);
    auto early_return_thread_guard_failure = early_return_nested_ir.find(
        "guard.failure.4:",
        early_return_thread_thunk
    );
    auto early_return_thread_scratch_element_cleanup = early_return_nested_ir.find(
        "call void @__orison_owned_cleanup.DynamicArray_UInt32_."
        "tests.concurrency_early_return_nested_dynamic_array_results"
        "(ptr %scratch.dynamic_array_cleanup7.drop.element.addr)",
        early_return_thread_guard_failure
    );
    auto early_return_thread_scratch_outer_cleanup = early_return_nested_ir.find(
        "call void @__orison_dynamic_array_deallocate(ptr "
        "%scratch.dynamic_array_cleanup7.cleanup.data, i64 24, "
        "i64 %scratch.dynamic_array_cleanup7.cleanup.capacity)",
        early_return_thread_scratch_element_cleanup
    );
    auto early_return_thread_result_store = early_return_nested_ir.find(
        "store { ptr, i64, i64 } %tmp6, ptr %result_storage",
        early_return_thread_scratch_outer_cleanup
    );
    assert(early_return_thread_thunk != std::string::npos);
    assert(early_return_thread_thunk_end != std::string::npos);
    assert(early_return_thread_guard_failure != std::string::npos);
    assert(early_return_thread_scratch_element_cleanup != std::string::npos);
    assert(early_return_thread_scratch_outer_cleanup != std::string::npos);
    assert(early_return_thread_result_store != std::string::npos);
    assert(early_return_thread_guard_failure < early_return_thread_scratch_element_cleanup);
    assert(early_return_thread_scratch_element_cleanup < early_return_thread_scratch_outer_cleanup);
    assert(early_return_thread_scratch_outer_cleanup < early_return_thread_result_store);
    assert(early_return_thread_result_store < early_return_thread_thunk_end);
    assert(early_return_nested_ir.find("%returned.dynamic_array_cleanup") == std::string::npos);
    auto early_return_nested_dynamic_array_results_run = run_program(
        app,
        early_return_nested_dynamic_array_results_path
    );
    assert(early_return_nested_dynamic_array_results_run.exit_code == 0);
    assert(early_return_nested_dynamic_array_results_run.stdout_text.empty());
    assert(early_return_nested_dynamic_array_results_run.stderr_text.empty());

    auto tail_call_abandoned_cleanup_ir = run_emit_llvm(app, tail_call_abandoned_cleanup_path);
    assert_success_with_stdout_contains(
        tail_call_abandoned_cleanup_ir,
        {
            "call void @__orison_concurrency_handle_destroy(ptr %worker)\n"
            "  %tmp2 = musttail call i32 @target(i32 %value)\n"
            "  ret i32 %tmp2",
            "call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  %tmp2 = musttail call i32 @target(i32 %value)\n"
            "  ret i32 %tmp2",
        }
    );
    auto tail_call_abandoned_cleanup = run_program(app, tail_call_abandoned_cleanup_path);
    assert(tail_call_abandoned_cleanup.exit_code == 0);
    assert(tail_call_abandoned_cleanup.stdout_text.empty());
    assert(tail_call_abandoned_cleanup.stderr_text.empty());

    auto tail_call_combined_cleanup_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "tail_call_combined_cleanup_run.or";
    auto tail_call_combined_cleanup_ir = run_emit_llvm(app, tail_call_combined_cleanup_path);
    assert_success_with_stdout_contains(
        tail_call_combined_cleanup_ir,
        {
            "%tmp4 = add i32 %value, 3\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %worker)\n"
            "  call void @__orison_concurrency_handle_destroy(ptr %pending)\n"
            "  call void @cleanup(i32 %value)\n"
            "  %tmp5 = musttail call i32 @target(i32 %tmp4)\n"
            "  ret i32 %tmp5",
        }
    );
    auto tail_call_combined_cleanup = run_program(app, tail_call_combined_cleanup_path);
    assert(tail_call_combined_cleanup.exit_code == 0);
    assert(tail_call_combined_cleanup.stdout_text.empty());
    assert(tail_call_combined_cleanup.stderr_text.empty());

    auto immutable_record_field_push_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "dynamic_array_record_field_push_immutable_rejected.or";
    auto immutable_record_field_push = run_emit_llvm(app, immutable_record_field_push_path);
    assert(immutable_record_field_push.exit_code == 1);
    assert(immutable_record_field_push.stderr_text.find(
        "lowering assignment target is not a mutable local"
    ) != std::string::npos);
    assert(immutable_record_field_push.stdout_text.find("dynamic_array_append") == std::string::npos);

    auto consumed_record_field_push_path = std::filesystem::path(ORISON_SOURCE_DIR) /
        "tests" / "fixtures" / "dynamic_array_record_field_push_consumed_rejected.or";
    auto consumed_record_field_push = run_emit_llvm(app, consumed_record_field_push_path);
    assert(consumed_record_field_push.exit_code == 1);
    assert(consumed_record_field_push.stderr_text.find(
        "use after move: holder.values"
    ) != std::string::npos);
    assert(consumed_record_field_push.stdout_text.find("dynamic_array_append") == std::string::npos);

    std::filesystem::remove_all(smoke_temp_root);
    return 0;
}
