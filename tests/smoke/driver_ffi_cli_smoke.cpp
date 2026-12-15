#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

namespace {

auto read_command_output_with_exit_code(std::string const& command, int expected_exit_code) -> std::string {
    std::array<char, 256> buffer {};
    std::string output;

    FILE* pipe = popen(command.c_str(), "r");
    assert(pipe != nullptr);

    while (std::fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        output += buffer.data();
    }

    auto status = pclose(pipe);
    assert(WIFEXITED(status));
    assert(WEXITSTATUS(status) == expected_exit_code);
    return output;
}

void assert_successful_command(std::string const& command) {
    auto status = std::system(command.c_str());
    assert(WIFEXITED(status));
    assert(WEXITSTATUS(status) == 0);
}

}  // namespace

auto main() -> int {
    auto original_temp_root = std::filesystem::temp_directory_path();
    auto smoke_temp_root =
        original_temp_root / ("orison_driver_ffi_cli_smoke_" + std::to_string(static_cast<long long>(::getpid())));
    std::filesystem::remove_all(smoke_temp_root);
    std::filesystem::create_directories(smoke_temp_root);
    auto smoke_temp_root_text = smoke_temp_root.string();
    assert(::setenv("TMPDIR", smoke_temp_root_text.c_str(), 1) == 0);

    auto executable = std::filesystem::current_path().parent_path() / "tools" / "orisonc" / "orisonc";
    auto examples = std::filesystem::path(ORISON_SOURCE_DIR) / "examples";

    auto printf_demo_path = examples / "tour_09_ffi_printf.or";
    auto printf_output = read_command_output_with_exit_code(
        executable.string() + " run " + printf_demo_path.string(),
        25
    );
    assert(printf_output == "Hello world from Orison!\n");

    auto fixed_ffi_path = examples / "ffi_fixed_parameters.or";
    assert_successful_command(executable.string() + " run " + fixed_ffi_path.string());

    auto fixtures = std::filesystem::path(ORISON_SOURCE_DIR) / "tests" / "fixtures";
    auto signature_driven_path = fixtures / "ffi_signature_driven.or";
    auto signature_driven_ir = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + signature_driven_path.string(),
        0
    );
    assert(signature_driven_ir.find("declare i64 @strlen(ptr)") != std::string::npos);
    assert(signature_driven_ir.find("declare i32 @memcmp(ptr, ptr, i64)") != std::string::npos);
    assert(signature_driven_ir.find("call i64 @strlen(ptr ") != std::string::npos);
    assert(signature_driven_ir.find("call i32 @memcmp(ptr ") != std::string::npos);
    assert_successful_command(executable.string() + " run " + signature_driven_path.string());

    auto aggregate_scalar_ffi_path = examples / "ffi_aggregate_scalar_parameters.or";
    assert_successful_command(executable.string() + " run " + aggregate_scalar_ffi_path.string() + " >/dev/null");

    auto foreign_export_path = fixtures / "foreign_export_scalar_run.or";
    auto foreign_export_ir = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + foreign_export_path.string(),
        0
    );
    assert(foreign_export_ir.find("define i32 @ffi_add(i32 %left, i32 %right)") != std::string::npos);
    assert(foreign_export_ir.find("define i32 @main()") != std::string::npos);
    assert(foreign_export_ir.find("call i32 @puts(ptr @.str.0)") != std::string::npos);
    assert(foreign_export_ir.find("call i32 @ffi_add(i32 20, i32 22)") != std::string::npos);
    assert_successful_command(executable.string() + " run " + foreign_export_path.string() + " >/dev/null");

    auto generic_foreign_export_path = fixtures / "foreign_export_generic_rejected.or";
    auto generic_foreign_export_output = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + generic_foreign_export_path.string() + " 2>&1",
        1
    );
    assert(
        generic_foreign_export_output.find("generic foreign exports are not supported by lowering") !=
        std::string::npos
    );

    auto host_export_path = fixtures / "foreign_export_host_call.or";
    auto host_export_object = smoke_temp_root / "foreign_export_host_call.o";
    assert_successful_command(
        executable.string() + " --emit-object " + host_export_path.string() +
        " -o " + host_export_object.string()
    );
    auto host_caller_source = smoke_temp_root / "foreign_export_host_caller.cpp";
    {
        std::ofstream output(host_caller_source);
        assert(output.is_open());
        output << "#include <cstdint>\n";
        output << "extern \"C\" std::int32_t ffi_add(std::int32_t, std::int32_t);\n";
        output << "extern \"C\" std::int32_t device_init();\n";
        output << "int main() { return ffi_add(device_init(), 2) == 42 ? 0 : 1; }\n";
    }
    auto host_caller_executable = smoke_temp_root / "foreign_export_host_caller";
    assert_successful_command(
        "c++ -std=c++23 " + host_caller_source.string() + " " + host_export_object.string() +
        " -o " + host_caller_executable.string()
    );
    assert_successful_command(host_caller_executable.string());

    auto alias_types_path = fixtures / "ffi_alias_types.or";
    auto alias_interface_path = smoke_temp_root / "ffi_alias_types.opi";
    assert_successful_command(
        executable.string() + " --emit-package-interface " + alias_types_path.string() +
        " -o " + alias_interface_path.string()
    );

    auto alias_parameters_path = fixtures / "ffi_alias_parameters.or";
    auto alias_output = read_command_output_with_exit_code(
        executable.string() + " --package-interface " + alias_interface_path.string() +
            " run " + alias_parameters_path.string(),
        0
    );
    assert(alias_output == "alias=7\n");

    auto non_byte_string_path = fixtures / "ffi_alias_non_byte_string.or";
    auto non_byte_string_output = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + non_byte_string_path.string() + " 2>&1",
        1
    );
    assert(
        non_byte_string_output.find(
            "function pointer argument 'text' currently requires a structurally pointer-like expression"
        ) != std::string::npos
    );

    std::filesystem::remove_all(smoke_temp_root);
    return 0;
}
