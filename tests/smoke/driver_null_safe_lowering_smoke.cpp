#include "orison/driver/compiler_app.hpp"

#include <array>
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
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
    if (result.exit_code != 0 || !result.stderr_text.empty()) {
        std::cerr << result.stderr_text << result.stdout_text;
    }
    assert(result.exit_code == 0);
    assert(result.stderr_text.empty());
    for (auto expected_fragment : expected_fragments) {
        if (result.stdout_text.find(expected_fragment) == std::string::npos) {
            std::cerr << "missing expected fragment: " << expected_fragment << "\n";
            std::cerr << result.stdout_text;
        }
        assert(result.stdout_text.find(expected_fragment) != std::string::npos);
    }
}

void assert_run_success(orison::driver::CompileResult const& result) {
    if (result.exit_code != 0 || !result.stderr_text.empty()) {
        std::cerr << result.stderr_text << result.stdout_text;
    }
    assert(result.exit_code == 0);
    assert(result.stderr_text.empty());
}

void assert_failure_with_stderr_contains(
    orison::driver::CompileResult const& result,
    std::string_view expected_fragment
) {
    if (result.exit_code == 0 || result.stderr_text.find(expected_fragment) == std::string::npos ||
        !result.stdout_text.empty()) {
        std::cerr << result.stderr_text << result.stdout_text;
    }
    assert(result.exit_code != 0);
    assert(result.stdout_text.empty());
    assert(result.stderr_text.find(expected_fragment) != std::string::npos);
}

void assert_negative_uint32_cast_failure(orison::driver::CompileResult const& result) {
    assert_failure_with_stderr_contains(result, "unsupported cast: negative value to UInt32");
}

void assert_negative_int32_null_safe_member_call_emits(orison::driver::CompileResult const& result) {
    assert_success_with_stdout_contains(
        result,
        {
            "%record.SignedProfile = type { i32 }",
            "define i32 @__orison_method.demo.negative_member_call.SignedProfile.shifted(ptr %this, i32 %delta)",
            "sub i32 0, 27",
            "call i32 @__orison_method.demo.negative_member_call.SignedProfile.shifted(ptr",
            "i32 %tmp",
            "insertvalue { i1, i32 } undef, i1 true, 0",
            "phi { i1, i32 }",
            "ret i32 0",
        }
    );
}

void assert_negative_int32_ternary_null_safe_member_call_emits(orison::driver::CompileResult const& result) {
    assert_success_with_stdout_contains(
        result,
        {
            "%record.SignedProfile = type { i32 }",
            "define i32 @__orison_method.demo.negative_ternary_member_call.SignedProfile.shifted(ptr %this, i32 %delta)",
            "ternary.then.",
            "sub i32 0, 27",
            "ternary.else.",
            "ternary.merge.",
            "phi i32",
            "call i32 @__orison_method.demo.negative_ternary_member_call.SignedProfile.shifted(ptr",
            "i32 %tmp",
            "insertvalue { i1, i32 } undef, i1 true, 0",
            "phi { i1, i32 }",
            "ret i32 0",
        }
    );
}

}  // namespace

auto main(int argc, char** argv) -> int {
    assert(argc == 2);
    auto scalar_member_call_fixture = std::filesystem::path(argv[1]);
    auto original_temp_root = std::filesystem::temp_directory_path();
    auto smoke_temp_root = original_temp_root /
        ("orison_driver_null_safe_lowering_smoke_" + std::to_string(static_cast<long long>(::getpid())));
    std::filesystem::remove_all(smoke_temp_root);
    std::filesystem::create_directories(smoke_temp_root);
    auto smoke_temp_root_text = smoke_temp_root.string();
    assert(::setenv("TMPDIR", smoke_temp_root_text.c_str(), 1) == 0);

    auto app = orison::driver::CompilerApp {};

    auto scalar_member_call_ir = run_emit_llvm(app, scalar_member_call_fixture);
    assert_success_with_stdout_contains(
        scalar_member_call_ir,
        {
            "define i32 @score({ i1, %record.Profile } %profile)",
            "br i1 %tmp0, label %nullsafe.call.some.1, label %nullsafe.call.empty.1",
            "call i32 @__orison_method.fixtures.null_safe_scalar_member_call_run.Profile.scaled(ptr",
            "phi { i1, i32 } [%tmp1, %nullsafe.call.empty.1], [%tmp6, %nullsafe.call.some.1]",
            "switch i1 %tmp8",
            "call i32 @score({ i1, %record.Profile } %tmp2)",
            "call i32 @score({ i1, %record.Profile } %tmp3)",
        }
    );
    assert_run_success(run_program(app, scalar_member_call_fixture));

    auto reject_declared_choice_unknown_member_path =
        std::filesystem::temp_directory_path() / "reject_declared_choice_unknown_member.or";
    write_fixture(
        reject_declared_choice_unknown_member_path,
        "demo.choice_receiver",
        {
            "choice Result<T>",
            "    Ok(value: T)",
            "    Error(code: UInt32)",
            "function demo() -> UInt32",
            "    let result: Result<UInt32> = Ok(7 as UInt32)",
            "    return result.value",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_declared_choice_unknown_member_path),
        "type 'Result<UInt32>' has no member 'value'"
    );

    auto reject_declared_choice_unknown_method_path =
        std::filesystem::temp_directory_path() / "reject_declared_choice_unknown_method.or";
    write_fixture(
        reject_declared_choice_unknown_method_path,
        "demo.choice_receiver",
        {
            "choice Result<T>",
            "    Ok(value: T)",
            "    Error(code: UInt32)",
            "record Box<T>",
            "    value: T",
            "extend Box<UInt32>",
            "    function scale(this: shared This, delta: UInt32) -> UInt32",
            "        return this.value + delta",
            "function demo() -> UInt32",
            "    let result: Result<UInt32> = Ok(7 as UInt32)",
            "    return result.scale(1 as UInt32)",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_declared_choice_unknown_method_path),
        "type 'Result<UInt32>' has no method 'scale'"
    );

    auto emit_null_safe_field_path = std::filesystem::temp_directory_path() / "emit_null_safe_field.or";
    write_fixture(
        emit_null_safe_field_path,
        "demo.emit",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "record Profile",
            "    rating: UInt32",
            "record User",
            "    profile: Maybe<Profile>",
            "function main() -> UInt32",
            "    let user: Maybe<User> = Empty",
            "    let rating: Maybe<UInt32> = user?.profile?.rating",
            "    return 0 as UInt32",
        }
    );
    auto emit_null_safe_field = run_emit_llvm(app, emit_null_safe_field_path);
    assert_success_with_stdout_contains(
        emit_null_safe_field,
        {
            "%record.Profile = type { i32 }",
            "%record.User = type { { i1, %record.Profile } }",
            "define i32 @main()",
            "nullsafe.empty.",
            "nullsafe.some.",
            "nullsafe.merge.",
            "phi { i1, i32 }",
            "ret i32 0",
        }
    );

    auto reject_null_safe_unknown_field_path =
        std::filesystem::temp_directory_path() / "reject_null_safe_unknown_field.or";
    write_fixture(
        reject_null_safe_unknown_field_path,
        "demo.emit",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "record Profile",
            "    rating: UInt32",
            "record User",
            "    profile: Maybe<Profile>",
            "function demo() -> Maybe<UInt32>",
            "    let user: Maybe<User> = Empty",
            "    return user?.profile?.missing",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_null_safe_unknown_field_path),
        "type 'Profile' has no member 'missing'"
    );

    auto reject_null_safe_scalar_continuation_path =
        std::filesystem::temp_directory_path() / "reject_null_safe_scalar_continuation.or";
    write_fixture(
        reject_null_safe_scalar_continuation_path,
        "demo.emit",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "record Profile",
            "    rating: UInt32",
            "record User",
            "    profile: Maybe<Profile>",
            "function demo() -> Maybe<UInt32>",
            "    let user: Maybe<User> = Empty",
            "    return user?.profile?.rating?.missing",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_null_safe_scalar_continuation_path),
        "type 'UInt32' has no member 'missing'"
    );

    auto reject_null_safe_concrete_generic_scalar_continuation_path =
        std::filesystem::temp_directory_path() /
        "reject_null_safe_concrete_generic_scalar_continuation.or";
    write_fixture(
        reject_null_safe_concrete_generic_scalar_continuation_path,
        "demo.emit",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "record Box<T>",
            "    value: T",
            "function demo() -> Maybe<UInt32>",
            "    let box: Maybe<Box<UInt32>> = Empty",
            "    return box?.value?.missing",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_null_safe_concrete_generic_scalar_continuation_path),
        "type 'UInt32' has no member 'missing'"
    );

    auto reject_null_safe_concrete_generic_unknown_method_path =
        std::filesystem::temp_directory_path() / "reject_null_safe_concrete_generic_unknown_method.or";
    write_fixture(
        reject_null_safe_concrete_generic_unknown_method_path,
        "demo.emit",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "record Box<T>",
            "    value: T",
            "function demo() -> Maybe<UInt32>",
            "    let box: Maybe<Box<UInt32>> = Empty",
            "    return box?.missing()",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_null_safe_concrete_generic_unknown_method_path),
        "type 'Box<UInt32>' has no method 'missing'"
    );

    auto reject_null_safe_concrete_generic_scalar_unknown_method_path =
        std::filesystem::temp_directory_path() / "reject_null_safe_concrete_generic_scalar_unknown_method.or";
    write_fixture(
        reject_null_safe_concrete_generic_scalar_unknown_method_path,
        "demo.emit",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "record Box<T>",
            "    value: T",
            "function demo() -> Maybe<UInt32>",
            "    let box: Maybe<Box<UInt32>> = Empty",
            "    return box?.value?.missing()",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_null_safe_concrete_generic_scalar_unknown_method_path),
        "type 'UInt32' has no method 'missing'"
    );

    auto reject_null_safe_concrete_generic_method_argument_path =
        std::filesystem::temp_directory_path() / "reject_null_safe_concrete_generic_method_argument.or";
    write_fixture(
        reject_null_safe_concrete_generic_method_argument_path,
        "demo.emit",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "record Box<T>",
            "    value: T",
            "extend Box<UInt32>",
            "    function scale(this: shared This, delta: UInt32) -> UInt32",
            "        return this.value + delta",
            "function demo() -> Maybe<UInt32>",
            "    let box: Maybe<Box<UInt32>> = Empty",
            "    return box?.scale(true)",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_null_safe_concrete_generic_method_argument_path),
        "method argument 'delta' type 'Bool' does not match declared type 'UInt32'"
    );

    auto reject_null_safe_concrete_generic_method_missing_argument_path =
        std::filesystem::temp_directory_path() /
        "reject_null_safe_concrete_generic_method_missing_argument.or";
    write_fixture(
        reject_null_safe_concrete_generic_method_missing_argument_path,
        "demo.emit",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "record Box<T>",
            "    value: T",
            "extend Box<UInt32>",
            "    function scale(this: shared This, delta: UInt32) -> UInt32",
            "        return this.value + delta",
            "function demo() -> Maybe<UInt32>",
            "    let box: Maybe<Box<UInt32>> = Empty",
            "    return box?.scale()",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_null_safe_concrete_generic_method_missing_argument_path),
        "method 'scale' expects 1 argument but received 0"
    );

    auto reject_null_safe_concrete_generic_method_extra_argument_path =
        std::filesystem::temp_directory_path() / "reject_null_safe_concrete_generic_method_extra_argument.or";
    write_fixture(
        reject_null_safe_concrete_generic_method_extra_argument_path,
        "demo.emit",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "record Box<T>",
            "    value: T",
            "extend Box<UInt32>",
            "    function scale(this: shared This, delta: UInt32) -> UInt32",
            "        return this.value + delta",
            "function demo() -> Maybe<UInt32>",
            "    let box: Maybe<Box<UInt32>> = Empty",
            "    return box?.scale(1 as UInt32, 2 as UInt32)",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_null_safe_concrete_generic_method_extra_argument_path),
        "method 'scale' expects 1 argument but received 2"
    );

    auto emit_null_safe_concrete_generic_member_call_path =
        std::filesystem::temp_directory_path() / "emit_null_safe_concrete_generic_member_call.or";
    write_fixture(
        emit_null_safe_concrete_generic_member_call_path,
        "demo.generic_member_call",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "record Box<T>",
            "    value: T",
            "extend Box<UInt32>",
            "    function scale(this: shared This, delta: UInt32) -> UInt32",
            "        return this.value + delta",
            "function main() -> UInt32",
            "    let box: Maybe<Box<UInt32>> = Empty",
            "    let scaled: Maybe<UInt32> = box?.scale(5 as UInt32)",
            "    box?.scale(6 as UInt32)",
            "    return 0 as UInt32",
        }
    );
    auto emit_null_safe_concrete_generic_member_call =
        run_emit_llvm(app, emit_null_safe_concrete_generic_member_call_path);
    assert_success_with_stdout_contains(
        emit_null_safe_concrete_generic_member_call,
        {
            "%record.Box_UInt32_ = type { i32 }",
            "define i32 @__orison_method.demo.generic_member_call.Box_UInt32_.scale(ptr %this, i32 %delta)",
            "define i32 @main()",
            "insertvalue { i1, %record.Box_UInt32_ } undef, i1 false, 0",
            "nullsafe.call.empty.",
            "nullsafe.call.some.",
            "nullsafe.call.merge.",
            "call i32 @__orison_method.demo.generic_member_call.Box_UInt32_.scale(ptr",
            "call i32 @__orison_method.demo.generic_member_call.Box_UInt32_.scale(ptr %tmp",
            "i32 6)",
            "insertvalue { i1, i32 } undef, i1 true, 0",
            "phi { i1, i32 }",
            "ret i32 0",
        }
    );

    auto emit_null_safe_unit_member_call_path =
        std::filesystem::temp_directory_path() / "emit_null_safe_unit_member_call.or";
    write_fixture(
        emit_null_safe_unit_member_call_path,
        "demo.unit_member_call",
        {
            "record Device",
            "    value: UInt32",
            "extend Device",
            "    function reset(this: shared This) -> Unit",
            "        return",
            "function preserve_reset(device: Maybe<Device>) -> Maybe<Unit>",
            "    switch device?.reset()",
            "        Some(payload) => Some(payload)",
            "        Empty => Empty",
            "function classify(value: Maybe<Unit>) -> UInt32",
            "    switch value",
            "        Some(payload) => 1 as UInt32",
            "        Empty => 0 as UInt32",
            "function mutate_reset(device: Maybe<Device>) -> Maybe<Unit>",
            "    var result: Maybe<Unit> = Empty",
            "    result = device?.reset()",
            "    result",
            "function inferred_mutate_reset(device: Maybe<Device>) -> Maybe<Unit>",
            "    var result = device?.reset()",
            "    result = Empty",
            "    result = device?.reset()",
            "    result",
            "function constructor_mutation() -> Maybe<Unit>",
            "    var result: Maybe<Unit> = Empty",
            "    result = Some(unit)",
            "    result",
            "function main() -> UInt32",
            "    let absent: Maybe<Device> = Empty",
            "    let present: Maybe<Device> = Some(Device(7 as UInt32))",
            "    let total: UInt32 = classify(preserve_reset(present)) + classify(inferred_mutate_reset(present)) + classify(mutate_reset(absent)) + classify(constructor_mutation())",
            "    return total - 3 as UInt32",
        }
    );
    auto emit_null_safe_unit_member_call = run_emit_llvm(app, emit_null_safe_unit_member_call_path);
    assert_success_with_stdout_contains(
        emit_null_safe_unit_member_call,
        {
            "%record.Device = type { i32 }",
            "define void @__orison_method.demo.unit_member_call.Device.reset(ptr %this)",
            "define i1 @preserve_reset({ i1, %record.Device } %device)",
            "nullsafe.call.empty.",
            "nullsafe.call.some.",
            "call void @__orison_method.demo.unit_member_call.Device.reset(ptr",
            "phi i1 [false, %nullsafe.call.empty.",
            "[true, %nullsafe.call.some.",
            "switch i1 %tmp",
            "ret i1 %tmp",
            "define i32 @classify(i1 %value)",
            "switch i1 %value",
            "define i1 @mutate_reset({ i1, %record.Device } %device)",
            "%result.addr = alloca i1",
            "store i1 false, ptr %result.addr",
            "store i1 %tmp",
            "load i1, ptr %result.addr",
            "define i1 @inferred_mutate_reset({ i1, %record.Device } %device)",
            "define i1 @constructor_mutation()",
            "store i1 true, ptr %result.addr",
            "define i32 @main()",
            "call i1 @preserve_reset({ i1, %record.Device }",
            "call i1 @mutate_reset({ i1, %record.Device }",
            "call i1 @inferred_mutate_reset({ i1, %record.Device }",
            "call i1 @constructor_mutation()",
            "call i32 @classify(i1 %tmp",
            "ret i32 %tmp",
        }
    );
    assert_run_success(run_program(app, emit_null_safe_unit_member_call_path));

    auto emit_maybe_unit_aggregate_path =
        std::filesystem::temp_directory_path() / "emit_maybe_unit_aggregate.or";
    write_fixture(
        emit_maybe_unit_aggregate_path,
        "demo.unit_aggregate",
        {
            "record UnitState",
            "    current: Maybe<Unit>",
            "    history: Array<Maybe<Unit>, 2>",
            "function main() -> UInt32",
            "    var state: UnitState = UnitState(Empty, [Empty, Some(unit)])",
            "    state.current = Some(unit)",
            "    state.history[0 as UInt64] = state.current",
            "    state.current = Empty",
            "    switch state.history[0 as UInt64]",
            "        Some(payload) =>",
            "            switch state.current",
            "                Some(unexpected) => 1 as UInt32",
            "                Empty =>",
            "                    switch state.history[1 as UInt64]",
            "                        Some(second) => 0 as UInt32",
            "                        Empty => 2 as UInt32",
            "        Empty => 3 as UInt32",
        }
    );
    auto emit_maybe_unit_aggregate = run_emit_llvm(app, emit_maybe_unit_aggregate_path);
    assert_success_with_stdout_contains(
        emit_maybe_unit_aggregate,
        {
            "%record.UnitState = type { i1, [2 x i1] }",
            "insertvalue [2 x i1] undef, i1 false, 0",
            "insertvalue [2 x i1] %tmp",
            "i1 true, 1",
            "insertvalue %record.UnitState undef, i1 false, 0",
            "alloca %record.UnitState",
            "getelementptr %record.UnitState",
            "getelementptr [2 x i1]",
            "store i1 true, ptr",
            "store i1 false, ptr",
            "load i1, ptr",
            "switch i1",
            "ret i32 %tmp",
        }
    );
    assert_run_success(run_program(app, emit_maybe_unit_aggregate_path));

    auto emit_maybe_unit_generic_aggregate_path =
        std::filesystem::temp_directory_path() / "emit_maybe_unit_generic_aggregate.or";
    write_fixture(
        emit_maybe_unit_generic_aggregate_path,
        "demo.unit_generic_aggregate",
        {
            "record Box<T>",
            "    value: T",
            "choice Envelope<T>",
            "    Present(value: T)",
            "    Missing",
            "function classify(value: Maybe<Unit>) -> UInt32",
            "    switch value",
            "        Some(payload) => 1 as UInt32",
            "        Empty => 0 as UInt32",
            "function read_box(box: Box<Maybe<Unit>>) -> UInt32",
            "    classify(box.value)",
            "function read_envelope(envelope: Envelope<Maybe<Unit>>) -> UInt32",
            "    switch envelope",
            "        Present(value) => classify(value)",
            "        Missing => 2 as UInt32",
            "function main() -> UInt32",
            "    let box: Box<Maybe<Unit>> = Box(Some(unit))",
            "    let present: Envelope<Maybe<Unit>> = Present(Empty)",
            "    let missing: Envelope<Maybe<Unit>> = Missing",
            "    return read_box(box) + read_envelope(present) + read_envelope(missing) - 3 as UInt32",
        }
    );
    auto emit_maybe_unit_generic_aggregate = run_emit_llvm(app, emit_maybe_unit_generic_aggregate_path);
    assert_success_with_stdout_contains(
        emit_maybe_unit_generic_aggregate,
        {
            "%record.Box_Maybe_Unit__ = type { i1 }",
            "define i32 @read_box(%record.Box_Maybe_Unit__ %box)",
            "define i32 @read_envelope({ i32, i1 } %envelope)",
            "insertvalue %record.Box_Maybe_Unit__ undef, i1 true, 0",
            "insertvalue { i32, i1 } undef, i32 0, 0",
            "insertvalue { i32, i1 } %tmp",
            "i1 false, 1",
            "switch i32",
            "call i32 @classify(i1 %tmp",
            "ret i32 %tmp",
        }
    );
    assert_run_success(run_program(app, emit_maybe_unit_generic_aggregate_path));

    auto reject_bool_maybe_unit_generic_field_assignment_path =
        std::filesystem::temp_directory_path() / "reject_bool_maybe_unit_generic_field_assignment.or";
    write_fixture(
        reject_bool_maybe_unit_generic_field_assignment_path,
        "demo.unit_generic_field_assignment_type",
        {
            "record Box<T>",
            "    value: T",
            "function main() -> UInt32",
            "    var box: Box<Maybe<Unit>> = Box(Empty)",
            "    box.value = true",
            "    return 0 as UInt32",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_bool_maybe_unit_generic_field_assignment_path),
        "assignment value type 'Bool' does not match declared type 'Maybe<Unit>'"
    );

    auto emit_maybe_unit_control_flow_path =
        std::filesystem::temp_directory_path() / "emit_maybe_unit_control_flow.or";
    write_fixture(
        emit_maybe_unit_control_flow_path,
        "demo.unit_control_flow",
        {
            "function classify(value: Maybe<Unit>) -> UInt32",
            "    switch value",
            "        Some(payload) => 1 as UInt32",
            "        Empty => 0 as UInt32",
            "function verify(present: Maybe<Unit>, absent: Maybe<Unit>) -> UInt32",
            "    switch present",
            "        Some(payload) => classify(absent)",
            "        Empty => 1 as UInt32",
            "function choose_ternary(flag: Bool) -> Maybe<Unit>",
            "    flag ? Some(unit) : Empty",
            "function choose_if(flag: Bool) -> Maybe<Unit>",
            "    if flag",
            "        Some(unit)",
            "    else",
            "        Empty",
            "function choose_switch(flag: Bool) -> Maybe<Unit>",
            "    switch flag",
            "        true => Some(unit)",
            "        false => Empty",
            "function assign_if(flag: Bool) -> Maybe<Unit>",
            "    var result: Maybe<Unit> = Empty",
            "    if flag",
            "        result = Some(unit)",
            "    else",
            "        result = Empty",
            "    result",
            "function assign_switch(flag: Bool) -> Maybe<Unit>",
            "    var result: Maybe<Unit> = Empty",
            "    switch flag",
            "        true =>",
            "            result = Some(unit)",
            "        false =>",
            "            result = Empty",
            "    result",
            "function main() -> UInt32",
            "    return verify(choose_ternary(true), choose_ternary(false)) + verify(choose_if(true), choose_if(false)) + verify(choose_switch(true), choose_switch(false)) + verify(assign_if(true), assign_if(false)) + verify(assign_switch(true), assign_switch(false))",
        }
    );
    auto emit_maybe_unit_control_flow = run_emit_llvm(app, emit_maybe_unit_control_flow_path);
    assert_success_with_stdout_contains(
        emit_maybe_unit_control_flow,
        {
            "define i1 @choose_ternary(i1 %flag)",
            "ternary.then.",
            "ternary.else.",
            "phi i1",
            "define i1 @choose_if(i1 %flag)",
            "if.then.",
            "if.else.",
            "define i1 @choose_switch(i1 %flag)",
            "switch i1 %flag",
            "define i1 @assign_if(i1 %flag)",
            "store i1 true, ptr %result.addr",
            "store i1 false, ptr %result.addr",
            "define i1 @assign_switch(i1 %flag)",
            "load i1, ptr %result.addr",
            "call i32 @verify(i1 %tmp",
            "ret i32 %tmp",
        }
    );
    assert_run_success(run_program(app, emit_maybe_unit_control_flow_path));

    auto reject_bool_maybe_unit_ternary_path =
        std::filesystem::temp_directory_path() / "reject_bool_maybe_unit_ternary.or";
    write_fixture(
        reject_bool_maybe_unit_ternary_path,
        "demo.unit_ternary_type",
        {
            "function choose(flag: Bool) -> Maybe<Unit>",
            "    flag ? Some(unit) : false",
            "function main() -> UInt32",
            "    return 0 as UInt32",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_bool_maybe_unit_ternary_path),
        "final expression type 'Bool' does not match declared type 'Maybe<Unit>'"
    );

    auto reject_bool_maybe_unit_final_if_path =
        std::filesystem::temp_directory_path() / "reject_bool_maybe_unit_final_if.or";
    write_fixture(
        reject_bool_maybe_unit_final_if_path,
        "demo.unit_final_if_type",
        {
            "function choose(flag: Bool) -> Maybe<Unit>",
            "    if flag",
            "        Some(unit)",
            "    else",
            "        false",
            "function main() -> UInt32",
            "    return 0 as UInt32",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_bool_maybe_unit_final_if_path),
        "final expression type 'Bool' does not match declared type 'Maybe<Unit>'"
    );

    auto reject_bool_maybe_unit_final_switch_path =
        std::filesystem::temp_directory_path() / "reject_bool_maybe_unit_final_switch.or";
    write_fixture(
        reject_bool_maybe_unit_final_switch_path,
        "demo.unit_final_switch_type",
        {
            "function choose(flag: Bool) -> Maybe<Unit>",
            "    switch flag",
            "        true => Some(unit)",
            "        false => false",
            "function main() -> UInt32",
            "    return 0 as UInt32",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_bool_maybe_unit_final_switch_path),
        "final expression type 'Bool' does not match declared type 'Maybe<Unit>'"
    );

    auto reject_bool_maybe_unit_field_assignment_path =
        std::filesystem::temp_directory_path() / "reject_bool_maybe_unit_field_assignment.or";
    write_fixture(
        reject_bool_maybe_unit_field_assignment_path,
        "demo.unit_field_assignment_type",
        {
            "record UnitState",
            "    current: Maybe<Unit>",
            "function main() -> UInt32",
            "    var state: UnitState = UnitState(Empty)",
            "    state.current = true",
            "    return 0 as UInt32",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_bool_maybe_unit_field_assignment_path),
        "assignment value type 'Bool' does not match declared type 'Maybe<Unit>'"
    );

    auto reject_bool_maybe_unit_element_assignment_path =
        std::filesystem::temp_directory_path() / "reject_bool_maybe_unit_element_assignment.or";
    write_fixture(
        reject_bool_maybe_unit_element_assignment_path,
        "demo.unit_element_assignment_type",
        {
            "function main() -> UInt32",
            "    var history: Array<Maybe<Unit>, 1> = [Empty]",
            "    history[0 as UInt64] = true",
            "    return 0 as UInt32",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_bool_maybe_unit_element_assignment_path),
        "assignment value type 'Bool' does not match declared type 'Maybe<Unit>'"
    );

    auto reject_bool_maybe_unit_assignment_path =
        std::filesystem::temp_directory_path() / "reject_bool_maybe_unit_assignment.or";
    write_fixture(
        reject_bool_maybe_unit_assignment_path,
        "demo.unit_assignment_type",
        {
            "function main() -> UInt32",
            "    var result: Maybe<Unit> = Empty",
            "    result = true",
            "    return 0 as UInt32",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_bool_maybe_unit_assignment_path),
        "assignment value type 'Bool' does not match declared type 'Maybe<Unit>'"
    );

    auto emit_null_safe_concrete_generic_aggregate_member_call_path =
        std::filesystem::temp_directory_path() / "emit_null_safe_concrete_generic_aggregate_member_call.or";
    write_fixture(
        emit_null_safe_concrete_generic_aggregate_member_call_path,
        "demo.generic_aggregate_member_call",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "record Box<T>",
            "    value: T",
            "extend Box<UInt32>",
            "    function bump(this: shared This, delta: UInt32) -> Box<UInt32>",
            "        return Box(this.value + delta)",
            "    function pair(this: shared This, delta: UInt32) -> Array<Box<UInt32>, 2>",
            "        return [Box(this.value), Box(this.value + delta)]",
            "function main() -> UInt32",
            "    let box: Maybe<Box<UInt32>> = Empty",
            "    let bumped: Maybe<Box<UInt32>> = box?.bump(5 as UInt32)",
            "    let bumped_value: Maybe<UInt32> = box?.bump(5 as UInt32)?.value",
            "    let pair: Maybe<Array<Box<UInt32>, 2>> = box?.pair(7 as UInt32)",
            "    box?.bump(6 as UInt32)",
            "    box?.pair(8 as UInt32)",
            "    return 0 as UInt32",
        }
    );
    auto emit_null_safe_concrete_generic_aggregate_member_call =
        run_emit_llvm(app, emit_null_safe_concrete_generic_aggregate_member_call_path);
    assert_success_with_stdout_contains(
        emit_null_safe_concrete_generic_aggregate_member_call,
        {
            "%record.Box_UInt32_ = type { i32 }",
            "define %record.Box_UInt32_ @__orison_method.demo.generic_aggregate_member_call.Box_UInt32_.bump(ptr %this, i32 %delta)",
            "define [2 x %record.Box_UInt32_] @__orison_method.demo.generic_aggregate_member_call.Box_UInt32_.pair(ptr %this, i32 %delta)",
            "define i32 @main()",
            "nullsafe.call.empty.",
            "nullsafe.call.some.",
            "nullsafe.call.merge.",
            "call %record.Box_UInt32_ @__orison_method.demo.generic_aggregate_member_call.Box_UInt32_.bump(ptr",
            "call %record.Box_UInt32_ @__orison_method.demo.generic_aggregate_member_call.Box_UInt32_.bump(ptr %tmp",
            "i32 6)",
            "call [2 x %record.Box_UInt32_] @__orison_method.demo.generic_aggregate_member_call.Box_UInt32_.pair(ptr",
            "i32 8)",
            "insertvalue { i1, %record.Box_UInt32_ } undef, i1 true, 0",
            "insertvalue { i1, [2 x %record.Box_UInt32_] } undef, i1 true, 0",
            "insertvalue { i1, i32 } undef, i1 true, 0",
            "phi { i1, %record.Box_UInt32_ }",
            "phi { i1, [2 x %record.Box_UInt32_] }",
            "phi { i1, i32 }",
            "ret i32 0",
        }
    );

    auto reject_null_safe_concrete_generic_array_method_direct_index_path =
        std::filesystem::temp_directory_path() /
        "reject_null_safe_concrete_generic_array_method_direct_index.or";
    write_fixture(
        reject_null_safe_concrete_generic_array_method_direct_index_path,
        "demo.generic_array_member_call",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "record Box<T>",
            "    value: T",
            "extend Box<UInt32>",
            "    function pair(this: shared This, delta: UInt32) -> Array<Box<UInt32>, 2>",
            "        return [Box(this.value), Box(this.value + delta)]",
            "function demo() -> Box<UInt32>",
            "    let box: Maybe<Box<UInt32>> = Empty",
            "    return box?.pair(7 as UInt32)[0 as UInt64]",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_null_safe_concrete_generic_array_method_direct_index_path),
        "index access requires Array, View, DynamicArray, or Pointer base: Maybe<Array<Box<UInt32>, 2>>"
    );

    auto reject_null_safe_concrete_generic_aggregate_method_ordinary_field_path =
        std::filesystem::temp_directory_path() /
        "reject_null_safe_concrete_generic_aggregate_method_ordinary_field.or";
    write_fixture(
        reject_null_safe_concrete_generic_aggregate_method_ordinary_field_path,
        "demo.generic_aggregate_member_call",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "record Box<T>",
            "    value: T",
            "extend Box<UInt32>",
            "    function bump(this: shared This, delta: UInt32) -> Box<UInt32>",
            "        return Box(this.value + delta)",
            "function demo() -> UInt32",
            "    let box: Maybe<Box<UInt32>> = Empty",
            "    return box?.bump(5 as UInt32).value",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_null_safe_concrete_generic_aggregate_method_ordinary_field_path),
        "type 'Maybe<Box<UInt32>>' has no member 'value'"
    );

    auto reject_null_safe_concrete_generic_aggregate_method_ordinary_method_path =
        std::filesystem::temp_directory_path() /
        "reject_null_safe_concrete_generic_aggregate_method_ordinary_method.or";
    write_fixture(
        reject_null_safe_concrete_generic_aggregate_method_ordinary_method_path,
        "demo.generic_aggregate_member_call",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "record Box<T>",
            "    value: T",
            "extend Box<UInt32>",
            "    function bump(this: shared This, delta: UInt32) -> Box<UInt32>",
            "        return Box(this.value + delta)",
            "    function scale(this: shared This, delta: UInt32) -> UInt32",
            "        return this.value + delta",
            "function demo() -> UInt32",
            "    let box: Maybe<Box<UInt32>> = Empty",
            "    return box?.bump(5 as UInt32).scale(1 as UInt32)",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_null_safe_concrete_generic_aggregate_method_ordinary_method_path),
        "type 'Maybe<Box<UInt32>>' has no method 'scale'"
    );

    auto reject_null_safe_non_maybe_receiver_path =
        std::filesystem::temp_directory_path() / "reject_null_safe_non_maybe_receiver.or";
    write_fixture(
        reject_null_safe_non_maybe_receiver_path,
        "demo.emit",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "record Profile",
            "    rating: UInt32",
            "function demo() -> Maybe<UInt32>",
            "    let profile: Profile = Profile(1 as UInt32)",
            "    return profile?.rating",
        }
    );
    assert_failure_with_stderr_contains(
        run_emit_llvm(app, reject_null_safe_non_maybe_receiver_path),
        "null-safe access requires Maybe base: Profile"
    );

    auto emit_null_safe_present_path = std::filesystem::temp_directory_path() /
        "emit_null_safe_present_path.or";
    write_fixture(
        emit_null_safe_present_path,
        "demo.present",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "record Profile",
            "    rating: UInt32",
            "record User",
            "    profile: Maybe<Profile>",
            "function main() -> UInt32",
            "    let profile: Maybe<Profile> = Some(Profile(7 as UInt32))",
            "    let user: Maybe<User> = Some(User(profile))",
            "    let rating: Maybe<UInt32> = user?.profile?.rating",
            "    return 0 as UInt32",
        }
    );
    auto emit_present_path = run_emit_llvm(app, emit_null_safe_present_path);
    assert_success_with_stdout_contains(
        emit_present_path,
        {
            "%record.Profile = type { i32 }",
            "%record.User = type { { i1, %record.Profile } }",
            "define i32 @main()",
            "insertvalue %record.Profile undef, i32 7, 0",
            "insertvalue { i1, %record.Profile } undef, i1 true, 0",
            "insertvalue %record.User undef, { i1, %record.Profile }",
            "insertvalue { i1, %record.User } undef, i1 true, 0",
            "nullsafe.merge.",
            "phi { i1, i32 }",
            "ret i32 0",
        }
    );

    auto emit_null_safe_nested_absent_path = std::filesystem::temp_directory_path() /
        "emit_null_safe_nested_absent_path.or";
    write_fixture(
        emit_null_safe_nested_absent_path,
        "demo.nested_absent",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "record Profile",
            "    rating: UInt32",
            "record User",
            "    profile: Maybe<Profile>",
            "function main() -> UInt32",
            "    let profile: Maybe<Profile> = Empty",
            "    let user: Maybe<User> = Some(User(profile))",
            "    let rating: Maybe<UInt32> = user?.profile?.rating",
            "    return 0 as UInt32",
        }
    );
    auto emit_nested_absent_path = run_emit_llvm(app, emit_null_safe_nested_absent_path);
    assert_success_with_stdout_contains(
        emit_nested_absent_path,
        {
            "%record.Profile = type { i32 }",
            "%record.User = type { { i1, %record.Profile } }",
            "define i32 @main()",
            "insertvalue { i1, %record.Profile } undef, i1 false, 0",
            "insertvalue %record.User undef, { i1, %record.Profile }",
            "insertvalue { i1, %record.User } undef, i1 true, 0",
            "nullsafe.empty.2:",
            "nullsafe.some.2:",
            "phi { i1, i32 }",
            "ret i32 0",
        }
    );

    auto emit_maybe_record_switch_payload_path = std::filesystem::temp_directory_path() /
        "emit_maybe_record_switch_payload.or";
    write_fixture(
        emit_maybe_record_switch_payload_path,
        "demo.record_payload",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "record Profile",
            "    rating: UInt32",
            "function main() -> UInt32",
            "    let profile: Maybe<Profile> = Some(Profile(9 as UInt32))",
            "    switch profile",
            "        Some(value) => value.rating",
            "        Empty => 0 as UInt32",
        }
    );
    auto emit_maybe_record_switch_payload = run_emit_llvm(app, emit_maybe_record_switch_payload_path);
    assert_success_with_stdout_contains(
        emit_maybe_record_switch_payload,
        {
            "%record.Profile = type { i32 }",
            "extractvalue { i1, %record.Profile }",
            "%value.addr = alloca %record.Profile",
            "store %record.Profile",
            "getelementptr %record.Profile, ptr %value.addr, i32 0, i32 0",
            "load i32",
            "ret i32",
        }
    );

    auto emit_null_safe_member_call_path = std::filesystem::temp_directory_path() /
        "emit_null_safe_member_call.or";
    write_fixture(
        emit_null_safe_member_call_path,
        "demo.member_call",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "extend Profile",
            "    function scaled(this: shared This, delta: UInt32) -> UInt32",
            "        return this.rating + delta",
            "    function adjusted(this: shared This, delta: UInt32) -> Profile",
            "        return Profile(this.rating + delta)",
            "    function pair(this: shared This, delta: UInt32) -> Array<UInt32, 2>",
            "        return [this.rating, this.rating + delta]",
            "record Profile",
            "    rating: UInt32",
            "record User",
            "    profile: Maybe<Profile>",
            "function main() -> UInt32",
            "    let profile: Maybe<Profile> = Some(Profile(7 as UInt32))",
            "    let user: Maybe<User> = Some(User(profile))",
            "    let scaled: Maybe<UInt32> = user?.profile?.scaled(5 as UInt32)",
            "    let adjusted: Maybe<Profile> = user?.profile?.adjusted(3 as UInt32)",
            "    let adjusted_rating: Maybe<UInt32> = user?.profile?.adjusted(3 as UInt32)?.rating",
            "    let pair: Maybe<Array<UInt32, 2>> = user?.profile?.pair(4 as UInt32)",
            "    user?.profile?.scaled(6 as UInt32)",
            "    user?.profile?.pair(9 as UInt32)",
            "    return 0 as UInt32",
        }
    );
    auto emit_null_safe_member_call = run_emit_llvm(app, emit_null_safe_member_call_path);
    assert_success_with_stdout_contains(
        emit_null_safe_member_call,
        {
            "%record.Profile = type { i32 }",
            "%record.User = type { { i1, %record.Profile } }",
            "define i32 @__orison_method.demo.member_call.Profile.scaled(ptr %this, i32 %delta)",
            "define %record.Profile @__orison_method.demo.member_call.Profile.adjusted(ptr %this, i32 %delta)",
            "define [2 x i32] @__orison_method.demo.member_call.Profile.pair(ptr %this, i32 %delta)",
            "define i32 @main()",
            "nullsafe.empty.",
            "nullsafe.some.",
            "nullsafe.merge.",
            "nullsafe.call.empty.",
            "nullsafe.call.some.",
            "nullsafe.call.merge.",
            "call i32 @__orison_method.demo.member_call.Profile.scaled(ptr",
            "call i32 @__orison_method.demo.member_call.Profile.scaled(ptr %tmp",
            "i32 6)",
            "call %record.Profile @__orison_method.demo.member_call.Profile.adjusted(ptr",
            "call [2 x i32] @__orison_method.demo.member_call.Profile.pair(ptr",
            "i32 9)",
            "insertvalue { i1, %record.Profile } undef, i1 true, 0",
            "insertvalue { i1, [2 x i32] } undef, i1 true, 0",
            "insertvalue { i1, i32 } undef, i1 true, 0",
            "phi { i1, i32 }",
            "phi { i1, %record.Profile }",
            "phi { i1, [2 x i32] }",
            "ret i32 0",
        }
    );

    auto emit_negative_null_safe_member_call_path = std::filesystem::temp_directory_path() /
        "emit_negative_null_safe_member_call.or";
    write_fixture(
        emit_negative_null_safe_member_call_path,
        "demo.negative_member_call",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "extend SignedProfile",
            "    function shifted(this: shared This, delta: Int32) -> Int32",
            "        return this.rating + delta",
            "record SignedProfile",
            "    rating: Int32",
            "function main() -> UInt32",
            "    let profile: Maybe<SignedProfile> = Some(SignedProfile(7 as Int32))",
            "    let shifted: Maybe<Int32> = profile?.shifted(-27 as Int32)",
            "    return 0 as UInt32",
        }
    );
    auto emit_negative_null_safe_member_call =
        run_emit_llvm(app, emit_negative_null_safe_member_call_path);
    assert_negative_int32_null_safe_member_call_emits(emit_negative_null_safe_member_call);

    auto emit_negative_ternary_null_safe_member_call_path = std::filesystem::temp_directory_path() /
        "emit_negative_ternary_null_safe_member_call.or";
    write_fixture(
        emit_negative_ternary_null_safe_member_call_path,
        "demo.negative_ternary_member_call",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "extend SignedProfile",
            "    function shifted(this: shared This, delta: Int32) -> Int32",
            "        return this.rating + delta",
            "record SignedProfile",
            "    rating: Int32",
            "function main(flag: Bool) -> UInt32",
            "    let profile: Maybe<SignedProfile> = Some(SignedProfile(7 as Int32))",
            "    let shifted: Maybe<Int32> = profile?.shifted(flag ? -27 as Int32 : 4 as Int32)",
            "    return 0 as UInt32",
        }
    );
    auto emit_negative_ternary_null_safe_member_call =
        run_emit_llvm(app, emit_negative_ternary_null_safe_member_call_path);
    assert_negative_int32_ternary_null_safe_member_call_emits(emit_negative_ternary_null_safe_member_call);

    auto reject_negative_uint32_null_safe_member_call_path = std::filesystem::temp_directory_path() /
        "reject_negative_uint32_null_safe_member_call.or";
    write_fixture(
        reject_negative_uint32_null_safe_member_call_path,
        "demo.reject_negative_member_call",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "extend Profile",
            "    function scaled(this: shared This, delta: UInt32) -> UInt32",
            "        return this.rating + delta",
            "record Profile",
            "    rating: UInt32",
            "function main() -> UInt32",
            "    let profile: Maybe<Profile> = Some(Profile(7 as UInt32))",
            "    let scaled: Maybe<UInt32> = profile?.scaled(-1 as UInt32)",
            "    return 0 as UInt32",
        }
    );
    assert_negative_uint32_cast_failure(run_emit_llvm(app, reject_negative_uint32_null_safe_member_call_path));

    auto reject_negative_uint32_ternary_null_safe_member_call_path = std::filesystem::temp_directory_path() /
        "reject_negative_uint32_ternary_null_safe_member_call.or";
    write_fixture(
        reject_negative_uint32_ternary_null_safe_member_call_path,
        "demo.reject_negative_ternary_member_call",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "extend Profile",
            "    function scaled(this: shared This, delta: UInt32) -> UInt32",
            "        return this.rating + delta",
            "record Profile",
            "    rating: UInt32",
            "function main(flag: Bool) -> UInt32",
            "    let profile: Maybe<Profile> = Some(Profile(7 as UInt32))",
            "    let scaled: Maybe<UInt32> = profile?.scaled(flag ? -1 as UInt32 : 4 as UInt32)",
            "    return 0 as UInt32",
        }
    );
    assert_negative_uint32_cast_failure(
        run_emit_llvm(app, reject_negative_uint32_ternary_null_safe_member_call_path)
    );

    auto emit_void_null_safe_member_call_path = std::filesystem::temp_directory_path() /
        "emit_void_null_safe_member_call.or";
    write_fixture(
        emit_void_null_safe_member_call_path,
        "demo.emit_void_member_call",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "extend Profile",
            "    function reset(this: shared This, value: UInt32) -> Unit",
            "        return",
            "record Profile",
            "    rating: UInt32",
            "function main() -> UInt32",
            "    let profile: Maybe<Profile> = Some(Profile(7 as UInt32))",
            "    profile?.reset(9 as UInt32)",
            "    return 0 as UInt32",
        }
    );
    assert_success_with_stdout_contains(
        run_emit_llvm(app, emit_void_null_safe_member_call_path),
        {
            "define void @__orison_method.demo.emit_void_member_call.Profile.reset(ptr %this, i32 %value)",
            "nullsafe.call.empty.",
            "nullsafe.call.some.",
            "nullsafe.call.merge.",
            "call void @__orison_method.demo.emit_void_member_call.Profile.reset(ptr",
            "ret i32 0",
        }
    );

    auto run_null_safe_paths = std::filesystem::temp_directory_path() /
        "run_null_safe_paths.or";
    write_fixture(
        run_null_safe_paths,
        "demo.run",
        {
            "choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "record Profile",
            "    rating: UInt32",
            "type ProfileAlias = Profile",
            "type MaybeProfileAlias = Maybe<ProfileAlias>",
            "record User",
            "    profile: Maybe<Profile>",
            "record Box<T>",
            "    value: T",
            "function final_present_score() -> UInt32",
            "    let profile: Maybe<Profile> = Some(Profile(7 as UInt32))",
            "    let user: Maybe<User> = Some(User(profile))",
            "    let rating: Maybe<UInt32> = user?.profile?.rating",
            "    switch rating",
            "        Some(value) => value",
            "        Empty => 0 as UInt32",
            "function alias_member_score() -> UInt32",
            "    let profile: ProfileAlias = Profile(13 as UInt32)",
            "    profile.rating",
            "function alias_null_safe_score() -> UInt32",
            "    let profile: MaybeProfileAlias = Some(Profile(14 as UInt32))",
            "    let rating: Maybe<UInt32> = profile?.rating",
            "    switch rating",
            "        Some(value) => value",
            "        Empty => 0 as UInt32",
            "function alias_method_score() -> UInt32",
            "    let profile: ProfileAlias = Profile(13 as UInt32)",
            "    profile.scaled(5 as UInt32)",
            "function alias_null_safe_method_score() -> UInt32",
            "    let profile: MaybeProfileAlias = Some(Profile(14 as UInt32))",
            "    let scaled: Maybe<UInt32> = profile?.scaled(5 as UInt32)",
            "    switch scaled",
            "        Some(value) => value",
            "        Empty => 0 as UInt32",
            "function final_empty_score() -> UInt32",
            "    let user: Maybe<User> = Empty",
            "    let rating: Maybe<UInt32> = user?.profile?.rating",
            "    switch rating",
            "        Some(value) => 1 as UInt32",
            "        Empty => 0 as UInt32",
            "function return_present_score() -> UInt32",
            "    let profile: Maybe<Profile> = Some(Profile(7 as UInt32))",
            "    let user: Maybe<User> = Some(User(profile))",
            "    let rating: Maybe<UInt32> = user?.profile?.rating",
            "    switch rating",
            "        Some(value) => return value",
            "        Empty => return 0 as UInt32",
            "function return_nested_absent_score() -> UInt32",
            "    let profile: Maybe<Profile> = Empty",
            "    let user: Maybe<User> = Some(User(profile))",
            "    let rating: Maybe<UInt32> = user?.profile?.rating",
            "    switch rating",
            "        Some(value) => return 1 as UInt32",
            "        Empty => return 0 as UInt32",
            "function final_record_payload_score() -> UInt32",
            "    let profile: Maybe<Profile> = Some(Profile(9 as UInt32))",
            "    switch profile",
            "        Some(value) => value.rating",
            "        Empty => 0 as UInt32",
            "function return_record_payload_score() -> UInt32",
            "    let profile: Maybe<Profile> = Some(Profile(11 as UInt32))",
            "    switch profile",
            "        Some(value) => return value.rating",
            "        Empty => return 0 as UInt32",
            "extend Profile",
            "    function scaled(this: shared This, delta: UInt32) -> UInt32",
            "        return this.rating + delta",
            "    function adjusted(this: shared This, delta: UInt32) -> Profile",
            "        return Profile(this.rating + delta)",
            "    function pair(this: shared This, delta: UInt32) -> Array<UInt32, 2>",
            "        return [this.rating, this.rating + delta]",
            "extend Box<UInt32>",
            "    function bump(this: shared This, delta: UInt32) -> Box<UInt32>",
            "        return Box(this.value + delta)",
            "function final_member_call_score() -> UInt32",
            "    let profile: Maybe<Profile> = Some(Profile(7 as UInt32))",
            "    let scaled: Maybe<UInt32> = profile?.scaled(5 as UInt32)",
            "    switch scaled",
            "        Some(value) => value",
            "        Empty => 0 as UInt32",
            "function final_nested_member_call_score() -> UInt32",
            "    let profile: Maybe<Profile> = Some(Profile(7 as UInt32))",
            "    let user: Maybe<User> = Some(User(profile))",
            "    let scaled: Maybe<UInt32> = user?.profile?.scaled(5 as UInt32)",
            "    switch scaled",
            "        Some(value) => value",
            "        Empty => 0 as UInt32",
            "function final_nested_absent_member_call_score() -> UInt32",
            "    let profile: Maybe<Profile> = Empty",
            "    let user: Maybe<User> = Some(User(profile))",
            "    let scaled: Maybe<UInt32> = user?.profile?.scaled(5 as UInt32)",
            "    switch scaled",
            "        Some(value) => 1 as UInt32",
            "        Empty => 0 as UInt32",
            "function final_record_member_call_score() -> UInt32",
            "    let profile: Maybe<Profile> = Some(Profile(7 as UInt32))",
            "    let adjusted: Maybe<Profile> = profile?.adjusted(3 as UInt32)",
            "    switch adjusted",
            "        Some(value) => value.rating",
            "        Empty => 0 as UInt32",
            "function final_record_member_call_field_score() -> UInt32",
            "    let profile: Maybe<Profile> = Some(Profile(7 as UInt32))",
            "    let rating: Maybe<UInt32> = profile?.adjusted(3 as UInt32)?.rating",
            "    switch rating",
            "        Some(value) => value",
            "        Empty => 0 as UInt32",
            "function final_empty_record_member_call_score() -> UInt32",
            "    let profile: Maybe<Profile> = Empty",
            "    let adjusted: Maybe<Profile> = profile?.adjusted(3 as UInt32)",
            "    switch adjusted",
            "        Some(value) => 1 as UInt32",
            "        Empty => 0 as UInt32",
            "function final_array_member_call_score() -> UInt32",
            "    let profile: Maybe<Profile> = Some(Profile(7 as UInt32))",
            "    let pair: Maybe<Array<UInt32, 2>> = profile?.pair(4 as UInt32)",
            "    switch pair",
            "        Some(value) => value[0 as UInt64] + value[1 as UInt64]",
            "        Empty => 0 as UInt32",
            "function final_empty_array_member_call_score() -> UInt32",
            "    let profile: Maybe<Profile> = Empty",
            "    let pair: Maybe<Array<UInt32, 2>> = profile?.pair(4 as UInt32)",
            "    switch pair",
            "        Some(value) => 1 as UInt32",
            "        Empty => 0 as UInt32",
            "function final_generic_record_member_call_field_score() -> UInt32",
            "    let box: Maybe<Box<UInt32>> = Some(Box(7 as UInt32))",
            "    let bumped: Maybe<UInt32> = box?.bump(5 as UInt32)?.value",
            "    switch bumped",
            "        Some(value) => value",
            "        Empty => 0 as UInt32",
            "function final_empty_generic_record_member_call_field_score() -> UInt32",
            "    let box: Maybe<Box<UInt32>> = Empty",
            "    let bumped: Maybe<UInt32> = box?.bump(5 as UInt32)?.value",
            "    switch bumped",
            "        Some(value) => 1 as UInt32",
            "        Empty => 0 as UInt32",
            "function if_member_call_score(flag: Bool) -> UInt32",
            "    let profile: Maybe<Profile> = Some(Profile(7 as UInt32))",
            "    if flag",
            "        let scaled: Maybe<UInt32> = profile?.scaled(5 as UInt32)",
            "        return 12 as UInt32",
            "    return 0 as UInt32",
            "function guard_member_call_score(flag: Bool) -> UInt32",
            "    guard flag else",
            "        return 0 as UInt32",
            "    let profile: Maybe<Profile> = Some(Profile(7 as UInt32))",
            "    let scaled: Maybe<UInt32> = profile?.scaled(5 as UInt32)",
            "    return 12 as UInt32",
            "function while_member_call_score() -> UInt32",
            "    let profile: Maybe<Profile> = Some(Profile(7 as UInt32))",
            "    var index = 0 as UInt32",
            "    while index < 1 as UInt32",
            "        let scaled: Maybe<UInt32> = profile?.scaled(5 as UInt32)",
            "        index = index + 1 as UInt32",
            "    return 0 as UInt32",
            "function return_empty_member_call_score() -> UInt32",
            "    let profile: Maybe<Profile> = Empty",
            "    let scaled: Maybe<UInt32> = profile?.scaled(5 as UInt32)",
            "    switch scaled",
            "        Some(value) => return 1 as UInt32",
            "        Empty => return 0 as UInt32",
            "function main() -> UInt32",
            "    let empty_user: Maybe<User> = Empty",
            "    let empty_rating: Maybe<UInt32> = empty_user?.profile?.rating",
            "    let present_profile: Maybe<Profile> = Some(Profile(7 as UInt32))",
            "    let present_user: Maybe<User> = Some(User(present_profile))",
            "    let present_rating: Maybe<UInt32> = present_user?.profile?.rating",
            "    let absent_profile: Maybe<Profile> = Empty",
            "    let nested_absent_user: Maybe<User> = Some(User(absent_profile))",
            "    let nested_absent_rating: Maybe<UInt32> = nested_absent_user?.profile?.rating",
            "    return final_present_score() + alias_member_score() + alias_null_safe_score() + alias_method_score() + alias_null_safe_method_score() + return_present_score() + final_empty_score() + return_nested_absent_score() + final_record_payload_score() + return_record_payload_score() + final_member_call_score() + final_nested_member_call_score() + final_nested_absent_member_call_score() + final_record_member_call_score() + final_record_member_call_field_score() + final_empty_record_member_call_score() + final_array_member_call_score() + final_empty_array_member_call_score() + final_generic_record_member_call_field_score() + final_empty_generic_record_member_call_field_score() + if_member_call_score(true) + guard_member_call_score(true) + while_member_call_score() + return_empty_member_call_score() - 196 as UInt32",
        }
    );
    assert_run_success(run_program(app, run_null_safe_paths));

    std::filesystem::remove_all(smoke_temp_root);
    return 0;
}
