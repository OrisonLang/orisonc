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

    auto scalar_abi_export_path = fixtures / "foreign_export_scalar_abi_host_call.or";
    auto scalar_abi_export_ir = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + scalar_abi_export_path.string(),
        0
    );
    assert(scalar_abi_export_ir.find("fadd float") != std::string::npos);
    assert(scalar_abi_export_ir.find("fsub float") != std::string::npos);
    assert(scalar_abi_export_ir.find("fmul float") != std::string::npos);
    assert(scalar_abi_export_ir.find("fdiv float") != std::string::npos);
    assert(scalar_abi_export_ir.find("fadd double") != std::string::npos);
    assert(scalar_abi_export_ir.find("fsub double") != std::string::npos);
    assert(scalar_abi_export_ir.find("fmul double") != std::string::npos);
    assert(scalar_abi_export_ir.find("fdiv double") != std::string::npos);
    assert(scalar_abi_export_ir.find("fcmp oeq float") != std::string::npos);
    assert(scalar_abi_export_ir.find("fcmp une float") != std::string::npos);
    assert(scalar_abi_export_ir.find("fcmp olt float") != std::string::npos);
    assert(scalar_abi_export_ir.find("fcmp ole float") != std::string::npos);
    assert(scalar_abi_export_ir.find("fcmp ogt float") != std::string::npos);
    assert(scalar_abi_export_ir.find("fcmp oge float") != std::string::npos);
    assert(scalar_abi_export_ir.find("fcmp oeq double") != std::string::npos);
    assert(scalar_abi_export_ir.find("fcmp une double") != std::string::npos);
    assert(scalar_abi_export_ir.find("fcmp olt double") != std::string::npos);
    assert(scalar_abi_export_ir.find("fcmp ole double") != std::string::npos);
    assert(scalar_abi_export_ir.find("fcmp ogt double") != std::string::npos);
    assert(scalar_abi_export_ir.find("fcmp oge double") != std::string::npos);
    assert(scalar_abi_export_ir.find("fneg float") != std::string::npos);
    assert(scalar_abi_export_ir.find("fneg double") != std::string::npos);
    auto scalar_abi_export_object = smoke_temp_root / "foreign_export_scalar_abi_host_call.o";
    assert_successful_command(
        executable.string() + " --emit-object " + scalar_abi_export_path.string() +
        " -o " + scalar_abi_export_object.string()
    );
    auto scalar_abi_caller_source = smoke_temp_root / "foreign_export_scalar_abi_caller.cpp";
    {
        std::ofstream output(scalar_abi_caller_source);
        assert(output.is_open());
        output << "#include <cstdint>\n";
        output << "#include <cmath>\n";
        output << "#include <limits>\n";
        output << "extern \"C\" std::int8_t echo_i8(std::int8_t);\n";
        output << "extern \"C\" std::int16_t echo_i16(std::int16_t);\n";
        output << "extern \"C\" std::int32_t echo_i32(std::int32_t);\n";
        output << "extern \"C\" std::int64_t echo_i64(std::int64_t);\n";
        output << "extern \"C\" __int128 echo_i128(__int128);\n";
        output << "extern \"C\" __int128 widen_i64(std::int64_t);\n";
        output << "extern \"C\" std::intptr_t echo_isize(std::intptr_t);\n";
        output << "extern \"C\" std::uint8_t echo_u8(std::uint8_t);\n";
        output << "extern \"C\" std::uint16_t echo_u16(std::uint16_t);\n";
        output << "extern \"C\" std::uint32_t echo_u32(std::uint32_t);\n";
        output << "extern \"C\" std::uint64_t echo_u64(std::uint64_t);\n";
        output << "extern \"C\" unsigned __int128 echo_u128(unsigned __int128);\n";
        output << "extern \"C\" unsigned __int128 widen_u64(std::uint64_t);\n";
        output << "extern \"C\" std::uintptr_t echo_usize(std::uintptr_t);\n";
        output << "extern \"C\" float echo_f32(float);\n";
        output << "extern \"C\" double echo_f64(double);\n";
        output << "extern \"C\" float arithmetic_f32(float);\n";
        output << "extern \"C\" double arithmetic_f64(double);\n";
        output << "extern \"C\" bool equal_f32(float, float);\n";
        output << "extern \"C\" bool not_equal_f32(float, float);\n";
        output << "extern \"C\" bool less_f32(float, float);\n";
        output << "extern \"C\" bool less_equal_f32(float, float);\n";
        output << "extern \"C\" bool greater_f32(float, float);\n";
        output << "extern \"C\" bool greater_equal_f32(float, float);\n";
        output << "extern \"C\" bool equal_f64(double, double);\n";
        output << "extern \"C\" bool not_equal_f64(double, double);\n";
        output << "extern \"C\" bool less_f64(double, double);\n";
        output << "extern \"C\" bool less_equal_f64(double, double);\n";
        output << "extern \"C\" bool greater_f64(double, double);\n";
        output << "extern \"C\" bool greater_equal_f64(double, double);\n";
        output << "extern \"C\" float identity_f32(float);\n";
        output << "extern \"C\" float negate_f32(float);\n";
        output << "extern \"C\" double identity_f64(double);\n";
        output << "extern \"C\" double negate_f64(double);\n";
        output << "extern \"C\" float compound_f32(float);\n";
        output << "extern \"C\" double compound_f64(double);\n";
        output << "extern \"C\" float cast_literal_f32();\n";
        output << "extern \"C\" double cast_literal_f64();\n";
        output << "extern \"C\" float cast_identity_f32(float);\n";
        output << "extern \"C\" float cast_alias_f32(float);\n";
        output << "int main() {\n";
        output << "    if (echo_i8(-100) != -100 || echo_i16(-30000) != -30000) return 1;\n";
        output << "    if (echo_i32(-2000000000) != -2000000000) return 2;\n";
        output << "    if (echo_i64(-4000000000LL) != -4000000000LL) return 3;\n";
        output << "    __int128 i128 = (static_cast<__int128>(1) << 100) + 17;\n";
        output << "    if (echo_i128(-i128) != -i128 + 1 || widen_i64(-42) != -42) return 4;\n";
        output << "    if (echo_isize(-42) != -42) return 5;\n";
        output << "    if (echo_u8(250) != 250 || echo_u16(60000) != 60000) return 6;\n";
        output << "    if (echo_u32(4000000000U) != 4000000000U) return 7;\n";
        output << "    if (echo_u64(9000000000000000000ULL) != 9000000000000000000ULL) return 8;\n";
        output << "    unsigned __int128 u128 = (static_cast<unsigned __int128>(1) << 120) + 19;\n";
        output << "    if (echo_u128(u128) != u128 + 1 || widen_u64(42) != 42) return 9;\n";
        output << "    if (echo_usize(42) != 42) return 10;\n";
        output << "    if (echo_f32(3.75F) != 3.75F || echo_f64(-9.5) != -9.5) return 11;\n";
        output << "    if (arithmetic_f32(3.5F) != 2.0F) return 12;\n";
        output << "    if (arithmetic_f64(7.5) != 4.0) return 13;\n";
        output << "    if (!equal_f32(2.0F, 2.0F) || equal_f32(2.0F, 3.0F)) return 14;\n";
        output << "    if (!not_equal_f64(2.0, 3.0) || not_equal_f64(2.0, 2.0)) return 15;\n";
        output << "    if (!less_f32(2.0F, 3.0F) || !less_equal_f32(2.0F, 2.0F)) return 16;\n";
        output << "    if (!greater_f64(3.0, 2.0) || !greater_equal_f64(2.0, 2.0)) return 17;\n";
        output << "    float nan32 = std::numeric_limits<float>::quiet_NaN();\n";
        output << "    double nan64 = std::numeric_limits<double>::quiet_NaN();\n";
        output << "    if (equal_f32(nan32, 1.0F) || !not_equal_f32(nan32, 1.0F)) return 18;\n";
        output << "    if (less_f32(nan32, 1.0F) || less_equal_f32(nan32, 1.0F)) return 19;\n";
        output << "    if (greater_f32(nan32, 1.0F) || greater_equal_f32(nan32, 1.0F)) return 20;\n";
        output << "    if (equal_f64(nan64, 1.0) || !not_equal_f64(nan64, 1.0)) return 21;\n";
        output << "    if (less_f64(nan64, 1.0) || less_equal_f64(nan64, 1.0)) return 22;\n";
        output << "    if (greater_f64(nan64, 1.0) || greater_equal_f64(nan64, 1.0)) return 23;\n";
        output << "    if (identity_f32(3.5F) != 3.5F || identity_f64(-7.25) != -7.25) return 24;\n";
        output << "    if (negate_f32(3.5F) != -3.5F || negate_f64(-7.25) != 7.25) return 25;\n";
        output << "    if (!std::signbit(negate_f32(0.0F)) || !std::signbit(negate_f64(0.0))) return 26;\n";
        output << "    if (compound_f32(3.5F) != 2.25F || compound_f64(7.5) != 4.25) return 27;\n";
        output << "    if (cast_literal_f32() != 1.5F || cast_literal_f64() != 2.5) return 28;\n";
        output << "    if (cast_identity_f32(3.25F) != 3.25F || cast_alias_f32(4.5F) != 4.5F) return 29;\n";
        output << "    return 0;\n";
        output << "}\n";
    }
    auto scalar_abi_caller_executable = smoke_temp_root / "foreign_export_scalar_abi_caller";
    assert_successful_command(
        "c++ -std=c++23 " + scalar_abi_caller_source.string() + " " + scalar_abi_export_object.string() +
        " -o " + scalar_abi_caller_executable.string()
    );
    assert_successful_command(scalar_abi_caller_executable.string());

    auto non_numeric_scalar_abi_export_path =
        fixtures / "foreign_export_non_numeric_scalar_abi_host_call.or";
    auto non_numeric_scalar_abi_export_object =
        smoke_temp_root / "foreign_export_non_numeric_scalar_abi_host_call.o";
    assert_successful_command(
        executable.string() + " --emit-object " + non_numeric_scalar_abi_export_path.string() +
        " -o " + non_numeric_scalar_abi_export_object.string()
    );
    auto non_numeric_scalar_abi_caller_source =
        smoke_temp_root / "foreign_export_non_numeric_scalar_abi_caller.cpp";
    {
        std::ofstream output(non_numeric_scalar_abi_caller_source);
        assert(output.is_open());
        output << "#include <cstdint>\n";
        output << "extern \"C\" bool invert_bool(bool);\n";
        output << "extern \"C\" std::uint8_t echo_byte(std::uint8_t);\n";
        output << "extern \"C\" std::uint64_t echo_address(std::uint64_t);\n";
        output << "extern \"C\" std::uint32_t* echo_pointer(std::uint32_t*);\n";
        output << "extern \"C\" void notify();\n";
        output << "int main() {\n";
        output << "    if (!invert_bool(false) || invert_bool(true)) return 1;\n";
        output << "    if (echo_byte(0xA5) != 0xA5) return 2;\n";
        output << "    std::uint64_t address = 0xFEDCBA9876543210ULL;\n";
        output << "    if (echo_address(address) != address) return 3;\n";
        output << "    std::uint32_t value = 42;\n";
        output << "    if (echo_pointer(&value) != &value) return 4;\n";
        output << "    notify();\n";
        output << "    return 0;\n";
        output << "}\n";
    }
    auto non_numeric_scalar_abi_caller_executable =
        smoke_temp_root / "foreign_export_non_numeric_scalar_abi_caller";
    assert_successful_command(
        "c++ -std=c++23 " + non_numeric_scalar_abi_caller_source.string() + " " +
        non_numeric_scalar_abi_export_object.string() + " -o " +
        non_numeric_scalar_abi_caller_executable.string()
    );
    assert_successful_command(non_numeric_scalar_abi_caller_executable.string());

    auto char_export_path = fixtures / "foreign_export_char_rejected.or";
    auto char_export_output = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + char_export_path.string() + " 2>&1",
        1
    );
    assert(
        char_export_output.find("foreign export function signature is not supported by lowering") !=
        std::string::npos
    );

    auto pointer_memory_export_path = fixtures / "foreign_export_pointer_memory_host_call.or";
    auto pointer_memory_export_ir = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + pointer_memory_export_path.string(),
        0
    );
    assert(
        pointer_memory_export_ir.find("define i32 @read_word(ptr %source)") != std::string::npos
    );
    assert(pointer_memory_export_ir.find("load i32, ptr %source") != std::string::npos);
    assert(
        pointer_memory_export_ir.find("define void @write_word(ptr %destination, i32 %value)") !=
        std::string::npos
    );
    assert(pointer_memory_export_ir.find("store i32 %value, ptr %destination") != std::string::npos);

    auto pointer_memory_export_object = smoke_temp_root / "foreign_export_pointer_memory_host_call.o";
    assert_successful_command(
        executable.string() + " --emit-object " + pointer_memory_export_path.string() +
        " -o " + pointer_memory_export_object.string()
    );
    auto pointer_memory_caller_source = smoke_temp_root / "foreign_export_pointer_memory_caller.cpp";
    {
        std::ofstream output(pointer_memory_caller_source);
        assert(output.is_open());
        output << "#include <cstdint>\n";
        output << "extern \"C\" std::uint32_t read_word(std::uint32_t*);\n";
        output << "extern \"C\" void write_word(std::uint32_t*, std::uint32_t);\n";
        output << "int main() {\n";
        output << "    std::uint32_t value = 17;\n";
        output << "    if (read_word(&value) != 17) return 1;\n";
        output << "    write_word(&value, 0xA5A5F00D);\n";
        output << "    return value == 0xA5A5F00D ? 0 : 2;\n";
        output << "}\n";
    }
    auto pointer_memory_caller_executable = smoke_temp_root / "foreign_export_pointer_memory_caller";
    assert_successful_command(
        "c++ -std=c++23 " + pointer_memory_caller_source.string() + " " +
        pointer_memory_export_object.string() + " -o " + pointer_memory_caller_executable.string()
    );
    assert_successful_command(pointer_memory_caller_executable.string());

    auto alias_export_path = fixtures / "foreign_export_alias_host_call.or";
    auto alias_export_ir = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + alias_export_path.string(),
        0
    );
    assert(alias_export_ir.find("define i32 @echo_word(i32 %value)") != std::string::npos);
    assert(alias_export_ir.find("define i32 @read_alias_word(ptr %source)") != std::string::npos);
    assert(alias_export_ir.find("load i32, ptr %source") != std::string::npos);
    assert(
        alias_export_ir.find("define void @write_alias_word(ptr %destination, i32 %value)") !=
        std::string::npos
    );
    assert(alias_export_ir.find("store i32 %value, ptr %destination") != std::string::npos);

    auto alias_export_object = smoke_temp_root / "foreign_export_alias_host_call.o";
    assert_successful_command(
        executable.string() + " --emit-object " + alias_export_path.string() +
        " -o " + alias_export_object.string()
    );
    auto alias_export_caller_source = smoke_temp_root / "foreign_export_alias_caller.cpp";
    {
        std::ofstream output(alias_export_caller_source);
        assert(output.is_open());
        output << "#include <cstdint>\n";
        output << "extern \"C\" std::uint32_t echo_word(std::uint32_t);\n";
        output << "extern \"C\" std::uint32_t read_alias_word(std::uint32_t*);\n";
        output << "extern \"C\" void write_alias_word(std::uint32_t*, std::uint32_t);\n";
        output << "int main() {\n";
        output << "    std::uint32_t value = 29;\n";
        output << "    if (echo_word(value) != 29 || read_alias_word(&value) != 29) return 1;\n";
        output << "    write_alias_word(&value, 0x1234ABCD);\n";
        output << "    return value == 0x1234ABCD ? 0 : 2;\n";
        output << "}\n";
    }
    auto alias_export_caller_executable = smoke_temp_root / "foreign_export_alias_caller";
    assert_successful_command(
        "c++ -std=c++23 " + alias_export_caller_source.string() + " " +
        alias_export_object.string() + " -o " + alias_export_caller_executable.string()
    );
    assert_successful_command(alias_export_caller_executable.string());

    auto imported_alias_types_path = fixtures / "foreign_export_imported_alias_types.or";
    auto imported_alias_interface_path = smoke_temp_root / "foreign_export_imported_alias_types.opi";
    assert_successful_command(
        executable.string() + " --emit-package-interface " + imported_alias_types_path.string() +
        " -o " + imported_alias_interface_path.string()
    );
    auto imported_alias_export_path = fixtures / "foreign_export_imported_alias_host_call.or";
    auto imported_alias_export_ir = read_command_output_with_exit_code(
        executable.string() + " --package-interface " + imported_alias_interface_path.string() +
        " --emit-llvm " + imported_alias_export_path.string(),
        0
    );
    assert(
        imported_alias_export_ir.find("define i32 @echo_imported_word(i32 %value)") !=
        std::string::npos
    );
    assert(
        imported_alias_export_ir.find("define i32 @read_imported_word(ptr %source)") !=
        std::string::npos
    );
    assert(imported_alias_export_ir.find("load i32, ptr %source") != std::string::npos);
    assert(
        imported_alias_export_ir.find(
            "define void @write_imported_word(ptr %destination, i32 %value)"
        ) != std::string::npos
    );
    assert(imported_alias_export_ir.find("store i32 %value, ptr %destination") != std::string::npos);

    auto imported_alias_export_object = smoke_temp_root / "foreign_export_imported_alias_host_call.o";
    assert_successful_command(
        executable.string() + " --package-interface " + imported_alias_interface_path.string() +
        " --emit-object " + imported_alias_export_path.string() +
        " -o " + imported_alias_export_object.string()
    );
    auto imported_alias_caller_source = smoke_temp_root / "foreign_export_imported_alias_caller.cpp";
    {
        std::ofstream output(imported_alias_caller_source);
        assert(output.is_open());
        output << "#include <cstdint>\n";
        output << "extern \"C\" std::uint32_t echo_imported_word(std::uint32_t);\n";
        output << "extern \"C\" std::uint32_t read_imported_word(std::uint32_t*);\n";
        output << "extern \"C\" void write_imported_word(std::uint32_t*, std::uint32_t);\n";
        output << "int main() {\n";
        output << "    std::uint32_t value = 31;\n";
        output << "    if (echo_imported_word(value) != 31 || read_imported_word(&value) != 31) return 1;\n";
        output << "    write_imported_word(&value, 0xC001D00D);\n";
        output << "    return value == 0xC001D00D ? 0 : 2;\n";
        output << "}\n";
    }
    auto imported_alias_caller_executable = smoke_temp_root / "foreign_export_imported_alias_caller";
    assert_successful_command(
        "c++ -std=c++23 " + imported_alias_caller_source.string() + " " +
        imported_alias_export_object.string() + " -o " + imported_alias_caller_executable.string()
    );
    assert_successful_command(imported_alias_caller_executable.string());

    auto scalar_control_flow_export_path =
        fixtures / "foreign_export_scalar_control_flow_host_call.or";
    auto scalar_control_flow_export_ir = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + scalar_control_flow_export_path.string(),
        0
    );
    assert(
        scalar_control_flow_export_ir.find(
            "define i32 @choose_if(i1 %flag, i32 %left, i32 %right)"
        ) != std::string::npos
    );
    assert(scalar_control_flow_export_ir.find("br i1 %flag") != std::string::npos);
    assert(
        scalar_control_flow_export_ir.find(
            "define i32 @choose_switch(i32 %selector, i32 %zero, i32 %other)"
        ) != std::string::npos
    );
    assert(scalar_control_flow_export_ir.find("switch i32 %selector") != std::string::npos);

    auto scalar_control_flow_export_object =
        smoke_temp_root / "foreign_export_scalar_control_flow_host_call.o";
    assert_successful_command(
        executable.string() + " --emit-object " + scalar_control_flow_export_path.string() +
        " -o " + scalar_control_flow_export_object.string()
    );
    auto scalar_control_flow_caller_source =
        smoke_temp_root / "foreign_export_scalar_control_flow_caller.cpp";
    {
        std::ofstream output(scalar_control_flow_caller_source);
        assert(output.is_open());
        output << "#include <cstdint>\n";
        output << "extern \"C\" std::int32_t choose_if(bool, std::int32_t, std::int32_t);\n";
        output << "extern \"C\" std::int32_t choose_switch(std::uint32_t, std::int32_t, std::int32_t);\n";
        output << "int main() {\n";
        output << "    if (choose_if(true, 11, 13) != 11) return 1;\n";
        output << "    if (choose_if(false, 11, 13) != 13) return 2;\n";
        output << "    if (choose_switch(0, 17, 19) != 17) return 3;\n";
        output << "    return choose_switch(7, 17, 19) == 19 ? 0 : 4;\n";
        output << "}\n";
    }
    auto scalar_control_flow_caller_executable =
        smoke_temp_root / "foreign_export_scalar_control_flow_caller";
    assert_successful_command(
        "c++ -std=c++23 " + scalar_control_flow_caller_source.string() + " " +
        scalar_control_flow_export_object.string() + " -o " +
        scalar_control_flow_caller_executable.string()
    );
    assert_successful_command(scalar_control_flow_caller_executable.string());

    auto guard_export_path = fixtures / "foreign_export_guard_host_call.or";
    auto guard_export_ir = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + guard_export_path.string(),
        0
    );
    assert(
        guard_export_ir.find(
            "define i32 @choose_guard(i1 %valid, i32 %value, i32 %fallback)"
        ) != std::string::npos
    );
    assert(guard_export_ir.find("guard.failure.") != std::string::npos);
    assert(guard_export_ir.find("ret i32 %fallback") != std::string::npos);
    assert(guard_export_ir.find("ret i32 %value") != std::string::npos);

    auto guard_export_object = smoke_temp_root / "foreign_export_guard_host_call.o";
    assert_successful_command(
        executable.string() + " --emit-object " + guard_export_path.string() +
        " -o " + guard_export_object.string()
    );
    auto guard_caller_source = smoke_temp_root / "foreign_export_guard_caller.cpp";
    {
        std::ofstream output(guard_caller_source);
        assert(output.is_open());
        output << "#include <cstdint>\n";
        output << "extern \"C\" std::int32_t choose_guard(bool, std::int32_t, std::int32_t);\n";
        output << "int main() {\n";
        output << "    if (choose_guard(true, 23, 29) != 23) return 1;\n";
        output << "    return choose_guard(false, 23, 29) == 29 ? 0 : 2;\n";
        output << "}\n";
    }
    auto guard_caller_executable = smoke_temp_root / "foreign_export_guard_caller";
    assert_successful_command(
        "c++ -std=c++23 " + guard_caller_source.string() + " " + guard_export_object.string() +
        " -o " + guard_caller_executable.string()
    );
    assert_successful_command(guard_caller_executable.string());

    auto bounded_loop_export_path = fixtures / "foreign_export_bounded_loop_host_call.or";
    auto bounded_loop_export_ir = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + bounded_loop_export_path.string(),
        0
    );
    assert(
        bounded_loop_export_ir.find("define i32 @accumulate_bounded(i32 %limit)") !=
        std::string::npos
    );
    assert(bounded_loop_export_ir.find("while.condition.") != std::string::npos);
    assert(bounded_loop_export_ir.find("while.body.") != std::string::npos);
    assert(bounded_loop_export_ir.find("br label %while.condition.") != std::string::npos);
    assert(bounded_loop_export_ir.find("br label %while.exit.") != std::string::npos);

    auto bounded_loop_export_object =
        smoke_temp_root / "foreign_export_bounded_loop_host_call.o";
    assert_successful_command(
        executable.string() + " --emit-object " + bounded_loop_export_path.string() +
        " -o " + bounded_loop_export_object.string()
    );
    auto bounded_loop_caller_source =
        smoke_temp_root / "foreign_export_bounded_loop_caller.cpp";
    {
        std::ofstream output(bounded_loop_caller_source);
        assert(output.is_open());
        output << "#include <cstdint>\n";
        output << "extern \"C\" std::uint32_t accumulate_bounded(std::uint32_t);\n";
        output << "int main() {\n";
        output << "    if (accumulate_bounded(0) != 0) return 1;\n";
        output << "    if (accumulate_bounded(2) != 2) return 2;\n";
        output << "    return accumulate_bounded(5) == 2 ? 0 : 3;\n";
        output << "}\n";
    }
    auto bounded_loop_caller_executable =
        smoke_temp_root / "foreign_export_bounded_loop_caller";
    assert_successful_command(
        "c++ -std=c++23 " + bounded_loop_caller_source.string() + " " +
        bounded_loop_export_object.string() + " -o " +
        bounded_loop_caller_executable.string()
    );
    assert_successful_command(bounded_loop_caller_executable.string());

    auto repeat_loop_export_path = fixtures / "foreign_export_repeat_loop_host_call.or";
    auto repeat_loop_export_ir = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + repeat_loop_export_path.string(),
        0
    );
    assert(
        repeat_loop_export_ir.find("define i32 @accumulate_repeated(i32 %limit)") !=
        std::string::npos
    );
    assert(repeat_loop_export_ir.find("repeat.body.") != std::string::npos);
    assert(repeat_loop_export_ir.find("repeat.condition.") != std::string::npos);
    assert(repeat_loop_export_ir.find("br label %repeat.condition.") != std::string::npos);
    assert(repeat_loop_export_ir.find("br label %repeat.exit.") != std::string::npos);

    auto repeat_loop_export_object =
        smoke_temp_root / "foreign_export_repeat_loop_host_call.o";
    assert_successful_command(
        executable.string() + " --emit-object " + repeat_loop_export_path.string() +
        " -o " + repeat_loop_export_object.string()
    );
    auto repeat_loop_caller_source =
        smoke_temp_root / "foreign_export_repeat_loop_caller.cpp";
    {
        std::ofstream output(repeat_loop_caller_source);
        assert(output.is_open());
        output << "#include <cstdint>\n";
        output << "extern \"C\" std::uint32_t accumulate_repeated(std::uint32_t);\n";
        output << "int main() {\n";
        output << "    if (accumulate_repeated(0) != 1) return 1;\n";
        output << "    if (accumulate_repeated(3) != 4) return 2;\n";
        output << "    return accumulate_repeated(6) == 4 ? 0 : 3;\n";
        output << "}\n";
    }
    auto repeat_loop_caller_executable =
        smoke_temp_root / "foreign_export_repeat_loop_caller";
    assert_successful_command(
        "c++ -std=c++23 " + repeat_loop_caller_source.string() + " " +
        repeat_loop_export_object.string() + " -o " +
        repeat_loop_caller_executable.string()
    );
    assert_successful_command(repeat_loop_caller_executable.string());

    auto fixed_array_for_export_path = fixtures / "foreign_export_fixed_array_for_host_call.or";
    auto fixed_array_for_export_ir = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + fixed_array_for_export_path.string(),
        0
    );
    assert(
        fixed_array_for_export_ir.find("define i32 @sum_selected(i32 %seed)") !=
        std::string::npos
    );
    assert(fixed_array_for_export_ir.find("for.iteration.0.0") != std::string::npos);
    assert(fixed_array_for_export_ir.find("for.iteration.0.3") != std::string::npos);
    assert(fixed_array_for_export_ir.find("br label %for.iteration.0.2") != std::string::npos);
    assert(fixed_array_for_export_ir.find("br label %for.exit.0") != std::string::npos);

    auto fixed_array_for_export_object =
        smoke_temp_root / "foreign_export_fixed_array_for_host_call.o";
    assert_successful_command(
        executable.string() + " --emit-object " + fixed_array_for_export_path.string() +
        " -o " + fixed_array_for_export_object.string()
    );
    auto fixed_array_for_caller_source =
        smoke_temp_root / "foreign_export_fixed_array_for_caller.cpp";
    {
        std::ofstream output(fixed_array_for_caller_source);
        assert(output.is_open());
        output << "#include <cstdint>\n";
        output << "extern \"C\" std::uint32_t sum_selected(std::uint32_t);\n";
        output << "int main() {\n";
        output << "    if (sum_selected(0) != 4) return 1;\n";
        output << "    return sum_selected(10) == 14 ? 0 : 2;\n";
        output << "}\n";
    }
    auto fixed_array_for_caller_executable =
        smoke_temp_root / "foreign_export_fixed_array_for_caller";
    assert_successful_command(
        "c++ -std=c++23 " + fixed_array_for_caller_source.string() + " " +
        fixed_array_for_export_object.string() + " -o " +
        fixed_array_for_caller_executable.string()
    );
    assert_successful_command(fixed_array_for_caller_executable.string());

    auto fixed_array_for_return_export_path =
        fixtures / "foreign_export_fixed_array_for_early_return_host_call.or";
    auto fixed_array_for_return_export_ir = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + fixed_array_for_return_export_path.string(),
        0
    );
    assert(
        fixed_array_for_return_export_ir.find(
            "define i32 @find_selected(i32 %target, i32 %fallback)"
        ) != std::string::npos
    );
    assert(fixed_array_for_return_export_ir.find("for.iteration.0.0") != std::string::npos);
    assert(fixed_array_for_return_export_ir.find("for.iteration.0.2") != std::string::npos);
    assert(fixed_array_for_return_export_ir.find("ret i32 %tmp") != std::string::npos);
    assert(fixed_array_for_return_export_ir.find("ret i32 %fallback") != std::string::npos);

    auto fixed_array_for_return_export_object =
        smoke_temp_root / "foreign_export_fixed_array_for_early_return_host_call.o";
    assert_successful_command(
        executable.string() + " --emit-object " + fixed_array_for_return_export_path.string() +
        " -o " + fixed_array_for_return_export_object.string()
    );
    auto fixed_array_for_return_caller_source =
        smoke_temp_root / "foreign_export_fixed_array_for_early_return_caller.cpp";
    {
        std::ofstream output(fixed_array_for_return_caller_source);
        assert(output.is_open());
        output << "#include <cstdint>\n";
        output << "extern \"C\" std::uint32_t find_selected(std::uint32_t, std::uint32_t);\n";
        output << "int main() {\n";
        output << "    if (find_selected(4, 31) != 14) return 1;\n";
        output << "    if (find_selected(9, 31) != 19) return 2;\n";
        output << "    return find_selected(5, 31) == 31 ? 0 : 3;\n";
        output << "}\n";
    }
    auto fixed_array_for_return_caller_executable =
        smoke_temp_root / "foreign_export_fixed_array_for_early_return_caller";
    assert_successful_command(
        "c++ -std=c++23 " + fixed_array_for_return_caller_source.string() + " " +
        fixed_array_for_return_export_object.string() + " -o " +
        fixed_array_for_return_caller_executable.string()
    );
    assert_successful_command(fixed_array_for_return_caller_executable.string());

    auto helper_array_for_export_path =
        fixtures / "foreign_export_helper_returned_fixed_array_for_host_call.or";
    auto helper_array_for_export_ir = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + helper_array_for_export_path.string(),
        0
    );
    assert(
        helper_array_for_export_ir.find(
            "define [3 x i32] @make_generated_values(i32 %seed)"
        ) != std::string::npos
    );
    assert(
        helper_array_for_export_ir.find("define i32 @sum_generated_values(i32 %seed)") !=
        std::string::npos
    );
    assert(
        helper_array_for_export_ir.find(
            "call [3 x i32] @make_generated_values(i32 %seed)"
        ) != std::string::npos
    );
    assert(helper_array_for_export_ir.find("for.iteration.0.0") != std::string::npos);
    assert(helper_array_for_export_ir.find("extractvalue [3 x i32]") != std::string::npos);

    auto helper_array_for_export_object =
        smoke_temp_root / "foreign_export_helper_returned_fixed_array_for_host_call.o";
    assert_successful_command(
        executable.string() + " --emit-object " + helper_array_for_export_path.string() +
        " -o " + helper_array_for_export_object.string()
    );
    auto helper_array_for_caller_source =
        smoke_temp_root / "foreign_export_helper_returned_fixed_array_for_caller.cpp";
    {
        std::ofstream output(helper_array_for_caller_source);
        assert(output.is_open());
        output << "#include <cstdint>\n";
        output << "extern \"C\" std::uint32_t sum_generated_values(std::uint32_t);\n";
        output << "int main() {\n";
        output << "    if (sum_generated_values(0) != 3) return 1;\n";
        output << "    return sum_generated_values(5) == 18 ? 0 : 2;\n";
        output << "}\n";
    }
    auto helper_array_for_caller_executable =
        smoke_temp_root / "foreign_export_helper_returned_fixed_array_for_caller";
    assert_successful_command(
        "c++ -std=c++23 " + helper_array_for_caller_source.string() + " " +
        helper_array_for_export_object.string() + " -o " +
        helper_array_for_caller_executable.string()
    );
    assert_successful_command(helper_array_for_caller_executable.string());

    auto defer_export_path = fixtures / "foreign_export_defer_host_call.or";
    auto defer_export_ir = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + defer_export_path.string(),
        0
    );
    assert(
        defer_export_ir.find(
            "define i32 @read_then_write(ptr %destination, i32 %replacement, i1 %explicit_return)"
        ) != std::string::npos
    );
    assert(defer_export_ir.find("br i1 %explicit_return") != std::string::npos);
    auto defer_load = defer_export_ir.find("load i32, ptr %destination");
    auto defer_store = defer_export_ir.find(
        "store i32 %replacement, ptr %destination",
        defer_load
    );
    auto defer_return = defer_export_ir.find("ret i32 %tmp", defer_store);
    assert(defer_load != std::string::npos);
    assert(defer_store != std::string::npos);
    assert(defer_return != std::string::npos);
    assert(defer_load < defer_store);
    assert(defer_store < defer_return);

    auto defer_export_object = smoke_temp_root / "foreign_export_defer_host_call.o";
    assert_successful_command(
        executable.string() + " --emit-object " + defer_export_path.string() +
        " -o " + defer_export_object.string()
    );
    auto defer_caller_source = smoke_temp_root / "foreign_export_defer_caller.cpp";
    {
        std::ofstream output(defer_caller_source);
        assert(output.is_open());
        output << "#include <cstdint>\n";
        output << "extern \"C\" std::uint32_t read_then_write(\n";
        output << "    std::uint32_t*, std::uint32_t, bool\n";
        output << ");\n";
        output << "int main() {\n";
        output << "    std::uint32_t value = 7;\n";
        output << "    if (read_then_write(&value, 19, true) != 7 || value != 19) return 1;\n";
        output << "    return read_then_write(&value, 23, false) == 19 && value == 23 ? 0 : 2;\n";
        output << "}\n";
    }
    auto defer_caller_executable = smoke_temp_root / "foreign_export_defer_caller";
    assert_successful_command(
        "c++ -std=c++23 " + defer_caller_source.string() + " " +
        defer_export_object.string() + " -o " + defer_caller_executable.string()
    );
    assert_successful_command(defer_caller_executable.string());

    auto local_record_export_path = fixtures / "foreign_export_local_record_host_call.or";
    auto local_record_export_ir = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + local_record_export_path.string(),
        0
    );
    assert(
        local_record_export_ir.find("%record.ExportPair = type { i32, i32 }") !=
        std::string::npos
    );
    assert(
        local_record_export_ir.find(
            "define i32 @encode_pair(i32 %first, i32 %second)"
        ) != std::string::npos
    );
    assert(
        local_record_export_ir.find(
            "insertvalue %record.ExportPair undef, i32 %first, 0"
        ) != std::string::npos
    );
    assert(
        local_record_export_ir.find("insertvalue %record.ExportPair %tmp0, i32 %second, 1") !=
        std::string::npos
    );
    assert(
        local_record_export_ir.find(
            "getelementptr %record.ExportPair, ptr %pair.addr, i32 0, i32 0"
        ) != std::string::npos
    );
    assert(
        local_record_export_ir.find(
            "getelementptr %record.ExportPair, ptr %pair.addr, i32 0, i32 1"
        ) != std::string::npos
    );

    auto local_record_export_object = smoke_temp_root / "foreign_export_local_record_host_call.o";
    assert_successful_command(
        executable.string() + " --emit-object " + local_record_export_path.string() +
        " -o " + local_record_export_object.string()
    );
    auto local_record_caller_source = smoke_temp_root / "foreign_export_local_record_caller.cpp";
    {
        std::ofstream output(local_record_caller_source);
        assert(output.is_open());
        output << "#include <cstdint>\n";
        output << "extern \"C\" std::uint32_t encode_pair(std::uint32_t, std::uint32_t);\n";
        output << "int main() {\n";
        output << "    if (encode_pair(2, 3) != 23) return 1;\n";
        output << "    return encode_pair(4, 7) == 47 ? 0 : 2;\n";
        output << "}\n";
    }
    auto local_record_caller_executable = smoke_temp_root / "foreign_export_local_record_caller";
    assert_successful_command(
        "c++ -std=c++23 " + local_record_caller_source.string() + " " +
        local_record_export_object.string() + " -o " + local_record_caller_executable.string()
    );
    assert_successful_command(local_record_caller_executable.string());

    auto local_choice_export_path = fixtures / "foreign_export_local_choice_host_call.or";
    auto local_choice_export_ir = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + local_choice_export_path.string(),
        0
    );
    assert(
        local_choice_export_ir.find("define i32 @encode_ready(i32 %code)") !=
        std::string::npos
    );
    assert(
        local_choice_export_ir.find("define i32 @encode_empty()") !=
        std::string::npos
    );
    assert(
        local_choice_export_ir.find(
            "insertvalue { i32, i32 } undef, i32 0, 0"
        ) != std::string::npos
    );
    assert(
        local_choice_export_ir.find(
            "insertvalue { i32, i32 } %tmp0, i32 %code, 1"
        ) != std::string::npos
    );
    assert(
        local_choice_export_ir.find(
            "insertvalue { i32, i32 } undef, i32 1, 0"
        ) != std::string::npos
    );
    assert(local_choice_export_ir.find("switch i32") != std::string::npos);

    auto local_choice_export_object = smoke_temp_root / "foreign_export_local_choice_host_call.o";
    assert_successful_command(
        executable.string() + " --emit-object " + local_choice_export_path.string() +
        " -o " + local_choice_export_object.string()
    );
    auto local_choice_caller_source = smoke_temp_root / "foreign_export_local_choice_caller.cpp";
    {
        std::ofstream output(local_choice_caller_source);
        assert(output.is_open());
        output << "#include <cstdint>\n";
        output << "extern \"C\" std::uint32_t encode_ready(std::uint32_t);\n";
        output << "extern \"C\" std::uint32_t encode_empty();\n";
        output << "int main() {\n";
        output << "    if (encode_ready(7) != 17) return 1;\n";
        output << "    return encode_empty() == 99 ? 0 : 2;\n";
        output << "}\n";
    }
    auto local_choice_caller_executable = smoke_temp_root / "foreign_export_local_choice_caller";
    assert_successful_command(
        "c++ -std=c++23 " + local_choice_caller_source.string() + " " +
        local_choice_export_object.string() + " -o " + local_choice_caller_executable.string()
    );
    assert_successful_command(local_choice_caller_executable.string());

    auto local_fixed_array_index_export_path =
        fixtures / "foreign_export_local_fixed_array_index_host_call.or";
    auto local_fixed_array_index_export_ir = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + local_fixed_array_index_export_path.string(),
        0
    );
    assert(
        local_fixed_array_index_export_ir.find(
            "declare void @__orison_dynamic_array_bounds_failed()"
        ) != std::string::npos
    );
    assert(
        local_fixed_array_index_export_ir.find(
            "define i32 @select_value(i32 %first, i32 %middle, i32 %last, i64 %index)"
        ) != std::string::npos
    );
    assert(
        local_fixed_array_index_export_ir.find("icmp ult i64 %index, 3") !=
        std::string::npos
    );
    assert(
        local_fixed_array_index_export_ir.find("getelementptr [3 x i32]") !=
        std::string::npos
    );
    assert(
        local_fixed_array_index_export_ir.find(
            "call void @__orison_dynamic_array_bounds_failed()"
        ) != std::string::npos
    );

    auto local_fixed_array_index_export_object =
        smoke_temp_root / "foreign_export_local_fixed_array_index_host_call.o";
    assert_successful_command(
        executable.string() + " --emit-object " + local_fixed_array_index_export_path.string() +
        " -o " + local_fixed_array_index_export_object.string()
    );
    auto local_fixed_array_index_caller_source =
        smoke_temp_root / "foreign_export_local_fixed_array_index_caller.cpp";
    {
        std::ofstream output(local_fixed_array_index_caller_source);
        assert(output.is_open());
        output << "#include <cstddef>\n";
        output << "#include <cstdint>\n";
        output << "extern \"C\" std::uint32_t select_value(\n";
        output << "    std::uint32_t, std::uint32_t, std::uint32_t, std::size_t\n";
        output << ");\n";
        output << "int main() {\n";
        output << "    if (select_value(3, 5, 8, 0) != 3) return 1;\n";
        output << "    if (select_value(3, 5, 8, 1) != 5) return 2;\n";
        output << "    return select_value(3, 5, 8, 2) == 8 ? 0 : 3;\n";
        output << "}\n";
    }
    auto local_fixed_array_index_caller_executable =
        smoke_temp_root / "foreign_export_local_fixed_array_index_caller";
    auto runtime_library =
        std::filesystem::current_path().parent_path() / "runtime" / "liborison_runtime_concurrency.a";
    assert_successful_command(
        "c++ -std=c++23 " + local_fixed_array_index_caller_source.string() + " " +
        local_fixed_array_index_export_object.string() + " " + runtime_library.string() +
        " -o " + local_fixed_array_index_caller_executable.string()
    );
    assert_successful_command(local_fixed_array_index_caller_executable.string());

    auto helper_record_export_path =
        fixtures / "foreign_export_helper_returned_record_host_call.or";
    auto helper_record_export_ir = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + helper_record_export_path.string(),
        0
    );
    assert(
        helper_record_export_ir.find(
            "define %record.ExportPair @make_pair(i32 %first, i32 %second)"
        ) != std::string::npos
    );
    assert(
        helper_record_export_ir.find(
            "define i32 @encode_helper_pair(i32 %first, i32 %second)"
        ) != std::string::npos
    );
    assert(
        helper_record_export_ir.find(
            "call %record.ExportPair @make_pair(i32 %first, i32 %second)"
        ) != std::string::npos
    );
    assert(
        helper_record_export_ir.find(
            "getelementptr %record.ExportPair, ptr %pair.addr, i32 0, i32 0"
        ) != std::string::npos
    );
    assert(
        helper_record_export_ir.find(
            "getelementptr %record.ExportPair, ptr %pair.addr, i32 0, i32 1"
        ) != std::string::npos
    );

    auto helper_record_export_object =
        smoke_temp_root / "foreign_export_helper_returned_record_host_call.o";
    assert_successful_command(
        executable.string() + " --emit-object " + helper_record_export_path.string() +
        " -o " + helper_record_export_object.string()
    );
    auto helper_record_caller_source =
        smoke_temp_root / "foreign_export_helper_returned_record_caller.cpp";
    {
        std::ofstream output(helper_record_caller_source);
        assert(output.is_open());
        output << "#include <cstdint>\n";
        output << "extern \"C\" std::uint32_t encode_helper_pair(std::uint32_t, std::uint32_t);\n";
        output << "int main() {\n";
        output << "    if (encode_helper_pair(2, 3) != 23) return 1;\n";
        output << "    return encode_helper_pair(4, 7) == 47 ? 0 : 2;\n";
        output << "}\n";
    }
    auto helper_record_caller_executable =
        smoke_temp_root / "foreign_export_helper_returned_record_caller";
    assert_successful_command(
        "c++ -std=c++23 " + helper_record_caller_source.string() + " " +
        helper_record_export_object.string() + " -o " + helper_record_caller_executable.string()
    );
    assert_successful_command(helper_record_caller_executable.string());

    auto helper_choice_export_path =
        fixtures / "foreign_export_helper_returned_choice_host_call.or";
    auto helper_choice_export_ir = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + helper_choice_export_path.string(),
        0
    );
    assert(
        helper_choice_export_ir.find(
            "define { i32, i32 } @make_status(i1 %has_value, i32 %code)"
        ) != std::string::npos
    );
    assert(
        helper_choice_export_ir.find(
            "define i32 @encode_helper_status(i1 %has_value, i32 %code)"
        ) != std::string::npos
    );
    assert(
        helper_choice_export_ir.find(
            "call { i32, i32 } @make_status(i1 %has_value, i32 %code)"
        ) != std::string::npos
    );
    assert(
        helper_choice_export_ir.find(
            "extractvalue { i32, i32 } %tmp0, 0"
        ) != std::string::npos
    );
    assert(helper_choice_export_ir.find("switch i32 %tmp1") != std::string::npos);
    assert(
        helper_choice_export_ir.find(
            "extractvalue { i32, i32 } %tmp0, 1"
        ) != std::string::npos
    );

    auto helper_choice_export_object =
        smoke_temp_root / "foreign_export_helper_returned_choice_host_call.o";
    assert_successful_command(
        executable.string() + " --emit-object " + helper_choice_export_path.string() +
        " -o " + helper_choice_export_object.string()
    );
    auto helper_choice_caller_source =
        smoke_temp_root / "foreign_export_helper_returned_choice_caller.cpp";
    {
        std::ofstream output(helper_choice_caller_source);
        assert(output.is_open());
        output << "#include <cstdint>\n";
        output << "extern \"C\" std::uint32_t encode_helper_status(bool, std::uint32_t);\n";
        output << "int main() {\n";
        output << "    if (encode_helper_status(true, 7) != 17) return 1;\n";
        output << "    return encode_helper_status(false, 7) == 99 ? 0 : 2;\n";
        output << "}\n";
    }
    auto helper_choice_caller_executable =
        smoke_temp_root / "foreign_export_helper_returned_choice_caller";
    assert_successful_command(
        "c++ -std=c++23 " + helper_choice_caller_source.string() + " " +
        helper_choice_export_object.string() + " -o " + helper_choice_caller_executable.string()
    );
    assert_successful_command(helper_choice_caller_executable.string());

    auto helper_fixed_array_index_export_path =
        fixtures / "foreign_export_helper_returned_fixed_array_index_host_call.or";
    auto helper_fixed_array_index_export_ir = read_command_output_with_exit_code(
        executable.string() + " --emit-llvm " + helper_fixed_array_index_export_path.string(),
        0
    );
    assert(
        helper_fixed_array_index_export_ir.find(
            "declare void @__orison_dynamic_array_bounds_failed()"
        ) != std::string::npos
    );
    assert(
        helper_fixed_array_index_export_ir.find(
            "define [3 x i32] @make_generated_values(i32 %seed)"
        ) != std::string::npos
    );
    assert(
        helper_fixed_array_index_export_ir.find(
            "define i32 @select_generated_value(i32 %seed, i64 %index)"
        ) != std::string::npos
    );
    assert(
        helper_fixed_array_index_export_ir.find(
            "call [3 x i32] @make_generated_values(i32 %seed)"
        ) != std::string::npos
    );
    assert(
        helper_fixed_array_index_export_ir.find("icmp ult i64 %index, 3") !=
        std::string::npos
    );
    assert(
        helper_fixed_array_index_export_ir.find("getelementptr [3 x i32]") !=
        std::string::npos
    );

    auto helper_fixed_array_index_export_object =
        smoke_temp_root / "foreign_export_helper_returned_fixed_array_index_host_call.o";
    assert_successful_command(
        executable.string() + " --emit-object " + helper_fixed_array_index_export_path.string() +
        " -o " + helper_fixed_array_index_export_object.string()
    );
    auto helper_fixed_array_index_caller_source =
        smoke_temp_root / "foreign_export_helper_returned_fixed_array_index_caller.cpp";
    {
        std::ofstream output(helper_fixed_array_index_caller_source);
        assert(output.is_open());
        output << "#include <cstddef>\n";
        output << "#include <cstdint>\n";
        output << "extern \"C\" std::uint32_t select_generated_value(std::uint32_t, std::size_t);\n";
        output << "int main() {\n";
        output << "    if (select_generated_value(5, 0) != 5) return 1;\n";
        output << "    if (select_generated_value(5, 1) != 6) return 2;\n";
        output << "    return select_generated_value(5, 2) == 7 ? 0 : 3;\n";
        output << "}\n";
    }
    auto helper_fixed_array_index_caller_executable =
        smoke_temp_root / "foreign_export_helper_returned_fixed_array_index_caller";
    assert_successful_command(
        "c++ -std=c++23 " + helper_fixed_array_index_caller_source.string() + " " +
        helper_fixed_array_index_export_object.string() + " " + runtime_library.string() +
        " -o " + helper_fixed_array_index_caller_executable.string()
    );
    assert_successful_command(helper_fixed_array_index_caller_executable.string());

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
