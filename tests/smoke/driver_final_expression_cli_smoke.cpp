#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace {

auto read_command_output(std::string const& command) -> std::string {
    std::array<char, 256> buffer {};
    std::string output;

    FILE* pipe = popen(command.c_str(), "r");
    assert(pipe != nullptr);

    while (std::fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        output += buffer.data();
    }

    auto status = pclose(pipe);
    assert(status == 0);
    return output;
}

auto read_failing_command_output(std::string const& command) -> std::string {
    std::array<char, 256> buffer {};
    std::string output;

    FILE* pipe = popen((command + " 2>&1").c_str(), "r");
    assert(pipe != nullptr);

    while (std::fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        output += buffer.data();
    }

    auto status = pclose(pipe);
    assert(status != 0);
    return output;
}

template <typename SourceLines>
void write_lines(std::filesystem::path const& path, SourceLines const& lines) {
    std::ofstream output(path);
    for (auto line : lines) {
        output << line << '\n';
    }
}

template <typename SourceLines>
void assert_cli_parse_failure(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    SourceLines const& lines,
    std::string_view expected_message
) {
    write_lines(path, lines);

    auto command = executable.string() + " --parse " + path.string();
    auto output = read_failing_command_output(command);
    assert(output.find(expected_message) != std::string::npos);
}

template <typename SourceLines>
void assert_cli_parse_success(
    std::filesystem::path const& executable,
    std::filesystem::path const& path,
    SourceLines const& lines
) {
    write_lines(path, lines);

    auto command = executable.string() + " --parse " + path.string();
    auto output = read_command_output(command);
    assert(output.find("parsed ") != std::string::npos);
}

auto cli_module_lines(std::vector<std::string> body_lines) -> std::vector<std::string> {
    std::vector<std::string> lines {"package demo.cli"};
    lines.insert(lines.end(), body_lines.begin(), body_lines.end());
    return lines;
}

auto ordinary_final_if_lines(std::string_view true_branch, std::string_view false_branch) -> std::vector<std::string> {
    return cli_module_lines(
        {
            "function demo(flag: Bool) -> UInt32",
            "    if flag",
            "        " + std::string(true_branch),
            "    else",
            "        " + std::string(false_branch),
        }
    );
}

auto ordinary_final_switch_lines(std::string_view true_branch, std::string_view false_branch)
    -> std::vector<std::string> {
    return cli_module_lines(
        {
            "function demo(flag: Bool) -> UInt32",
            "    switch flag",
            "        true => " + std::string(true_branch),
            "        false => " + std::string(false_branch),
        }
    );
}

auto ordinary_final_ternary_lines(std::string_view expression) -> std::vector<std::string> {
    return cli_module_lines(
        {
            "function demo(flag: Bool) -> UInt32",
            "    " + std::string(expression),
        }
    );
}

}  // namespace

auto main() -> int {
    auto original_temp_root = std::filesystem::temp_directory_path();
    auto smoke_temp_root = original_temp_root /
        ("orison_driver_final_expression_cli_smoke_" + std::to_string(static_cast<long long>(::getpid())));
    std::filesystem::remove_all(smoke_temp_root);
    std::filesystem::create_directories(smoke_temp_root);
    auto smoke_temp_root_text = smoke_temp_root.string();
    assert(::setenv("TMPDIR", smoke_temp_root_text.c_str(), 1) == 0);

    auto executable = std::filesystem::current_path().parent_path() / "tools" / "orisonc" / "orisonc";

    assert_cli_parse_failure(
        executable,
        smoke_temp_root / "orison_cli_final_if_expression_type.or",
        ordinary_final_if_lines("true", "1 as UInt32"),
        "final expression type 'Bool' does not match declared type 'UInt32'"
    );
    assert_cli_parse_failure(
        executable,
        smoke_temp_root / "orison_cli_final_switch_expression_type.or",
        ordinary_final_switch_lines("true", "1 as UInt32"),
        "final expression type 'Bool' does not match declared type 'UInt32'"
    );
    assert_cli_parse_success(
        executable,
        smoke_temp_root / "orison_cli_final_if_expression_success.or",
        ordinary_final_if_lines("1 as UInt32", "2 as UInt32")
    );
    assert_cli_parse_success(
        executable,
        smoke_temp_root / "orison_cli_final_switch_expression_success.or",
        ordinary_final_switch_lines("1 as UInt32", "2 as UInt32")
    );
    assert_cli_parse_failure(
        executable,
        smoke_temp_root / "orison_cli_final_if_return_type.or",
        ordinary_final_if_lines("return true", "return 1 as UInt32"),
        "return expression type 'Bool' does not match declared type 'UInt32'"
    );
    assert_cli_parse_failure(
        executable,
        smoke_temp_root / "orison_cli_final_switch_return_type.or",
        ordinary_final_switch_lines("return true", "return 1 as UInt32"),
        "return expression type 'Bool' does not match declared type 'UInt32'"
    );
    assert_cli_parse_success(
        executable,
        smoke_temp_root / "orison_cli_final_if_return_success.or",
        ordinary_final_if_lines("return 1 as UInt32", "return 2 as UInt32")
    );
    assert_cli_parse_success(
        executable,
        smoke_temp_root / "orison_cli_final_switch_return_success.or",
        ordinary_final_switch_lines("return 1 as UInt32", "return 2 as UInt32")
    );
    assert_cli_parse_failure(
        executable,
        smoke_temp_root / "orison_cli_final_ternary_expression_type.or",
        ordinary_final_ternary_lines("flag ? true : 1 as UInt32"),
        "final expression type 'Bool' does not match declared type 'UInt32'"
    );
    assert_cli_parse_success(
        executable,
        smoke_temp_root / "orison_cli_final_ternary_expression_success.or",
        ordinary_final_ternary_lines("flag ? 1 as UInt32 : 2 as UInt32")
    );
    assert_cli_parse_failure(
        executable,
        smoke_temp_root / "orison_cli_final_ternary_return_type.or",
        ordinary_final_ternary_lines("return flag ? true : 1 as UInt32"),
        "return expression type 'Bool' does not match declared type 'UInt32'"
    );
    assert_cli_parse_success(
        executable,
        smoke_temp_root / "orison_cli_final_ternary_return_success.or",
        ordinary_final_ternary_lines("return flag ? 1 as UInt32 : 2 as UInt32")
    );
    assert_cli_parse_failure(
        executable,
        smoke_temp_root / "orison_cli_final_if_without_else_value.or",
        std::vector<std::string_view> {
            "package demo.cli",
            "function demo(flag: Bool) -> UInt32",
            "    if flag",
            "        1 as UInt32",
        },
        "function body must end with an expression statement, value return, or total final-expression container"
    );
    assert_cli_parse_failure(
        executable,
        smoke_temp_root / "orison_cli_final_unsafe_without_value.or",
        std::vector<std::string_view> {
            "package demo.cli",
            "function demo() -> UInt32",
            "    unsafe",
            "        let value = 1 as UInt32",
        },
        "function body must end with an expression statement, value return, or total final-expression container"
    );
    assert_cli_parse_failure(
        executable,
        smoke_temp_root / "orison_cli_final_switch_non_value_case.or",
        std::vector<std::string_view> {
            "package demo.cli",
            "function demo(flag: Bool) -> UInt32",
            "    switch flag",
            "        true =>",
            "            let value = 1 as UInt32",
            "        false => 2 as UInt32",
        },
        "function body must end with an expression statement, value return, or total final-expression container"
    );
    assert_cli_parse_failure(
        executable,
        smoke_temp_root / "orison_cli_non_unit_empty_return.or",
        std::vector<std::string_view> {
            "package demo.cli",
            "function demo() -> UInt32",
            "    return",
        },
        "return statement must return a value for declared type 'UInt32'"
    );
    assert_cli_parse_success(
        executable,
        smoke_temp_root / "orison_cli_unit_empty_return.or",
        std::vector<std::string_view> {
            "package demo.cli",
            "function demo() -> Unit",
            "    return",
        }
    );
    assert_cli_parse_success(
        executable,
        smoke_temp_root / "orison_cli_unit_final_if_without_else.or",
        std::vector<std::string_view> {
            "package demo.cli",
            "function demo(flag: Bool) -> Unit",
            "    if flag",
            "        let value = 1 as UInt32",
        }
    );
    assert_cli_parse_success(
        executable,
        smoke_temp_root / "orison_cli_unit_final_unsafe_without_value.or",
        std::vector<std::string_view> {
            "package demo.cli",
            "function demo() -> Unit",
            "    unsafe",
            "        let value = 1 as UInt32",
        }
    );
    assert_cli_parse_success(
        executable,
        smoke_temp_root / "orison_cli_unit_final_switch_non_value_case.or",
        std::vector<std::string_view> {
            "package demo.cli",
            "function demo(flag: Bool) -> Unit",
            "    switch flag",
            "        true =>",
            "            let value = 1 as UInt32",
            "        false =>",
            "            let value = 2 as UInt32",
        }
    );
    assert_cli_parse_failure(
        executable,
        smoke_temp_root / "orison_cli_recur_non_tail.or",
        std::vector<std::string_view> {
            "package demo.cli",
            "function demo(value: UInt32) -> UInt32",
            "    recur(value)",
            "    value",
        },
        "recur statement is only valid in tail position"
    );
    assert_cli_parse_failure(
        executable,
        smoke_temp_root / "orison_cli_recur_arity.or",
        std::vector<std::string_view> {
            "package demo.cli",
            "function demo(value: UInt32) -> UInt32",
            "    recur()",
        },
        "recur argument count does not match the enclosing function parameter count"
    );
    assert_cli_parse_failure(
        executable,
        smoke_temp_root / "orison_cli_recur_type.or",
        std::vector<std::string_view> {
            "package demo.cli",
            "function demo(value: UInt32) -> UInt32",
            "    recur(false)",
        },
        "recur argument type 'Bool' does not match declared type 'UInt32'"
    );
    auto multiple_recur_path = smoke_temp_root / "orison_cli_recur_multiple_switch_arms.or";
    write_lines(
        multiple_recur_path,
        std::vector<std::string_view> {
            "package demo.cli",
            "function demo(value: UInt32) -> UInt32",
            "    switch value",
            "        0 => recur(value)",
            "        default => recur(value)",
        }
    );
    auto multiple_recur_output = read_command_output(
        executable.string() + " --emit-llvm " + multiple_recur_path.string()
    );
    assert(
        multiple_recur_output.find("value.recur.next = phi i32") != std::string::npos
    );
    auto multiple_if_recur_path = smoke_temp_root / "orison_cli_recur_multiple_if_arms.or";
    write_lines(
        multiple_if_recur_path,
        std::vector<std::string_view> {
            "package demo.cli",
            "function demo(flag: Bool, value: UInt32) -> UInt32",
            "    if flag",
            "        recur(flag, value)",
            "    else",
            "        recur(flag, value)",
        }
    );
    auto multiple_if_recur_output = read_command_output(
        executable.string() + " --emit-llvm " + multiple_if_recur_path.string()
    );
    assert(multiple_if_recur_output.find("flag.recur.next = phi i1") != std::string::npos);
    assert(multiple_if_recur_output.find("%if.then.0 ]") != std::string::npos);
    assert(multiple_if_recur_output.find("%if.else.0 ]") != std::string::npos);

    auto nested_switch_recur_path = smoke_temp_root / "orison_cli_recur_nested_switch.or";
    write_lines(
        nested_switch_recur_path,
        std::vector<std::string_view> {
            "package demo.cli",
            "function demo(value: UInt32, flag: Bool) -> UInt32",
            "    if flag",
            "        switch value",
            "            0 => value",
            "            default => recur(value - 1 as UInt32, flag)",
            "    else",
            "        value",
        }
    );
    auto nested_switch_recur_output = read_command_output(
        executable.string() + " --emit-llvm " + nested_switch_recur_path.string()
    );
    assert(nested_switch_recur_output.find("value.recur.next = phi i32") != std::string::npos);
    assert(nested_switch_recur_output.find("%switch.default.1 ]") != std::string::npos);

    auto deep_recur_path = smoke_temp_root / "orison_cli_recur_deep_final_control.or";
    write_lines(
        deep_recur_path,
        std::vector<std::string_view> {
            "package demo.cli",
            "function demo(value: UInt32, flag: Bool) -> UInt32",
            "    switch value",
            "        0 => value",
            "        default =>",
            "            if flag",
            "                switch value",
            "                    1 => recur(0 as UInt32, flag)",
            "                    default => value",
            "            else",
            "                value",
        }
    );
    auto deep_recur_output = read_command_output(
        executable.string() + " --emit-llvm " + deep_recur_path.string()
    );
    assert(deep_recur_output.find("value.recur.next = phi i32") != std::string::npos);
    assert(deep_recur_output.find("%switch.case.2.0 ]") != std::string::npos);

    auto unsafe_recur_path = smoke_temp_root / "orison_cli_recur_final_unsafe.or";
    write_lines(
        unsafe_recur_path,
        std::vector<std::string_view> {
            "package demo.cli",
            "function sum_to(value: UInt32, acc: UInt32) -> UInt32",
            "    unsafe",
            "        if value == 0 as UInt32",
            "            acc",
            "        else",
            "            recur(value - 1 as UInt32, acc + value)",
            "function main() -> Int32",
            "    if sum_to(10 as UInt32, 0 as UInt32) == 55 as UInt32",
            "        return 0",
            "    1",
        }
    );
    auto unsafe_recur_output = read_command_output(
        executable.string() + " --emit-llvm " + unsafe_recur_path.string()
    );
    assert(unsafe_recur_output.find("value.recur.current = phi i32") != std::string::npos);
    assert(unsafe_recur_output.find("value.recur.next = phi i32") != std::string::npos);
    assert(unsafe_recur_output.find("br label %recur.backedge") != std::string::npos);
    auto unsafe_recur_function = unsafe_recur_output.find("define i32 @sum_to");
    auto unsafe_recur_main = unsafe_recur_output.find("define i32 @main", unsafe_recur_function);
    assert(unsafe_recur_function != std::string::npos);
    assert(unsafe_recur_main != std::string::npos);
    assert(
        unsafe_recur_output.substr(
            unsafe_recur_function,
            unsafe_recur_main - unsafe_recur_function
        ).find("call i32 @sum_to") == std::string::npos
    );
    read_command_output(executable.string() + " run " + unsafe_recur_path.string());

    auto recur_local_record_path = smoke_temp_root / "orison_cli_recur_local_owned_record.or";
    write_lines(
        recur_local_record_path,
        std::vector<std::string_view> {
            "package demo.cli",
            "record Holder",
            "    public values: DynamicArray<UInt32>",
            "function cycle(count: UInt32) -> UInt32",
            "    switch count",
            "        0 => 0 as UInt32",
            "        default =>",
            "            var values: DynamicArray<UInt32> = DynamicArray()",
            "            values.push(count)",
            "            var holder: Holder = Holder(values)",
            "            recur(count - 1 as UInt32)",
            "function main() -> UInt32",
            "    cycle(4 as UInt32)",
        }
    );
    auto recur_local_record_output = read_command_output(
        executable.string() + " --emit-llvm " + recur_local_record_path.string()
    );
    auto recur_local_record_cycle = recur_local_record_output.find("define i32 @cycle");
    auto recur_local_record_main = recur_local_record_output.find(
        "define i32 @main",
        recur_local_record_cycle
    );
    assert(recur_local_record_cycle != std::string::npos);
    assert(recur_local_record_main != std::string::npos);
    auto recur_local_record_cycle_ir = recur_local_record_output.substr(
        recur_local_record_cycle,
        recur_local_record_main - recur_local_record_cycle
    );
    auto recur_local_record_argument = recur_local_record_cycle_ir.find(
        "sub i32 %count.recur.current, 1"
    );
    auto recur_local_record_cleanup = recur_local_record_cycle_ir.find(
        "call void @__orison_dynamic_array_deallocate",
        recur_local_record_argument
    );
    auto recur_local_record_zero = recur_local_record_cycle_ir.find(
        "store { ptr, i64, i64 } zeroinitializer",
        recur_local_record_cleanup
    );
    auto recur_local_record_backedge = recur_local_record_cycle_ir.find(
        "br label %recur.backedge",
        recur_local_record_zero
    );
    assert(recur_local_record_argument != std::string::npos);
    assert(recur_local_record_cleanup != std::string::npos);
    assert(recur_local_record_zero != std::string::npos);
    assert(recur_local_record_backedge != std::string::npos);
    assert(recur_local_record_argument < recur_local_record_cleanup);
    assert(recur_local_record_cleanup < recur_local_record_zero);
    assert(recur_local_record_zero < recur_local_record_backedge);
    assert(recur_local_record_cycle_ir.find("call i32 @cycle") == std::string::npos);

    auto recur_cleanup_path = smoke_temp_root / "orison_cli_recur_owned_record_parameter.or";
    write_lines(
        recur_cleanup_path,
        std::vector<std::string_view> {
            "package demo.cli",
            "record Holder",
            "    public values: DynamicArray<UInt32>",
            "function demo(value: UInt32, holder: Holder) -> UInt32",
            "    switch value",
            "        0 => value",
            "        default =>",
            "            recur(value - 1 as UInt32, holder)",
        }
    );
    auto recur_cleanup_output = read_command_output(
        executable.string() + " --emit-llvm " + recur_cleanup_path.string()
    );
    assert(
        recur_cleanup_output.find("%holder.recur.current = phi %record.Holder") !=
        std::string::npos
    );
    assert(recur_cleanup_output.find("call void @__orison_owned_cleanup.Holder") != std::string::npos);

    auto recur_multi_cleanup_path = smoke_temp_root / "orison_cli_recur_multi_owned_record_parameter.or";
    write_lines(
        recur_multi_cleanup_path,
        std::vector<std::string_view> {
            "package demo.cli",
            "record Holder",
            "    public first: DynamicArray<UInt32>",
            "    public second: DynamicArray<UInt32>",
            "    public third: DynamicArray<UInt32>",
            "function demo(value: UInt32, holder: Holder) -> UInt32",
            "    switch value",
            "        0 => value",
            "        default => recur(value - 1 as UInt32, holder)",
        }
    );
    auto recur_multi_cleanup_output = read_command_output(
        executable.string() + " --emit-llvm " + recur_multi_cleanup_path.string()
    );
    assert(
        recur_multi_cleanup_output.find("%holder.recur.current = phi %record.Holder") !=
        std::string::npos
    );
    assert(recur_multi_cleanup_output.find("call void @__orison_owned_cleanup.Holder") != std::string::npos);

    auto recur_choice_element_path = smoke_temp_root / "orison_cli_recur_choice_element_record_parameter.or";
    write_lines(
        recur_choice_element_path,
        std::vector<std::string_view> {
            "package demo.cli",
            "choice Item",
            "    Value(value: UInt32)",
            "record Holder",
            "    public values: DynamicArray<Item>",
            "function demo(value: UInt32, holder: Holder) -> UInt32",
            "    switch value",
            "        0 => value",
            "        default => recur(value - 1 as UInt32, holder)",
        }
    );
    auto recur_choice_element_output = read_command_output(
        executable.string() + " --emit-llvm " + recur_choice_element_path.string()
    );
    assert(
        recur_choice_element_output.find("%holder.recur.current = phi %record.Holder") !=
        std::string::npos
    );
    assert(
        recur_choice_element_output.find("call void @__orison_owned_cleanup.Holder") !=
        std::string::npos
    );
    assert(
        recur_choice_element_output.find("call void @__orison_owned_cleanup.Item") ==
        std::string::npos
    );

    auto recur_array_cleanup_path = smoke_temp_root / "orison_cli_recur_owned_fixed_array_parameter.or";
    write_lines(
        recur_array_cleanup_path,
        std::vector<std::string_view> {
            "package demo.cli",
            "record Holder",
            "    public values: DynamicArray<UInt32>",
            "function demo(value: UInt32, holders: Array<Holder, 2>) -> UInt32",
            "    switch value",
            "        0 => value",
            "        default =>",
            "            recur(value - 1 as UInt32, holders)",
        }
    );
    auto recur_array_cleanup_output = read_command_output(
        executable.string() + " --emit-llvm " + recur_array_cleanup_path.string()
    );
    assert(
        recur_array_cleanup_output.find("%holders.recur.current = phi [2 x %record.Holder]") !=
        std::string::npos
    );
    assert(recur_array_cleanup_output.find("call void @__orison_owned_cleanup.Holder") != std::string::npos);

    auto recur_choice_cleanup_path = smoke_temp_root / "orison_cli_recur_owned_choice_parameter.or";
    write_lines(
        recur_choice_cleanup_path,
        std::vector<std::string_view> {
            "package demo.cli",
            "choice Buffered",
            "    Ready(values: DynamicArray<UInt32>)",
            "    Empty",
            "function demo(value: UInt32, buffer: Buffered) -> UInt32",
            "    switch value",
            "        0 => value",
            "        default =>",
            "            recur(value - 1 as UInt32, buffer)",
        }
    );
    auto recur_choice_cleanup_output = read_command_output(
        executable.string() + " --emit-llvm " + recur_choice_cleanup_path.string()
    );
    assert(
        recur_choice_cleanup_output.find(
            "%buffer.recur.current = phi { i32, { ptr, i64, i64 } }"
        ) != std::string::npos
    );
    assert(
        recur_choice_cleanup_output.find("buffer.Ready.values.choice_dynamic_array_cleanup") !=
        std::string::npos
    );

    std::filesystem::remove_all(smoke_temp_root);
    return 0;
}
